Engine integration
==================

Gamma Ray Editor is built from the Godot 4.8 source tree. The Windows build links Gamma Ray Engine code into the same executable. The reference below applies to this build. Upstream Godot articles retain the original API names, screenshots and instructions for other platforms.

What runs where
---------------

.. list-table::
   :header-rows: 1
   :widths: 32 68

   * - Component
     - Execution path
   * - Standard 3D
     - Godot nodes, materials, physics server, scene tree and GDScript.
   * - Horizon
     - Native renderer on a worker in the GRE process. Reads GRH/GRM and returns color and optional depth through CPU memory. No child renderer is required.
   * - X-Ray level physics
     - GammaXRayLevel reads CFORM v4. GammaXRayCollision builds a local set of static triangles for the Godot physics server.
   * - Patrols
     - GammaPatrolGraph evaluates the shared GRBP1 rules. LimboAI consumes the result via the agent blackboard.
   * - R4 game session
     - GammaR4Runtime loads GammaXR, xrRender_R4, xrGame and xrScripts in the GRE play process. The GRE main thread advances the level, A-Life and Lua on the scene physics tick.

Native API
----------

**GammaWorldRuntime** owns the camera session or a ground reader. Use GammaHorizonWorld for scene integration. The low-level start call takes a profile directory, an optional geometry file, a height file and a packed camera pose. exchange returns a completed RGBA8 frame or an empty array while waiting. exchange_layers returns paired RGBA8 and R32F buffers and the active depth dimensions. stop joins the rendering worker. open_ground and ground_window work independently of drawing.

**GammaXRayLevel** opens a local level.cform. open returns the source triangle count, or zero for an invalid level. open_memory retains the source byte array for the lifetime of the reader. window takes a Vector2i cell and returns vertices and per-face flags. See :doc:`world`.

**GammaPatrolGraph** provides compile_rules and sample. The latter accepts at most 4,096 positions. See :doc:`alife`.

Run a local X-Ray scene
-----------------------

Use Windows x64 with the classic game installed. From the source checkout, run the following once with your own game and editor paths. These commands create a separate mount, configuration and save directory under .build/gre-cop. Keep the mount path ASCII, without spaces, up to 220 characters.

.. code-block:: powershell

   ./tools/prepare-gre-r4.ps1 -Game "F:/Games/CoP" -Engine "F:/GRE/Engine"
   ./tools/check-gre-r4.ps1 -Exe "F:/GRE/Engine/Gamma Ray Engine.exe"

#. In a Node3D scene, click **Игровой мир R4** in the 3D toolbar. GRE creates Game, Objects, Sun and Geometry under one GammaWorld3D. Click again to select Game. Ctrl+Z undoes the entire setup. Put a MeshInstance3D with a material under Objects. Set Geometry's **Target Level** to e.g. ``zaton`` or leave it blank for all levels. Save as the main scene and press F5. Only one geometry branch can be active per world. Call ``rebuild()`` after adding surfaces at runtime.
#. Set **Preview Level** on Game to ``zaton`` and enable **Локация R4** in the 3D toolbar. GRE reads level, level.geom and DDS textures from the local archives next to fsgame.ltx. The 112 m editing radius follows the first 3D viewport and refreshes after 36 m of travel. Turn the preview off before switching data sources. In play mode xrGame selects the map.
#. Click **Выбрать поверхность** (Select surface) and click the level geometry. GRE creates a **Surface** node under Game. Move, rotate or hide it with the usual 3D tools. Uniform scales from 0.01 to 100 are supported. Delete the override node to restore the original surface.
#. Select Surface, click **Взять материал** (Sample material) and click another surface on the same level. **Исходный материал** (Original material) resets only the material. Esc cancels picking. Ctrl+Z undoes an edit.
#. Save the scene before F5 or export. The scene stores source keys and override parameters. Archives remain untouched. R4 validates the overrides at level load, skips incompatible edits and logs conflicts. A compiled surface may include parts of several objects. Picking uses triangles, including transparent areas of a texture. Edits affect rendering only. CFORM collision, navigation and spawns stay in place.
#. Select Surface and click **Блюпринт поверхности…** (Surface blueprint). Call **place_surface** in Gamma Surface before Game becomes ready, for example during a child node's Ready event. Pass a transform relative to Game and a visibility flag. The surface node's **sample_material** accepts another surface from this level or null to reset. After world startup both methods return false. Restart the scene to apply new settings.
#. For a stationary Objects mesh, set **Shared Level** on Game and add its MeshInstance3D to **Shared Meshes**. Set **Target Level** on Geometry to the same map. A graph can call **register_static_mesh** before world startup. X-Ray appends the faces to the in-memory CFORM. Jolt streams them in the player's collision window. Restart the scene after moving the mesh. For existing StaticBody3D shapes use **Shared Static Root**. The combined limit is 65,536 additional triangles on one level. Original level collision stays in place.
#. Position one or more MeshInstance3D nodes above the ground under Objects. With level.cform loaded, select them and click **На поверхность**. GRE casts down from each bounding box centre and places its lower face at the first collision. Ctrl+Z undoes the operation for the whole selection.
#. The initial weather is Dawn. Set colour, energy and visibility on Sun. **Scene Sun Direction** maps rotation to azimuth and elevation in one-degree increments, with elevation limited to 2–88 degrees. A running day cycle controls its own orbit. In the Game inspector choose **Блюпринт солнца…** and pass a DirectionalLight3D to ``select_sun(light)``. Pass null to restore the world settings. For older projects select Forward+ and the D3D12 driver in Project Settings and restart GRE.
#. Enable **Gamma Ray → Include R4** in the Windows x64 export preset. Game archives and the developer's GammaXR/local.txt stay outside the package. For local testing, set the target machine's own fsgame.ltx path in GammaXR/local.txt.
#. For manual setup add **GammaR4World** to an empty scene. Leave Filesystem empty to use the local mount or select its fsgame.ltx explicitly. Press F6. Simulation starts in play mode only.
#. Assign a dedicated Camera3D to Scene Camera to follow R4. With MSAA off, the shader uses half-precision eye-space depth from opaque R4 geometry. A plain color frame is available without that camera. The stock HUD is already part of the color frame.
#. Set **Output Mode** before adding the world to the scene tree. **Auto** selects simulation only when running with **--headless**. **Simulation Only** also works inside a graphical application. Choose **Render** before launch if you need images without a window. Keep **Native Level** enabled to receive D3D12 frames without a window.
#. Use **is_simulation_only()** in a graph to check the active mode. Read **eye_position()** and **look_direction()** after **world_ready**. They update on physics steps. A-Life, graphs, Lua, collision and saves remain active. R4 retains sector topology and skips level visuals. Frame capture and Horizon state requests return false. Saves have no new preview image.
#. Select a GammaEnvironmentPreset in Weather. Clearing it restores the original game weather cycle. The R4 adapter maps sun, sky, wind, rain, wetness and mist settings. Sunlight, Fog Density and three tint controls multiply the mixed lighting. Lightning can add illumination independently.
#. Use Take Input and Capture Mouse for gameplay. Focus loss releases held controls. Only a subset of X-Ray keys and mouse buttons is forwarded.
#. Add **GammaR4Object** under the world. Object ID 0 tracks the player. Online positions come from the client and offline data from the server. The server_updated signal returns the section, parent, graph and level node, status and position. An empty result means no record. Session IDs can be reused.

Relocating a character controlled by Jolt
-----------------------------------------

#. Wait for **get_motion** to return a capsule body. Use ID 0 for the player. Place a **Marker3D** within the loaded collision window. The marker sets the body origin. Leave a small clearance above the floor.
#. In a graph call **request_relocation_to** on **GammaR4World** with the ID and marker. For world coordinates call **request_relocation** on the world or **GammaR4Object**. A false return means the request was rejected, for example because the capsule is inactive or another request is pending for the same tick.
#. Connect **relocation_resolved** to the next action. On processing a live character the signal returns the ID, world position requested and outcome. Jolt checks the capsule with its current collision mask at the destination. Overlap cancels relocation. Success resets velocity, contact history and interpolation.

Only the destination is tested. Load the surface ahead of time. When managing collision manually, make sure the floor is present. For a character controlled by GRE, Lua calls to ``set_actor_position`` and ``set_npc_position`` queue translation for the next physics tick. A simultaneous graph request takes precedence.

For a player controlled by Jolt, **Player Stance Override** on **GammaR4World** can follow input (-1) or hold standing (0), crouching (1) or low crouching (2). The graph method **set_player_stance** requests a posture. Read **player_stance** or connect **player_stance_changed** for the actual posture. A result of -1 from **player_stance** means there is no active player capsule. A low ceiling can delay standing. The existing movement rules still decide when the player may crouch. Jolt checks the proposed capsule against the character's collision mask and excludes the character itself.

To preview a path from a graph, call **sweep_character** during a physics tick on **GammaR4World** with the character ID and a world-space destination. On **GammaR4Object** pass only the destination. The query uses the current capsule and collision mask. The result dictionary contains **position** (endpoint reached) and **clear** (within 2 mm of the target). An empty dictionary means the query is unavailable. The maximum length is 8 m. The straight sweep does not step up or slide along walls. The character stays in place.

In Lua, **gre_character_state(id)** reads the active controller snapshot through the xrGame synchronization interface. It returns twelve numbers in groups of three for position, velocity, previous position and support normal. Coordinates and axes are relative to the GRE world node. If no managed character exists the function returns no values.

Enable **Direct Prop Spawn** before starting **GammaR4World**. With static collision and Jolt active, eligible CPhysicObject props use the mass, center of mass and shapes from the model. Box props use the model bounds and spawn mass. These props have no ODE shell. GRE reads OGF break thresholds for supported joints between physical prop parts. Animated models, custom collision rules and scripts that require a physics shell still depend on the previous solver.

For articulated props enable **Direct Prop Spawn** and **Characters and rigs**. GRE activates eligible assemblies inside the static collision window subject to **Motion Radius** and **Motion Limit**. For manual control use **adopt_rig** and **release_motion**.

Call **has_native_assembly()** on **GammaR4Object** to check whether a prop uses its model's shapes and joints without an ODE shell. Before activation call **GammaR4World.inspect_motion(id, true)**. The **bones**, **fixed_bones**, **joint_parents** and **joint_children** fields contain bone IDs. A child ID of −1 denotes a world anchor. Pass a zero-based index into **joints** to **drive_joint** and **joint_state**.

In a **GammaR4Object** graph, call **drive_joint(0, 0, 1.0, 60.0)** to drive the first hinge at 1 rad/s with a torque limit of 60 N·m. Set the effort to zero to disengage the motor. **joint_state(0)** returns the world anchors **anchor_a** and **anchor_b** and the reaction **force** and **torque**. Hinges also report **angle**, **lower** and **upper** in radians. An inactive joint returns an empty dictionary. To hit a moving part call **GammaR4Gameplay.submit_rig_hit** with a bone name. The **rig_hit** signal reports the impulse delivered to the body.

GRE binds joints using the authored pose before restoring the latest pose and velocities. This preserves the original angular limits across activations. Fracture and scripts that require an X-Ray physics shell need separate support.

Before A-Life removes a client object, GRE captures its last committed native Jolt state under the permanent A-Life key. Supported assemblies retain their pose and drive commands. GJP4 also stores guide twist limits and the on/off state of physically simulated hanging lamps. A-Life can keep this record while the object has no client body. Permanent deletion releases it.

When **GammaR4Save.save_world** runs, the engine writes direct Jolt bodies, articulated props and character ragdolls to a **GJP5** chunk inside the world file. Each part retains position, orientation, linear and angular velocity, and sleep state. Joints retain their rest frames and anchors. Keep **Direct Prop Spawn** enabled and use the same models when loading. After **world_loaded**, reactivate the prop with **adopt_body** or **adopt_rig** and read **joint_state**. Graph drive commands resume automatically. Older GJP1 saves contain no drive commands.

**joint_state** returns **motor_speeds** and **motor_limits** for active motor-capable joints. These vectors contain target velocities and effort limits from **drive_joint** or the joint properties. Read X for a hinge (rad/s and N·m) or a linear guide (m/s and N). For a guide, Y contains the target rotation speed about that same axis in rad/s and torque limit in N·m. **travel** gives displacement in metres. **twist**, **twist_lower** and **twist_upper** give the angle and its stops in radians. For a multi-axis angular joint use X, Y and Z (rad/s and N·m). A zero effort limit disengages that axis. Read **force** and **torque** for actual reaction loads. The snapshot represents the last committed physics step. Pending impulses are excluded. GJP5 stores prop joint thresholds and the indices of broken joints. GJP1–GJP4 do not store these fields.

Enable **Characters and rigs** and **Direct NPC Spawn** for characters. Keep **GammaR4Object** bound to the persistent A-Life key after death. Call **inspect_rig()** while the character is on the level. The **active** field indicates whether Jolt currently owns the rig. Inspection does not interrupt motion. When **native_ragdoll** is true, **bone_poses**, **bone_linear_velocities** and **bone_angular_velocities** contain the last committed scene-space values in **bones** order. **sleeping_bones** lists sleeping bone IDs. Use **rig_bone** and **joint_state** while the rig is active. **inspect_rig** returns an empty dictionary when the object is absent.

Restore requires the same model and bone hierarchy. GJP3–GJP5 record the initial joint frames, angular limits and skin offsets relative to the rigid bodies. X-Ray physics shells and saves written before GJP3 have no such Jolt data.

Call **GammaR4Save.save_world(slot)** to queue a paired checkpoint. The **checkpoint_capturing(slot, tick, frame)** signal runs on the step when A-Life closes the world file. Write graph state synchronously to **GammaProgress** in this handler. Deferred commands and changes made later miss this snapshot. Wait for **world_saved** to confirm all files in this slot. A failed request emits **operation_failed**.

Assign a unique **Region ID** to each **GammaRegion3D** under **GammaWorld3D**. Add the relevant **Node3D** nodes of the region scene to the **gamma_persistent** group. The engine stores their local transforms and also saves velocities and sleep for **RigidBody3D**. Unloaded regions apply their state on the next visit. Use **snapshot_regions()** to capture all configured regions, **can_restore_regions** to check a snapshot, **restore_regions** to apply it and **reset_regions** to restore initial values. Paired saves handle this automatically. Starting a new campaign resets region state.

Set **Observer Path** on **GammaWorld3D**. Once per physics tick, after node processing, the world samples the observer position. It services regions containing the observer first, then nearby regions within **Radius**, then regions crossed by the predicted path. **Lookahead** sets the prediction time in seconds. The path is limited to 64 m. Moving 8 m or more in one tick resets prediction. **Retention** extends the bounds of resident regions to avoid repeated loading at a boundary.

* **Streaming Limit** caps the number of scenes and collision windows in preparation, including those awaiting activation. The default is 8, with a range of 1 to 64.
* **Activation Budget** limits activations per tick and **Retirement Budget** limits unloads. Both default to 2, with a range of 1 to 32. The farthest regions retire first.
* From a graph use **set_streaming_limit**, **set_activation_budget** and **set_retirement_budget**. Lowering the cap lets outstanding reads finish. Each scene and each collision window occupies one slot. These limits do not bound memory or individual disk requests.

Set **Streaming Budget Ms** on **GammaWorld3D** or call **set_streaming_budget_ms** from a graph. The default is 1.5 ms per physics tick. Zero disables the time limit while keeping the operation count limits. The scheduler checks elapsed time between scene and collision commits. If retirement used the time slice and delayed installation, the next tick prioritizes incoming work. Workers encode captured values and decode and validate disk and memory pages. On the main thread, the scheduler can yield after instantiation, capturing authored poses and restoring saved state. Each operation, tree attachment and tree removal can still exceed the budget on its own. Split expensive scenes into smaller regions.

**GammaRegion3D.is_preparing()** reports a detached instance awaiting publication. Several ticks may elapse between **_init()** and **_ready()**. Start gameplay in **_ready()**. Turning away can cancel preparation without emitting **loaded**. During preparation **get_content()** returns null and snapshots use the last committed page. After **unloaded**, query **is_page_encoding()** to see if the region still awaits its encoded page. An explicit snapshot, reset or tree exit can wait synchronously for that job.

Call **get_streaming_costs()** on the region for the latest phase times in microseconds. Activation reports **instantiate_us**, **defaults_us**, **restore_us**, **attach_us** and **sync_us**. Retirement reports **capture_us** and **detach_us**. Read **worker_encode_us** once encoding finishes. It measures worker time that may overlap other work.

Call **get_streaming_stats()** for the most recent and longest scheduler passes in microseconds (**last_us**, **peak_us**), and counts of budget overruns (**overruns**), ticks with deferred work (**deferrals**), installations (**installs**) and removals (**retirements**) since world creation. Scheduler time excludes deferred node deletion at the end of the frame.

For X-Ray level collision, add **GammaXRayAtlas** under **GammaWorld3D**. Set **Layout** to a GRU 1 or GRU 2 layout matching the exact level version. Point **Archive Root** at the directory containing the game archive folders, or leave it empty and set **Levels Directory** to extracted levels. The built-in reader verifies CFORM bounds with a 2 cm tolerance. **Archive Root** needs no separate X-Ray executable.

* **is_space_ready(point)** checks a world-space point. **is_collision_path_ready(from, to)** checks the segment, including regions crossed between the endpoints. A registered atlas area requires a loaded Jolt window containing geometry. Outside registered areas these methods cannot guarantee ground support. Use physics queries for obstacles.
* In the **GammaWorld3D** inspector choose **Блюпринт стриминга…**. Save the graph. **can_cross(from, to)** checks a segment. For an upright capsule, use **can_walk(from, to, radius, height)**. Both points describe the feet in world space. Specify radius and total height in metres. Height must be at least the diameter. Call **configure_streaming(in_flight, activate, retire)** to set shared preparation, activation and retirement limits for **GammaRegion3D** and **GammaXRayAtlas** in this world. Inspector settings remain in effect until this call.
* A CFORM window wins a tie on priority and distance. If the observer changes cells during the read, Jolt skips the stale result. A scene can appear before the floor is ready, so check collision coverage before moving.
* For an existing **CharacterBody3D**, call **is_body_path_ready(body, destination)**. Use **is_body_segment_ready(body, from, to)** for a leg starting at another point. Both methods account for enabled shapes, offsets, orientation and safe margin. **is_capsule_path_ready** corresponds to **can_walk**. Coverage is conservative at projected corners. Use Jolt queries for obstacles.
* **GammaCharacterBody3D.advance_motion** checks the complete path within a physics tick, including step up, platform transport, each slide and floor snap. Even when both endpoints are ready, an intermediate leg can cross an unloaded area.
* If coverage is missing, the method returns **false** and **is_collision_pending()** returns **true**. In your graph, wait for coverage and retry on a later tick. Position, velocity, support and contacts still describe the previous accepted step. Avoid applying damage twice from those contacts. Calling **move_and_slide** directly bypasses this guard.
* **GammaRegion3D.is_stream_pending()** includes scene preparation and outgoing page encoding. **GammaXRayAtlas.pending_windows()** counts windows in preparation. Paused nodes hold their slots until resumed or removed. Standalone **GammaXRayCollision** nodes outside the atlas run independently.
* **GammaCharacterBody3D.is_collision_pending()** reports whether the last valid step had to wait. **GammaPlayer3D** emits **waiting_for_collision** on transitions. **GammaALife3D** retires the local node if its area becomes unavailable. The server record remains. Resolve the node by persistent key on return.
* Projectiles can use the entire loaded CFORM beyond the local Jolt window. If an unloaded area precedes the first hit, **projectile_expired** reports **unloaded**.

Keep the region IDs, scene paths and relative object paths stable. Loading rejects a changed region set or scene paths. Saves predating region snapshots use initial values. Include only mutable objects in the group. Graphs can call **snapshot_region_pages()**. Its version 2 snapshot stores each **objects** table as a byte array. Validation and restoration accept both versions.

**GammaR4Save** stores a GRP2 index (**.sav.0.grp** or **.sav.1.grp**) and separate **.grb** state files in a per-slot **.sav.pages** directory. Move that directory, the current index, **.sav** and native **.scop** together. GRP2 replaces the experimental GRP1 format. There is no automatic migration of GRP1 archives.

* Opening a slot checks the index, page presence and the state of resident regions. Resident pages load synchronously. Distant regions retain file references. As the observer approaches, a worker reads, verifies and decompresses each requested page. State is applied before **loaded**. A corrupt distant page is detected on demand. On **load_failed**, repair the file and call **retry()**. The region stays unavailable until it loads successfully.
* A **GammaRegion3D** graph can query **has_deferred_page()** and **is_page_loading()**. **GammaWorld3D.checkpoint_region_pages()** returns a version 3 snapshot. Its **page** entries reference files owned by the current slot. For a self-contained copy use **snapshot_region_pages()**. It synchronously reads all tables, so keep it out of frame loops.
* Subsequent saves to the same slot reuse unchanged pages. A worker writes changed pages before progress commits the new index. A failed commit removes newly created pages. Success retires obsolete pages. Saving to another slot creates independent storage. Native saves, progress and the index are still rewritten in full. Limits are 1 MiB of progress, a 64 MiB index, 64 MiB per raw page, 512 MiB of raw pages in total and 65,536 regions.

By default the observer activates up to 24 bodies within 8 m. Use **configure_scene_bodies(limit, radius, layer, mask)** to change the budget and collision filters. A limit of zero disables automatic activation. Outside the window, direct props keep their last pose and velocity until re-entry. They do not integrate motion at a distance.

In a graph, call **has_native_prop()** on **GammaR4Object** or pass the ID to the same method on **GammaR4World**. Use **adopt_body** for manual activation. **get_body** returns the active Jolt body. Call **GammaR4Gameplay.submit_prop_hit** with the source and prop IDs, impulse and world direction. **hit_submitted** confirms submission of the xrGame event. Read the velocity after the next simulation step.

On transfer to Jolt the engine releases the old character body, restrictors and collision shapes. For a walking NPC with navigation, **release_motion** releases the capsule and resumes movement on the level graph. For a character transferred from the legacy solver without navigation support, the method rebuilds the xrGame body using the current stance and velocity. An existing legacy grab or an ongoing physics step prevents transfer.

Add **GammaHazard3D** with a **CollisionShape3D** child. Enable monitoring and include the Jolt character motion layer (layer 3 by default) in the collision mask. In the Inspector, set the raw hit power per second for radiation, telepathy, fire and chemical burns. Graphs can call **set_exposure(Vector4)** with values in this order. Each value must be finite and between 0 and 10. Use **enabled** to turn off the area while keeping its shape. Both **affect_player** and **affect_npcs** default to on. Changes apply to characters already inside the area.

Call **character_exposure(id)** on **GammaR4World** or **character_exposure()** on a bound **GammaR4Object**. For the player, **player_exposure()** is also available. Overlapping areas add up to 10 units per second per channel before protection. The player uses the existing condition system. For living NPCs with Jolt capsules, physics steps accumulate doses and deliver xrGame hit events about every 0.1 seconds. Leaving the area or returning to navigation clears residual exposure. This node does not apply damage outside active physics.

The strongest injurious material among the support and up to eight distinct wall or ceiling contacts per step adds radiation once. A wall contact preserves the material used for footstep sounds. If sliding stops, a 4 mm capsule sweep checks the previous hazardous contact against the same collider. Use a volume to affect nearby characters without requiring initial contact. Set the body material with **set_step_material** or use an X-Ray surface. In Lua, **gre_material_radiation(index)** reads the rate from the loaded material table.

While Jolt controls the player, the player can grab movable single-body props. Enable **player_grab_enabled** on **GammaR4World**. Native input retains the xrGame visual allowlist. In a graph, call **grab_body(id)**. A successful call queues a request. Wait for **body_grabbed(id, prop)** after distance, mass and visibility checks. **held_body()** returns the ID or −1. Call **drop_body()** to let go. **body_dropped(id)** refers to a previously confirmed grab.

In the inspector, **grab_reach** sets the reach, **grab_hold_distance** sets the hold distance, **grab_mass_limit** limits the mass and **grab_force_limit** caps the pull force. Defaults are 2.5 m, 1.25 m, 40 kg and 750 N respectively. The player must be managed by Jolt inside the active collision window. A ray to the center of mass checks for obstructions. A damped spring force pulls the prop.

Use **Shift + Use** (default F) on a dead NPC or a free Jolt assembly. Repeat the action to release it. Living characters keep their regular interaction rules. In a graph, call **grab_rig(id, bone_id)** on the world or **grab_rig(bone_id)** on **GammaR4Object**. The OGF bone index maps to the corresponding physical part. Pass −1 to select a part by view direction. After **body_grabbed**, call **held_bone()** for the physical bone index. This returns −1 for a single prop or no grip.

**Grab Rig Mass Limit** caps the combined mass of the parts connected to the selected bone at 120 kg by default. If any connected part is fixed or suspended from the world, the grip is rejected. You can lift a detached piece separately. Another fracture updates the held mass without requiring a new grip.

In a graph, call **GammaR4Object.rig_component(bone_id)** with a physical bone from **inspect_rig().bones**. This works while the bodies are parked. The result contains **root_bone** (the first physical bone of the group), **bones** (its members), **mass** in kg and **anchored** (whether it has a support). An unknown bone returns an empty dictionary. When calling through **GammaR4World**, pass the object ID before the bone index. **held_mass()** returns the mass in hand or zero.

With **Characters and rigs**, fractured props stream one connected group at a time. One bone within **Motion Radius** admits the group, provided every bone has 3 m of static collision coverage. Active groups have a 2 m exit margin. A held group stays active within collision coverage. Parked parts retain their pose and velocities while simulation is suspended. Manual **adopt_rig** still admits the entire prop.

Check **rig_component(bone_id).resident** or **inspect_rig().resident_bones**. If the root is parked, **rig_bone()** returns null even when a different piece is active. Specify the bone ID and reacquire the body after streaming. All pieces still share one A-Life record.

Force acts on the selected part and the joints pull the others along. Automatic adoption requires **Characters and rigs** and an available slot. In manual mode call **adopt_rig** first. The released rig stays under physics control until ordinary retirement. Removing a held object emits **body_dropped** once.

When the player holds an object, **save_world** records the persistent identities of both parties, the physical bone and whether the body was adopted manually. The native checkpoint provides poses and velocities. **load_world** waits for collision coverage around the player, then checks the target, mass, reach and line of sight. Graphs can read **held_body()** and **held_bone()** in **world_loaded**. Removing the object releases the grip. **travel_world** leaves the object on the source map.

Enable body adoption, grabbing and static collision before loading. Automatic rig adoption requires room for the player and the rig in the motion budget. Incompatible settings reject the request before leaving the current session. If attachment fails after opening the new level, the load reports **operation_failed**. Manually adopted objects remain under Jolt control until explicitly released.

The Jolt player detects passable **flLiquid** surfaces in loaded X-Ray CFORM geometry. In shallow water the capsule follows the bed and slows down with depth. In deep water the player floats near the surface. Set the horizontal speed limit with **Swim Speed** on **GammaR4World**. The default is 2.2 m/s.

For a custom volume, add **GammaWater3D** in the same physics space and add a **CollisionShape3D** child with a **BoxShape3D**. The top face defines the surface. You can rotate the box around its vertical axis. Match the area layer to the world's **Water Mask**. Both default to layer 31. The highest overlapping surface wins. **Material Index** sets the number reported to graphs. The lower face bounds the volume. Author the solid bed and visible water separately.

Handle **water_state_changed(state)** on **GammaR4World** in a visual graph. Values 0, 1 and 2 mean dry, wading and swimming. Leaving an elevated volume may put the player in air before reaching lower water. The player's **GammaR4Object** also exposes **water_state()**, **immersion_depth()** and **water_material()**. Depth is measured in metres from the feet. The dry material is −1. The world method **set_swim_speed(speed)** accepts 0.1 to 10 m/s. Call **water_column(point)** inside the water during a physics tick. The result includes the surface and material, the **base** for GRE volumes, and the **bed** for CFORM when the query hits the bottom.

On **GammaR4World**, set **Fluid Density** in kg/m³, **Fluid Linear Drag** and **Fluid Angular Drag**. The defaults are 1000, 0.7 and 0.25. A graph can change all three with **configure_buoyancy(density, linear_drag, angular_drag)**. Density accepts 0 to 5000 and both drag coefficients accept 0 to 10. Zero density disables prop buoyancy while preserving player swimming. Invalid input leaves all three settings unchanged.

For a prop controlled by Jolt, call **body_immersion(id)** on the world or **body_immersion()** on its **GammaR4Object**. Append a bone index for a moving rig part. The result contains the submerged **fraction**, displaced **volume_m3** in m³ and **material** index. Dry or unavailable bodies return an empty dictionary. Buoyancy uses the mass and shape volume of bodies adopted by GRE. The solver samples water at one point near the bottom of each body. Shoreline overlap, tilted cylinders and compound immersion are approximate. The fluid has no current.

For vertical level ladders, enable **Jolt Physics** and static collision at startup. Set **Ladder Speed** in m/s on **GammaR4World** in the Inspector. The default is 1.8. Zero disables climbing. Approach the front face while standing. Walk into it to ascend, back up to descend, release movement to hold, or strafe or jump to detach. Keep moving forward at the top to reach the landing.

In a visual graph, call **next_ladder(1)**. The dictionary contains **id**, **bottom**, **top**, **normal**, **width** and **depth** in world coordinates and metres. Pass the returned ID plus one to continue the search. An empty dictionary means no more ladders are available or the world is still loading. Call **drive_ladder(id, direction, jump)** each physics tick on **GammaR4World** or the player's **GammaR4Object**. Direction ranges from −1 to 1. Success confirms command acceptance. Check **active_ladder()** and the world signal **ladder_changed(id)** for actual attachment. ID zero denotes release. The Jolt capsule checks the path for obstacles. This applies to loaded X-Ray ladders and player ID 0.

GammaR4World requests direct Jolt player spawning on startup when the project explicitly selects **Jolt Physics** and static collision is enabled. Automatic capsule acquisition requires nonzero character and static layers. While the static collision window is loading or unloaded, movement pauses. The controller keeps position and velocity without a timeout. Once the window loads, GRE automatically creates a Jolt capsule for the same player. If the window never loads, the player remains stationary.

In a graph, check **is_player_motion_pending()** after a game step. A true result means the player is waiting for a Jolt capsule. After **motion_entered**, fetch the body again with **get_motion(0)**. Streaming may invalidate the previous reference.

In Lua, **gre_character_backend(0, true)** also returns whether the current Jolt capsule started directly. While waiting it returns **pending** and false.

On shutdown GRE stops simulation and transfers the last pose without rebuilding the ODE capsule or waking the old physics shell. A second **shutdown()** inside the **stopped** handler is ignored. For a player spawned directly in Jolt, **release_motion(0)** in a live world returns the player to the pending state. If you switch to **Manual** during play, call **adopt_character(0)** with the collision window loaded or restore automatic management. Starting in **Manual** also requires an explicit **adopt_character(0)**. Starting with static collision disabled or another physics server bypasses direct player spawning.

In **Characters** or **Characters and rigs** mode, enable **Direct NPC Spawn** to start nearby living NPCs under Jolt. **Motion Radius** measures distance from the observer. During initial loading the player serves as the reference. **Motion Limit** includes the player. Walking stalkers with a level navigation graph keep following their paths without a collision capsule when outside the radius or over budget. GRE offers free slots to the closest eligible candidates. Occupied slots are released beyond an extra two metres or when the limit drops. **last_step.pending_characters** lists the current candidates. **motion_entered** reports a ready capsule.

Use **read_entity(id).uses_navigation()**, **GammaR4Object.uses_navigation()** or the **navigation** result of **gre_character_backend(id)** in Lua to identify the lightweight controller. Animation graphs can call **GammaR4Object.navigation_step(displacement)** or **GammaR4World.navigation_step(id, displacement)** with up to 0.75 m of horizontal displacement in world space per call. The controller checks cell connectivity and surface height. This tier has no dynamic Jolt contacts. It applies to characters still online in xrGame.

If a GRE-managed stalker dies while navigating, outside active collision coverage or with rig simulation disabled, a supported rig retains the pose without active bodies. Enable **Characters and rigs** for automatic activation. Once the window loads and a slot becomes available, the bones start at that pose without accumulated velocity or a delayed impulse.

With **Direct NPC Spawn** enabled, walking stalkers and supported ground mutants on a level with a navigation graph start navigating even in **Manual**, **Player** and with static collision disabled. In those modes GRE does not automatically assign NPC capsules. Disabling **Direct NPC Spawn** changes how new NPCs spawn. Existing managed walkers keep navigation when their capsules are released. When a wound temporarily removes a stalker's controller, healing returns the stalker to the navigation graph. Jolt assigns a capsule when a slot is available within the active area. Despawning clears this association.

In **Characters and rigs** mode, connect a graph to **ragdoll_entered(id, rig)**. When a capsule retires, GRE checks for the dead character's rig for up to 30 physics ticks. Admission depends on current position, collision coverage and the body budget. The signal provides the node containing the physical bones and joints. The previous capsule has stopped colliding. GRE measures distance from the physical root bone. Leaving the radius and coming back may emit the signal again.

For a stalker already controlled by GRE, the engine can construct a Jolt rig directly from the OGF model. Enable **Direct NPC Spawn** and **Characters and rigs**. Supported models use a **bip01_pelvis** root, box, sphere or cylinder shapes, welded parts and nonbreakable **jtJoint** joints. In this case **read_entity(id).has_native_rig()** returns true while **has_shell()** stays false. When simulation coverage ends, the live xrGame object retains the pose in memory. On reactivation, joints restart at that pose with zero velocity. Restoring a GJP3–GJP5 save requires the same character key, model and bone hierarchy.

In a **GammaR4Object** graph, call **rig_bone(bone_id)** or **apply_rig_impulse(impulse, bone_id)**. For **GammaR4World**, pass the object ID first. Use **-1** for the physical root or an OGF bone ID to select an individual body. Specify the impulse in world coordinates in N·s. The **rig_impulsed(id, bone_id, impulse)** signal reports submission to an active body.

To send another xrGame hit, call **GammaR4Gameplay.submit_rig_hit(source_id, receiver_id, bone_name, impulse, direction)**. Supply a live session object as the source, a dead NPC or articulated prop with an active native rig as the receiver, an OGF bone name such as **bip01_pelvis**, an impulse above zero and up to 10,000 N·s and a world direction. The returned token identifies the **hit_submitted** or **command_failed** response. Packet submission and physics delivery are separate events.

Connect a graph to **GammaR4World.rig_hit(id, bone_id, impulse, torque, hits)** to read the applied linear impulse and angular impulse about the centre of mass. For a welded child, the signal identifies the physical ancestor receiving the hit. **hits** counts the hits combined for that body in this step. Leaving simulation coverage clears pending impulses.

For ground mutants, set **GammaR4Spawn** to a section with a visual and species, such as **dog_normal**, **boar_normal**, **flesh_normal** or **gigant_normal**. Enable **Direct NPC Spawn** and **Characters and rigs**. When all slots are in use, the character follows the level graph. GRE creates a Jolt capsule once a slot becomes available within the configured radius. On death, GRE reads the physical root from the supported OGF skeleton. Call **rig_bone(-1)** on **GammaR4Object** in a graph to select the root regardless of its name. Flying mutants and phantoms are excluded.

For a psy-dog, select **psy_dog_normal** on **GammaR4Spawn** and bind **GammaR4Object** with **follow_spawn**. The node applies **initial_psy_phantoms** when the owner goes online if the value is between zero and **psy_phantom_limit()**. The default of −1 leaves control with the AI. In a graph, call **set_psy_phantoms(2)** to request two phantoms, **set_psy_phantoms(0)** to dismiss the group or **set_psy_phantoms(-1)** to restore AI control.

Success means the command was accepted. Spawning depends on available navigation vertices and the respawn delay. Compare **psy_phantom_target()** with **psy_phantom_count()**. The former returns the requested size, −1 for AI control or −2 for an unavailable owner. The latter counts registered phantoms. **psy_phantom_id(0)** returns the first phantom's current network ID or −1. Query IDs again when membership changes. On **GammaR4World**, pass the owner's network ID first. A graph or script order takes precedence over inspector defaults. Saving and loading restores the requested size, including explicit AI control, and matches saved phantoms to the owner by A-Life key. If the owner goes offline and returns, its order persists. New phantoms may replace dismissed ones. Query the current group again.

Use **m_poltergeist_normal_tele** or **m_poltergeist_normal_flame** on **GammaR4Spawn**. Set **initial_poltergeist_form** on the bound **GammaR4Object**. **Unchanged** preserves the current form, **Airborne** enables flight without a ground capsule, and **Solid** enables ground movement. The setting applies when the living creature comes online unless a graph or script already selected a form. The last explicit selection follows the creature through offline simulation and saves. Restoring a solid form may wait for the next AI update.

In a graph, call **manifest_poltergeist(true)** to materialize or **manifest_poltergeist(false)** to disappear. **poltergeist_form()** returns 0 during flight, 1 for the solid form and −1 when unavailable. A solid poltergeist uses navigation when no Jolt slot is available. A successful form change does not guarantee immediate allocation of a capsule. On **GammaR4World**, pass the network ID first.

To direct a ground mutant from a graph, bind **GammaR4Object** to its spawn marker. Wait for floor contact on the Jolt capsule and call **leap_to(marker, seconds)**. Place a **Marker3D** at ground height in the same world. **GammaR4World.monster_leap(id, destination, seconds)** accepts a GRE world position. Use 0.1 to 3 seconds, up to 30 m of displacement and a launch speed up to 100 m/s. For automatic capsule management, the destination must lie within loaded collision coverage with 3 m of clearance to its boundary.

A **true** result means the command was accepted. Poll **is_leaping()** on the object or **monster_leaping(id)** on the world. Walls, ceilings and other supports can change where a character lands. The capsule cannot jump again in flight. If you reduce the radius or capsule limit midair, GRE defers retirement until landing while local collision remains available.

Lua can call **gre_character_backend(id)**. A result of **jolt** means GRE owns the controller and the old body is gone. **ode** indicates an xrGame body. **conflict** indicates a mismatch between controller state and the physical body. The function returns no values for a missing controller.

In a graph, use **GammaR4World.floor_material(id)** or **GammaR4Object.floor_material()** to read the support material. **floor_material_changed(id, material)** reports changes during movement. A value of −1 means there is no mapped support. In automatic mode use **motion_left** to detect release.

On a live level the CFORM triangle material takes precedence. For other surfaces in GRE, add an integer **gamma_step_material** metadata entry to the physics body or call **set_step_material(index, surface)** in a graph. Pass −1 to clear the entry. Use an index from the loaded xrGame material table. Indices are specific to that table and are validated on contact. For a mapped support, the engine updates the material used by xrGame to select the footstep sound pair. Lua **gre_floor_material(id)** returns that index or no values if there is no match.

For a standalone **GammaCharacterBody3D**, set **gravity_enabled** in the inspector or a graph. For a managed xrGame character, call **GammaR4World.set_character_gravity(id, enabled)** or **GammaR4Object.set_character_gravity(enabled)**. Query **character_gravity** with the character ID on the world or without arguments on the object. A result of 1 allows gravity, 0 disables it and −1 means the character is unavailable.

In Lua, **gre_character_gravity(id)** returns a boolean. Pass **true** or **false** as the second argument to change the setting. Gameplay zones can override it during the next update. Disabling gravity preserves airborne velocity. Collisions and impulses still affect movement.

Use **apply_character_impulse** on **GammaR4World** with an ID and a world-space impulse in newton-seconds. On **GammaR4Object** supply just the vector. For example, an upward impulse of 160 N·s gives an 80 kg actor an extra 2 m/s before gravity. Calls accumulate until the next physics tick. An accepted relocation clears pending impulses. The velocity change is limited to 90 m/s per tick.

In Lua, **gre_character_impulse(id, x, y, z)** uses GRE axes relative to the level root. For a managed capsule it routes through the same xrGame function as external gameplay impacts. The graph and Lua entry points reject zero, invalid vectors and inputs above 10,000 N·s. They require a character under GRE control.

Placing A-Life items
--------------------

Add **GammaR4Spawn** as a child of GammaR4World. Set Level Name and Section to names from the game configuration. To test on Zaton, use ``zaton``, ``bandage`` and local position (256.24, 20.01, -550.824). The marker and GammaR4Object follow translations and rotations of the world. Use unit scale.

Keep **GammaR4Spawn** markers for multiple maps in the same scene. Set **Level Name** and enable **Auto Spawn**. For example, put a lamp on **zaton** and a medkit on **jupiter**. Each marker waits for its own level and uses its saved A-Life key on return. Keep node paths and sections stable across sessions.

Connect **GammaR4World.level_activated(level_name)** in a graph or call **active_level_name()**. The signal follows key restoration and object list refresh, including when loading a save on the same map. Wait for **activated** on first placement. On return, watch **GammaR4Object.online_changed** and check body availability with **get_motion**. The **travel_world** operation reloads the level within the same session.

For streamed content, put **GammaRegion3D** under **GammaR4World** inside **GammaWorld3D**. Choose **Scene Path** and a unique **Region ID**. The region scene can nest **GammaR4Spawn** and **GammaR4Object** under other nodes. Both find the enclosing world automatically. Choose **Spawn marker** on the object and assign the marker. Use **GammaR4Save** for travel and checkpoints.

The region page stores the A-Life key by the marker's relative path inside the scene. Keep that path, section, map name, region ID and scene path stable. On re-entry **restored** reports a binding even when the client body is absent. A value of −1 means there is no current slot. Automatic placement skips a previously recorded key. Changes to joint limits survive reloading the scene.

While an accepted spawn request awaits its A-Life reply, the engine holds the region in memory. For your own asynchronous operation, call **hold_content(owner, true)** on the region with a node in the streamed scene and **hold_content(owner, false)** when finished. Holds are per node and do not stack. **is_content_held()** checks for active holds. Before moving a character, wait for **GammaWorld3D.is_body_path_ready(body, destination)**. A hold cannot prevent a developer from explicitly deleting the scene.

For a drawer, set **GammaR4Spawn** to **physic_object**, set **Physics Visual** to **dynamics/door/stol_8_ph_door** and select **Skeleton**. Choose **Characters and rigs** on the world. Place the marker on the navigation grid at unit scale. The marker's full 3D rotation is applied. The rigid skeletal OGF path is relative to meshes. For a chain, choose **Fixed Chain** to attach it to the world or **Free Chain** to leave it unattached. **Chain Mass** sets the total mass in kg. **Skeleton** uses the authored bone masses.

Chains use the collision primitives authored on the bones. Child bones without a physical shape, including light volumes, follow the nearest physical ancestor. Check **inspect_rig().bones** for the actual physical bone IDs. Give the root a collision shape. Recreate older test saves if the chain's body count changed.

Under **Breakable Joint** on **GammaR4Spawn**, select **Break Joint Index** to override a joint on initial spawn. Leave −1 to keep the model settings. Set **Break Force** in N and **Break Torque** in N·m. Zero disables that threshold. Use only force for unconstrained ball joints.

In a graph, call **GammaR4Object.set_joint_break_limits(index, force, torque)**. This also works while the prop is parked. When a joint breaks, **GammaR4World** emits **rig_fractured(id, joint_index, force, torque)** with the measured loads. Check **is_joint_broken(index)** or read **broken_joints** and **break_limits** in **inspect_rig()**. Pass the object ID first when calling the corresponding world methods.

Breakage is permanent. Neighbouring joints keep their indices. Separated parts move independently but share one A-Life item and save key. For a broken joint, **joint_state** returns an empty dictionary and drive commands fail.

Under **Sliding Guide**, choose **Guide Index** from 0 through 31. Leave −1 to keep the original OGF limits. The inspector shows **Twist Lower** and **Twist Upper** in degrees on either side of zero. The graph method **GammaR4Object.set_guide_twist(index, lower, upper)** takes radians. Two zeros lock rotation. **drive_joint(index, 0, speed, effort)** controls travel in m/s and N. Channel 1 controls twist in rad/s and N·m. Zero effort disables that motor.

An object outside the Jolt radius may still be active in xrGame. In that case the graph updates the native assembly without creating any bodies. Motion resumes when the object returns within range and a physics slot becomes available. The command returns **false** for objects unloaded from the client world. Saved settings take precedence over the marker defaults on load.

For a hanging light, choose **lights_hanging_lamp**, **Skeleton**, **dynamics/light/light_illicha_1** and **bone_lamp**. Disable **Snap to Ground** and raise the marker up to 3 m above the floor. On this model rotate the marker 180° around Z to point the cable downward. The root stays fixed. Set the light color, brightness, range and shadows before spawning.

For a graph, disable **Auto Spawn** on the marker and call **spawn_lamp(visual, bone)** or **spawn_physics(visual, mode, mass_kg)**. Bind **GammaR4Object** to the marker in advance. Wait for **activated**. Call **set_lamp_enabled(false)** to turn off a lamp. **lamp_state()** returns 1 for on, 0 for off and −1 when unavailable. For the drawer, wait for **has_native_assembly()** and a physics body in the world, then call **drive_joint(0, 0, -1.5, 300)**. The tested meshes come from local game data. Breakable and animated skeletons are outside this test.

To follow a specific A-Life object, select **Spawn marker** or **Persistent ID** on **GammaR4Object**. Set **Persistent Key** to the 16 hexadecimal digits returned by Lua **level.gamma_id(slot)**. **Network ID** follows the current occupant of a slot, which may change after deletion.

In a graph, call **GammaR4World.persistent_id(slot)** and pass its result to **GammaR4Object.follow_identity(identity)**. The world's **resolve_id(identity)** also finds offline residents and returns −1 after removal. **read_persistent(identity)** reads client state only for an active object. In Lua, use **level.gamma_slot(key)** and **level.gamma_owner(key)**. Keep the key as a string in Lua to preserve every bit.

The **persistent_entered** and **persistent_left** signals report objects entering or leaving the client snapshot. Call **GammaALife3D.get_persistent_resident(identity)** to find a loaded scene instance. IDs persist with the A-Life registry within one campaign. A new game issues new IDs. Saves without a GRI1 registry cannot restore old slot-based bindings.

The marker creates one A-Life object per session. Supported sections include S_FOOD and AMMO_S with a visual, the firearms listed in r4_items.gd, AI_STL_S stalkers such as sim_default_stalker_1 and ground mutants. The spawned signal means server registration. Wait for activated before changing the attitude of an online character. For event-driven placement, disable Auto Spawn and call spawn() after world_ready. The spawned signal carries the network ID. The failed signal reports errors. You can correct the marker and retry after failure.

The engine checks the navigation cell beneath the marker and maps it to the game graph through the cross table. The height must be between −0.35 and 3 m relative to the navigation plane. Snap To Ground sets the initial height to 12 cm above that plane. Use manual height for tables and shelves. The scene stores the marker. The item belongs to the running A-Life session. The all.spawn file stays unchanged.

Call the game VM
----------------

Only run trusted projects. On Start loads a local Lua file in preference to Startup Lua text. The in-game VM runs the code when the level becomes ready. Use startup_finished or submit code from GDScript and handle reply. Server queries use the same asynchronous queue. Zero means the request was declined.

.. code-block:: gdscript

   func _ready():
       var world = $GammaR4World
       world.reply.connect(_on_reply)
       world.world_ready.connect(func():
           world.execute_lua("return level.get_time_hours()")
           world.query_alife(0)
       )

   func _on_reply(token, response):
       if response.status == 0:
           print(token, response.text)

Use short, nonblocking scripts. The queue holds 32 requests. Up to four run per game tick. Each chunk accepts at most 8,191 UTF-8 bytes and returns one string, number, boolean or nil. Text is limited to 2,047 bytes. Script errors return a nonzero status. The VM is shared with the game.

Enable **Start In Menu** on **GammaR4World** to show your project menu first. GRE mounts the files and initialises the core, then emits **menu_entered**. Connect the new game button to **new_game()**. To continue, list candidate slots with **GammaR4Save.checkpoint_slots()** and pass a selected slot to **load_world(slot)**. The list reads local manifests. Selection also verifies the native version and SHA-256 digest. On rejection before the level starts, **operation_failed** fires and the menu remains available. Handle **world_restored** separately from **world_ready** to avoid repeating initial quests.

During play, unpause before calling **load_world(slot)**. GRE checks the regional archive and the A-Life file before retiring the current level. A failed preflight leaves the current world running. After an accepted request, wait for **world_restored(slot)** before accessing world objects. During the transition **execute_lua** and **query_alife** return 0. The old level emits **stopped** to clear bindings. Show your menu only on **menu_entered**. Direct reload skips that signal and **world_ready**. The previous physics node's instance ID is invalid. Resolve the entity again by its persistent key. Handle **resume_failed** if startup fails after the old world has been released.

Call **set_game_paused(true)** to pause. Observe **pause_changed** or query **is_game_paused()**. Set **Process Mode → Always** on the menu node to receive input during pause. Call **set_game_paused(false)** to resume or **return_to_menu()** to leave. GRE pauses the scene tree and physics together. Requests during loading, saving or trading are rejected. If another system paused the tree, that system must resume it.

To return to your menu, call **GammaR4World.return_to_menu()**. A **true** result means the request was queued. Show the menu on **menu_entered**. Requests require an active simulation step, completed loading and no pending trade or checkpoint. GRE releases its own pause to complete the transition.

GRE releases the level, bodies and game queues. **stopped** reports the end of a world. **in_menu()** indicates the core remains loaded. Call **new_game()** from this state. Use **new_game_starting** to clear custom graph state. Automatic spawn markers and squads run again on **world_ready**. GammaProgress linked to GammaR4Save clears current progress and leaves checkpoint files on disk.

**shutdown()** closes the core and emits **runtime_closed**. Use it when exiting the application. Keep the original world node and data mount for another campaign in the same process.

X-Ray audio is disabled. On supported single levels, Native Level starts R4 without creating a D3D11 device. Native Level keeps color and depth on the GPU when sharing a D3D12 queue. Other paths transfer frames through CPU memory. See the shared world section for collision, impulses, A-Life queries and Lua events. Ordinary viewport meshes use depth compositing. To include rigid and skinned meshes in the R4 lighting and ray passes, use **GammaR4Geometry3D** with **Game World**. The snapshot buffer scales with the client object count. Editing spawn files and navigation graphs is outside this interface.

Build boundaries
----------------

The Windows development build keeps the upstream OpenGL and Vulkan paths. Horizon selects D3D11 or D3D12 independently. Upstream export templates do not contain the GRE classes. The bundle includes the GRE Windows x64 release player. See :doc:`build` before following upstream platform and export instructions.

Camera colour gradient
-----------------------------------------

Assign a **Gradient** resource to **Color Gradient** in **GammaR4World** with **Native Level** enabled or in a standalone **GammaR4Geometry3D**. Set shadow colours on the left and highlights on the right. **Gradient Strength** blends the effect from 0 to 1. For geometry with a **Game World** assigned, edit the gradient on that world. Save the resource to reuse it in other scenes.

In a graph, call **set_color_grade(ramp, strength)** to change the resource or **set_gradient_strength(strength)** to change the blend. Editing the stops updates the next frame. Call **set_color_grade(null, 0)** to return control to xrGame camera effects. Those can use one or two uncompressed 32-bit BGRA or RGBA DDS maps. Compressed DDS ramps are currently unsupported.

The ramp maps the mean RGB value to a colour using 256 samples at 8 bits per channel. Alpha is ignored. HDR retains highlight headroom. Grading runs before the GRE interface and stays out of the lighting history.

Depth and ray tracing in Native Level
-----------------------------------------

With DXR active, a depth pass selects visible surfaces before shading. Level geometry, characters and ground cover share poses, wind and foliage masks across both passes. Water and translucent materials draw after opaque geometry. The pixel shader traces rays inline. The **dispatches** field in **lighting_report** counts separate compute dispatches and can stay at zero while inline DXR is active.

To check a Windows export, run **tools/check-gre-player.ps1** with the prepared graph project and **-NativeFrame -DXR**. The xrGame log records query and hit counts for shadows, reflections, first and second bounces and fog. These numbers verify the effects. Measure frame time in a normal run with counters disabled.

R4 geometry without a game session
-----------------------------------------

Use Windows x64 Forward+ with the D3D12 driver on the main render thread. Add **GammaR4Geometry3D**, assign **Source** to a subtree containing MeshInstance3D nodes and make a perspective Camera3D current. Optionally assign **Sunlight** to a DirectionalLight3D. No game data or X-Ray session is required. This path shares the GRE command queue, color target and depth with the rest of the viewport. Imported meshes keep their collision. Dynamic GRE meshes can occlude the R4 layer.

With **Follow Physics** enabled, meshes under RigidBody3D, CharacterBody3D and AnimatableBody3D follow their physics body. For motion from a graph or an animation, add a MeshInstance3D to **Moving Meshes** before starting. The source node stays in place in the hierarchy with its draw layers temporarily disabled. R4 tracks position, rotation and visibility. Call ``rebuild()`` after changing scale, surfaces or membership. Meshes hidden at startup are skipped.

DXR includes opaque moving parts whose bounding spheres intersect the 24 m camera neighbourhood. The dynamic budget is 65,536 triangles. Nearest parts take priority on overflow. Transparent surfaces use rasterization. When the poses and static scene remain unchanged the renderer reuses acceleration structures in each of its three frame slots.

Change fog, wetness, focus, aperture, distance or ray tracing on the node. **HDR Peak** above 1 selects FP16 output to GRE. This does not configure an HDR monitor. Query ``frame_data()`` for draw counts and ray geometry. Use the **started**, **failed** and **stopped** signals to drive a graph. Stop restores source visibility. Call ``rebuild()`` after changing static meshes or materials. It performs a synchronous upload.

One active submission per process supports triangle surfaces with normals and base color, an optional RGBA texture, alpha cutout and alpha blending. Custom shaders, skinning and blend shapes are excluded. The DXR scene uses opaque triangles up to the backend budget.

Loading an X-Ray level in GRE
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

1. Use a D3D12 project with **Camera3D** and **GammaR4Geometry3D**. Leave **Game World** empty. Set **Level Directory** to the directory holding ``level`` and ``level.geom``. Point **Texture Directory** at the shared DDS tree. Local textures take priority. Files must be accessible as original bytes at runtime. For a PCK, include the raw files explicitly or use an external directory.
2. Enable **Level Collision** to stream Jolt collision from ``level.cform``. Assign **Collision Target** to the player. Otherwise the component follows the world observer or camera. Set **Level Collision Layer** to a layer included in the character mask. Wait for **collision_window_ready** before enabling movement.
3. Place and rotate the node without scaling it. Rebuild after moving the level root. The static meshes, DXR geometry and collision share that transform. Optional **Source** meshes already use scene coordinates.
4. For graph control, disable **Auto Start** and call ``open_static_level(directory, textures, true)``. Use **started** for the first image and ``get_level_collision()`` for the collision body. Call ``stop()`` to release both. Export with the legacy R4 runtime disabled for a standalone GRE project.

To use the original local CoP DB archives on Windows, leave **Level Directory** empty. Set **Archive Root** to the installation containing the levels, resources, localization and patches folders. Enter the folder name, for example ``zaton``, in **Archive Level**. Graphs can call ``open_archive_level(root, id, true)``. Keep the installation external to the project and supply the path on each machine.

With both directories set, **Level Directory** supplies the entire geometry and collision set. GRE looks for DDS files there, then in **Texture Directory**, then in the archived level of the same folder name and finally in the archived shared textures. Patch archives override base entries. Clear **Archive Root** to work entirely from loose files.

For direct graph access, create a **GammaXRayDatabase**, call ``mount(absolute_directory)`` once on the main thread, then ``has_file(path)`` or ``read_file(path, limit)`` with a gamedata-relative key. The default read limit is 64 MiB and the maximum is 512 MiB. A missing entry, bad CRC or exceeded limit returns an empty byte array.

This mode reads one static level. Its geometry and base textures load synchronously. Only the collision window moves asynchronously. It does not start xrGame, scripts, NPCs, A-Life or quests. The DXR pass uses nearby opaque surfaces within the triangle budget. Material effects are inferred from names. The complete X-Ray shader library, lightmaps and detail grass are outside this import.

Standalone A-Life graph and object streaming
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Add **GammaLifeRoutes3D** under **GammaWorld3D**. Select a local installation in **Archive Root** or provide a version 10 CoP ``all.spawn`` in **Spawn File**. The file takes precedence. Assign a node path relative to the routes node for each level name in **Region Anchors**. Use the actual level root without scaling. The original global offsets can overlap.

* **GammaLifeGraph** reads common spawn fields, vertices, directed links and travel costs. ``find_spawns(section, region)`` returns spawn IDs, distinct from runtime network IDs. ``nearest(region, world_position)`` resolves a vertex through the anchor. ``find_route(start, finish)`` excludes blocked vertices. An empty result means no route.
* Use the **Gamma Routes** inspector template to run ``send_to(id, destination, speed_mps)`` after **graph_loaded**. Set both ID pins. The default −1 prevents unintended movement. Travel starts at the associated vertex. Close a vertex to stop before it. Reopen it to continue. Listen for **route_blocked**, **region_changed** and **arrived**. During interlevel transit ``spawn_state(id)`` has no world position. To drive the simulation from an external clock, set **Time Scale** to zero and call ``advance(seconds)``.
* Map a moving spawn ID to a **CharacterBody3D** scene with a collision shape in **Actor Scenes**, or use ``set_actor_scene(id, scene)``. Set **Observer** or use the world observer. Nearby bodies use a Jolt sweep on each physics frame. Distant records use **Tick Seconds**. A blocked sweep holds the route at its previous valid position, even across unload and restore. Listen for **actor_online**, **actor_offline** and **obstruction_changed**. Use ``clear_obstruction(id)`` only after removing an obstacle while the body is offline. With actor scenes assigned, call ``advance`` during physics processing.
* Do not assign a moving actor to the prop layer. Without a local grid the character follows straight segments between vertices.
* For a physical fall, place a **GammaSkeletalModel3D** directly under the route's character. Use **Packed Model** and enable **Auto Start**. On a fatal impact or blood loss a loaded model inherits the movement velocity. The actor leaves the live registry. **Fallen Limit** bounds the number of physical skeletons, **Fallen Radius** bounds their distance, and **Fallen Seconds** uses elapsed physics time independently of the travel clock. Set the limit to zero to disable falls. Use **actor_fell**, **fall_released**, **fallen_model** and **release_fallen** from graphs. Saved routes retain death. Transient physical poses are discarded on restore or unload. Offline deaths create no bodies.
* Add **GammaSpawnLayer3D** under the world. Assign **Routes** and map section names in **Scenes** to project scenes with a **Node3D** root. Use **RigidBody3D** for physical props. The layer indexes local positions in 64 m cells. Radius, retention, active cap and activation budget limit scene creation. Only use this layer for props, as it tracks initial placements and subsequent physics, independently of route travel. Call ``take_object(id)`` to remove a live item and obtain its record.
* Save both ``capture_state()`` results separately using binary Variant serialization. After loading the same spawn GUID, call ``restore_state(data)`` on each component. This preserves travel, closed vertices, removed items, poses and rigid body velocities. Custom scripts and inventories need their own persistence.

These components work without xrGame. They do not import full class-specific spawn packets, game saves, squad scripts or NPC behavior.

Local navigation and ground contact
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Use **GammaLifeRoutes3D** with a matching CoP version 10 ``level.ai``. The loader checks the region GUID, cell order, coordinates and links before publishing a grid. All point queries use GRE coordinates. The original level frame is local to its anchor.

* Set **Navigation Regions** to the names of maps to load synchronously from the local installation at startup. For background loading use ``request_navigation(region)`` and wait for **navigation_ready** or **navigation_failed**. Call ``load_navigation(region, bytes)`` for a loose file. Use ``release_navigation(region)`` to cancel a pending request or release an unused grid. A physical body pins the grid for its current cell path. After demotion, an offline actor keeps only the current path points, IDs and distances. A running job releases its grid reference when the batch completes.
* Enable **Stream Navigation** for anchors of type **GammaRegion3D**. Their loaded content requests a grid and unloading cancels a pending read or schedules release. The background worker validates one grid at a time. Explicit startup regions stay loaded. A previously offline character is placed at the corresponding fraction of the detailed path before activation.
* Use ``nearest_cell(region, world_position)`` to pick a node. ``find_cell_path(region, start, finish, blocked)`` returns cells, local points, cumulative offsets, total length and the number of visited cells. A failed or over-budget search returns an empty dictionary. The **Search Budget** limits expanded nodes per search. The cache holds up to 128 paths per grid. Direct queries, manual ``advance`` steps and commands at zero **Time Scale** run synchronously.
* With the automatic clock, ``send_to`` confirms acceptance. A single worker handles local routes and detours. **Paths Per Batch** allows 1 to 16 searches. At most one batch publishes per physics frame. Identical queries share a job. When all 128 slots are busy, the actor retries on its next tick. Actors wait in place while searches run. Graphs can call ``pending_path_count()`` and listen for **path_search_finished** (region, start cell, end cell, success). Use **arrived** for actual arrival.
* For a moving character set the scene root at its feet, with the collision shape above the origin. Enable **Follow Floor** and include terrain in its collision mask. **Floor Probe** controls vertical support search and **Step Height** bounds step clearance. Sweeps check every segment crossed. The **rerouted** signal reports a replacement path around a blocked cell. **Max Detours** caps retries per edge. The character stops when no passage is found.
* ``path_cells(id)`` returns the current local route. For loose files, reload the matching grid before restoring a save. For archives, GRE synchronously reads missing grids one at a time to validate links and rebuild path geometry without mounting the regions. After the current path ends, unmounted maps use the coarser game graph. A directed link between maps represents transit, without a walkable corridor across the map boundary.

LTX settings, inventories and consumables
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

**GammaSettings** reads a CoP-style LTX tree. Use **load_directory** for UTF-8 project data. Include all original LTX files in the export filter. For a local CoP database use **load_archive** with the default Windows-1251 decoding. Includes are relative to the including file under the configs root. Later parents override earlier parents and explicit values override both. Read the resolved fields with **get_fields** or **get_text**. A failed load keeps the previous tree intact. Use **last_error** in a log. Loading is synchronous.

#. Add **GammaInventory** to a character. Assign its **Holder** and a unique **Inventory Key**. By default the key is the scene path. For placed objects assign **GammaSpawnLayer3D** to **Layer** and leave **Config Directory** empty to share the settings of the routes node. For custom supplies select **Config Directory** or call **configure** with a shared settings object.
#. Create **Gamma Inventory** from the inspector. After **inventory_ready** the graph calls **grant**. Enter a section, condition and ammunition count. An empty section does nothing. The value −1 uses a full box or empty magazine. IDs from 65536 belong to generated supplies. They have no placement to drop back into the world.
#. Call **pickup** on a nearby live spawn, **move_item** with ``ruck``, ``slot`` or ``belt``, and **drop** to return a placed item to its level. **transfer_to** requires distinct keys and shared settings. Placed items also require the same layer. Quest items cannot be transferred or dropped. Connect **load_changed** or query **can_walk** in your controller. Players can pick up excess weight. NPCs reject overweight transfers.
#. **reload_weapon**, **unload_weapon** and **spend_round** account for loaded rounds and partial boxes. Each magazine holds one cartridge type. Firing cadence, projectile hits, attachment bonuses and upgrade effects are outside this component.
#. Assign **GammaActorCondition** for immediate and timed consumable effects. **use_item** consumes one portion on success. Boosters of the same type replace each other. Disable **Automatic** and call **advance** in seconds for an external clock. Modifiers affect health, power, radiation, bleeding, satiety and carrying capacity. Other booster values are exposed for graph consumers.
#. Save the binary Variant returned by **capture_state** for each component. Restore the matching graph and spawn layer before inventories and conditions. **restore_state** rejects incompatible ownership and invalid ammunition counts. These records use GRE serialization. Original xrGame saves require a separate importer.

First-person movement on Jolt
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#. Place **GammaPlayer3D** at the feet with unit scale, upright, under **GammaWorld3D**. The node creates a capsule and uses **Camera** or creates its own. Point the world's **Observer Path** at the player if it drives streaming.
#. Assign **Inventory** and its **Actor Condition**. The controller uses the actor section from the inventory settings for dimensions, camera offset, acceleration, jump speed, movement coefficients and fatigue. **Walk Speed** is a GRE setting in metres per second. Disable **Metabolism** to supply your own stamina and hunger model. Existing weight and condition limits still apply.
#. For streamed terrain assign **Level** with **Level Collision** enabled or an existing **Collision Window**. Include the terrain layer in the collision mask. Motion waits for coverage. For fixed GRE geometry leave both references empty.
#. Enable **Capture Mouse** for mouse look on startup. Use WASD, Shift to walk, X to sprint forward, Ctrl to crouch, Ctrl with Shift to crouch lower and Space to jump. F traces from the camera using **Interaction Mask**. Include both objects and walls. A reachable item from the same spawn layer goes into the inventory. Other hits emit **used_object**.
#. Choose the **Gamma Player** graph in the Inspector to set walk speed and step height. A value of -1 preserves the property. For custom controls disable **Local Input** and call **drive**, **look** and **request_use**. Positive Y moves forward. Send zero axes to stop. **jumped**, **landed**, **stance_changed** and **waiting_for_collision** can drive other graphs.

**Push Mass** controls impulses on rigid objects. The actor's **ph_mass** overrides it on profile load. The collision speed is measured along the surface normal relative to the other body. **Damage Scale** at zero disables impact damage while retaining contact signals. Use **immunity_section** to override the actor's difficulty profile. Graphs can listen to **impact** or call **apply_impact** with speed in metres per second. Do not feed the signal back to that method or the hit will be counted twice.

With an actor condition assigned, a strike above the configured threshold reduces health and stamina. The outfit and helmet in slots 6 and 11 absorb damage according to their current condition and receive wear according to their own strike immunity. Timed protection applies after armour. An impact does not cause bleeding.

Swimming, ladders and weapon animations require additional gameplay logic. Use one player per controlled collision window.

Weapons and projectile contacts
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#. Add **GammaWeapon** under **GammaPlayer3D** inside **GammaWorld3D**. It can use the player's inventory, body and camera automatically. For another character assign **Inventory**, **Shooter** and **Aim**. Orient the aim node along local negative Z. Optionally supply a **Muzzle**. Include the layers for terrain, props and targets in **Collision Mask**.
#. Place a magazine weapon in an inventory slot and supply compatible ammunition. Select **Gamma Weapon** in the Inspector to set the slot and firing mode. Mode 0 uses the last mode in the weapon section, 1 selects single fire, -1 selects automatic fire when supported. Set **Reload Seconds** or call **finish_reload** at the magazine insertion event. **cancel_reload** keeps both counts intact.
#. Enable **Local Input** for the current camera. Left mouse fires, R reloads, 2 and 3 select slots 1 and 2, V changes mode. For a graph, send both press and release through **trigger** and use **request_reload**. **discharged** emits the item, salvo ID, projectile count and origin. Handle **misfired** or **empty** separately. A reload clears a jam.
#. The world owns the projectile queue. **projectile_hit** reports the salvo, pellet, shooter ID and key, position, velocity, distance, collider, face and material when known. A body or its ancestor can handle **gamma_projectile_hit** and return health lost. **projectile_expired** reports range, loss of speed or missing region coverage. Graphs can also call **launch_round** with world-space velocities and a profile containing a positive range. The queue accepts up to 4096 active projectiles and up to 64 per salvo. A rejected salvo returns zero.
#. To identify a hit bone, add **gamma_bone** metadata to its collision shape. With only a capsule the player estimates a body zone from height. Slots 6 and 11 use local armour and condition. **GammaLifeRoutes3D** keeps wound state for routed actors and emits **actor_wounded** and **actor_died**. Its save contains injuries. In-flight projectiles are transient.

On Windows the standalone X-Ray terrain reader can query static faces outside its current Jolt window using the existing level index. A distant face has **source_face** set and **face** equal to -1. Enable **Jolt Physics 3D / Queries / Enable Ray Cast Face Index** for material data from near meshes. Unloaded dynamic objects cannot be hit. The current model stops on first contact. It does not simulate wall penetration, ricochets, animated weapon models or explosive rounds.

Skeletal models and motion banks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#. Add **GammaSkeletalModel3D** to a scene. On Windows set **Archive Root** to the local installation and **Visual** to a mesh path. For loose sources select **Model File** in the project. Keep the original meshes and textures directories. **Load model** creates a preview. The original files stay external.
#. Select **Motion Bank**, starting at zero, and enter a clip name in **Initial Clip**. Use **Load animation** to add a clip. The preview uses ordinary **Skeleton3D**, **MeshInstance3D**, **Skin** and **AnimationPlayer** nodes. The first request indexes the selected OMF file. Only selected clips are decoded. **release_bank** discards the packed source for that bank while retaining decoded animations.
#. Use the Inspector's save-model action to create an editable binary scene in your project. The packed root contains the model and the clips loaded so far. **Clear preview** removes the generated instance. Packaging game content is a separate author decision.
#. The **Gamma Animation** graph plays a named clip and bank on **model_ready**. Call **available_clips**, **select_clip** or **play_motion** to switch motion from other graphs. **load_section** resolves an inventory visual or the first-person variant with a shared database and settings.
#. On **GammaWeapon** assign **Model**, **Motion Bank**, **Idle Clip**, **Shot Clip** and **Reload Clip**. Set **Reload Fraction** between 0 and 1 to commit ammunition at that position in the clip. Pausing or changing the playback speed affects the transfer. The default -1 retains the timer.
#. For D3D12, load the model before rebuilding **GammaR4Geometry3D** and include it under **Source**. Meshes are uploaded once. The renderer reads the animated pose each frame. Rebuild after changing topology, materials or bindings.

The importer supports OGF v4 skeletons, up to four bone influences, local rest transforms, joint metadata, DDS albedo and OMF motion tables v3/v4. The highest detail sliding window is selected. Full material reconstruction, layered animation and automatic distance LOD remain incomplete.

Assign a saved scene to **Packed Model** or call **load_packed**. This source takes priority over loose files and archives. Only clips included at save time are available. Each instance owns its animation playback settings. Stop physics before saving.

For a physical fall use Jolt Physics and a model at unit scale. Choose **Ragdoll Layer** and **Ragdoll Mask** for the scene. Assign **Death Source** to a **GammaActorCondition** before entering the tree to start on death, or enable **set_ragdoll** in Gamma Animation and choose a world velocity in metres per second. The current pose becomes the starting pose. The direct parent character's collision layer is temporarily cleared when **Replace Character Layer** is enabled.

Use **bone_body**, **bone_joint** and **push_bone** with OGF bone names. Unbreakable rigid sections share a body and preserve separate hit shapes. Shapes marked **sfNoPhysics** are skipped. **set_ragdoll(false)** restores the previous local pose and playback state. Listen to **ragdoll_changed** for explicit mode changes. The solver uses hard limits. Source spring response and blending back into a get-up motion are still pending.

**GammaSkeletalModel3D** uses the original **flBreakable** limits. Breakable welds join separate bodies. To change a bone at activation, enter its name and a **Vector2** in **Bone Break Overrides**. X sets force in N and Y sets torque in N·m. Zero disables that channel. Pin joints require a force threshold to break. Remove the entry to restore the OGF defaults on the next activation.

For a live joint use **set_bone_break_limits(bone, force, torque)** in a graph. **bone_break_limits** returns the thresholds or **Vector2(-1, -1)** for a missing connection. **bone_fractured** reports the bone name and both measured loads. After fracture **is_bone_broken** returns true, **bone_body** remains available and **bone_joint** returns null. Restarting physics rebuilds all joints. For persistent fractures across world saves, use direct **GammaR4World** props.

For a shared frame, assign **Game World** on **GammaR4Geometry3D** and enable **Native Characters** on **GammaR4World**. The game camera selects animated meshes from both GRE and xrGame. In Gamma Optics, **configure_native_characters** controls distance (10–400 m) and ray visibility. Tracing also requires an active DXR path and shares a 24 m, 65,536 triangle budget. **native_skins** counts bone matrices per submitted surface. The standalone path uses a 120 m limit.

Rendering GRE objects in a game level
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Set **Game World** on **GammaR4Geometry3D** to the **GammaR4World** of the same viewport. Enable **Native Level** on that world and select a source subtree. The game supplies camera, weather, exposure and ray settings. The layer uses the level's D3D12 color and depth targets. All submitted meshes follow rigid transforms, including edits from a graph. **Trace Characters** controls character skins independently.

A successful ``rebuild()`` queues a submission. Wait for **started** before relying on its presence in the frame. Only then does GRE clear the original draw layers. The masks return on fallback, world shutdown or ``stop()``. The latter detaches the geometry while the game keeps running. Only one submission can own a world. A replacement uploads just the new set. Level buffers stay resident. The graphics queue retains earlier sets until their frames finish. Building a large replacement still takes work on the main thread. Use transforms and visibility for movement. Keep the world's transform rigid. This feature adds rendering only. Use physics bodies for collision.

The **Блюпринт материалов…** inspector button on **GammaR4Geometry3D** creates a **Gamma Materials** graph with the function ``apply_albedo(item, surface)``. After **started**, edit the active surface material's albedo color or texture. Call ``refresh_material(item, surface)`` on **GammaR4Geometry3D** from a script or graph. Pass a **MeshInstance3D** under **Source** and a zero-based surface index. For a shared material, repeat for each affected instance and surface. A return value of ``true`` means the edit was accepted. Frames already queued may still show the previous texture. Both rigid and skinned meshes in the game world support this operation. Use ``rebuild()`` when replacing a mesh or changing its topology, skin binding or transparency class.

Use **Render Scale Percent** or call ``configure_render_scale(percent)`` from a graph. The range is 50 through 100 on both axes. At 75%, a 2560 × 1440 frame renders at 1920 × 1080. The GRE canvas keeps its original resolution. **GammaR4World** controls the shared game frame. **GammaR4Geometry3D** controls a standalone view. This is a fixed scale. Resizing waits for the GPU and resets frame history. Avoid changing it every tick.

With **Native Level** enabled, disabling post-processing preserves the native D3D12 output and HDR setting. The ``--gre-basic-r4`` launch option independently selects compatibility mode.

For a level with version 3 ``level.details``, set **Ground Cover Distance** on **GammaR4World** or a standalone **GammaR4Geometry3D**. The default distance is 36 m. In a shared frame the world owns this setting. Graphs can call **configure_ground_cover** with 0 to 56 metres. Zero stops drawing and keeps the loaded field. Out-of-range values return false and leave the previous setting intact. After the next frame read **ground_cover_instances** and **ground_cover_draws**.

The renderer batches plants by model and reconstructs placement from the density grid and terrain triangles. Provide the model textures, usually ``build_details.dds``. Placement may differ from the original R4. Plants grow on terrain only. They have no colliders and are excluded from ray acceleration structures.

The standalone frame uses only D3D12 and nine Shader Model 6 programs. Build it with the Windows SDK including DXC. The compiler dependency check rejects D3D11 headers in the two native graphics units. Switching between SDR and HDR replaces the output surface and resets temporal history while retaining geometry and ray acceleration structures.

Presentation in the Windows editor
----------------------------------

**Native Level** starts enabled for new worlds. With one main camera and a shared queue, the game submits the world before the legacy device frame begins. Sector selection and spatial light updates still run. Use GRE controls for the HUD. Legacy render callbacks, including the old UI and bullet tracer drawing, do not run on this path. Turn **Native Level** off to restore them.

With a shared D3D12 queue, a supported level and one main camera, the native frame also runs during level precache. GRE provides the initial profile before gameplay scripts become available. The loading screen hides the rotating warm-up camera. A game pause can keep the native path if the original menu and post-processing UI are inactive. Use **configure_native_frame** or **Gamma Optics** before loading to choose the path. Settings are transmitted directly through **GammaR4Runtime**. The **horizon_applied** signal confirms a rendered revision. Lua scripts can still use **gre_horizon**.

When **GammaR4World** opens a world, R4 reads the **level.geom** layout and prepares ground cover. A worker uses the same source to unpack vertices and indices in slices of up to 1 MiB. The ready queue holds up to 16 MiB. Each render call submits up to 8 MiB of static geometry to the shared GRE D3D12 queue. The host keeps the last complete frame during loading. Closing the world stops the worker before releasing the source.

This loads the whole level. Resizing the viewport or recreating the renderer can reopen the file. Opening the archive, parsing headers and preparing ground cover still run synchronously.

For static R4 materials, **Native Texture Size** limits the longest DDS edge for images with mip chains. The **Gamma Optics** graph takes **texture_size** indices 0 to 3 for 256, 512, 1024 and 2048 pixels. R4 resolves paths through the X-Ray file system once at level load. A worker reads base images from loose files and archives. Uncompressed entries support range reads. Each request for an LZO entry decompresses the full entry. For frequently used materials, store DXT-compressed DDS files without an additional LZO layer.

For DXT1, DXT3, DXT5 and tightly packed 32-bit color with suitable mip chains, the renderer retains a base image of up to 256 pixels. Level rendering begins once base images have been submitted to the D3D12 queue. Visible surfaces get priority based on their projected size. The worker uses spare capacity to prepare detail beyond the view edges, predicting motion and turns up to 180 ms ahead. Draw boundaries stay unchanged. An abrupt turn can still outrun I/O.

After 90 rendered frames outside the streaming area, detail can be released once the GPU finishes reading it. Memory pressure can evict lower-priority detail earlier. The 512 MiB limit covers the R4 level and model texture table. Frame buffers, ray tracing structures and GRE node image sets use separate allocations. Images without suitable mip chains and the dedicated ground map remain resident for the level.

When loading a single supported level on the shared queue, GRE reads the sector graph immediately. It defers the compatibility vertex and index buffers, static visuals, detail manager and fog volumes. Material names stay available to individual objects. The first switch to compatibility builds the hierarchy synchronously and may cause a hitch. It remains available until level unload. Multi-map atlas mounts, terrain cuts and custom room portals still use the original load order.

For skinned models loaded on this path, GRE retains CPU geometry for hit detection and skeleton animation. The first switch to compatibility restores pending shader bindings with the original skinning mode. Each visible part then creates its legacy vertex and index buffers on first use. Instances of the same registered part can share the buffers. Models already loaded before the level keep their resources.

With a shared D3D12 queue, R4 frame parameters are available at startup. **CRenderTarget** creates its GPU resources on the first request for legacy rendering. This can be a switch to compatibility mode, legacy menus, an item preview, a secondary view or a legacy screenshot buffer in compatibility mode. The resources include the G-buffer, shadow maps, shared frame surfaces, post-processing shaders and textures for SMAA, blur, depth of field, sun shafts, bloom and SSFX. Once allocated, the resources stay available until the owner is recreated or destroyed. Horizon uses its own D3D12 resources. Embedded R4 defers the main and scope color and depth buffers until a compatibility request. With a shared D3D12 queue, device and context creation for D3D11 waits for a compatibility request.

With a shared queue, save thumbnails use the last D3D12 frame. For an HDR display, the renderer converts linear color to SDR for the thumbnail. The BC1 DDS uses **gamesave_screenshot_size** from 1 to 2048 pixels. Readback is synchronous and may stall the game while saving. If no frame is ready, the renderer skips the request and logs the reason. GRE does not create a D3D11 device for capture.

R4 packs thumbnails and 640×480 images into DDS without D3DX11. On the shared queue, an asynchronous capture begins with a GPU copy. Finishing the request waits for that copy and returns tightly packed BGRA pixels. Recreating the device before completion cancels the pending capture. The standalone legacy renderer uses Windows Imaging Component for PNG and JPEG.

On **GammaR4World**, **request_world_frame()** requests a copy of the next world image before GRE canvas composition. Connect **world_frame_captured(image)** to the graph before requesting. In HDR the image retains linear RGBAH values. The method returns false during loading or for a duplicate request on the same frame. Closing the world cancels pending requests.

**request_screenshot()** writes to **user://screenshots**. Choose PNG or JPEG under **Screenshot Format**. The **screenshot_saved(path, error)** signal returns the path and result code. The embedded R4 screenshot command uses this same path. Both requests share a single texture readback. Readback and encoding can stall a frame, so trigger them on demand.

GRE synchronizes native frames on the D3D12 queue. R4 creates legacy event queries on the first compatibility world pass for the main view. With legacy fluid simulation enabled, R4 creates its simulation grid when loading the first volume from a version 3 **level.fog_vol** file. Horizon volumetric lighting operates independently of this grid.

In Native Level mode the engine defers the legacy R4 texture batch alongside geometry. An individual texture can still load on first use. On the first switch to compatibility rendering the remaining batch runs before geometry restoration. This switch can cause a hitch. Unloading the level without switching cancels the pending batch.

GRE draws the project interface in the embedded game. Legacy ImGui calls retain a CPU context and font atlas. Embedded R4 skips the ImGui font upload to the GPU, the D3D11 draw calls for those windows and their device reset handling. The old ImGui debug windows are hidden in GRE. Game menus can still use the compatibility renderer.

GRE checks the shared D3D12 queue type and GPU feature level. R4 registers materials and vertex layouts in CPU memory. It retains skin data for characters loaded before the level opens. A single-camera Native Level session on a supported level can run from startup to shutdown without a D3D11 device or context.

The first compatibility draw creates an offscreen D3D11 device, binds the stream buffers and compiles the remaining live materials. This can cause a hitch. Later switches reuse that device until shutdown. Legacy menus, secondary views and multi-map configurations that edit geometry at load time may need this path. Embedded R4 no longer uses D3D11On12. GRE owns presentation. Standalone X-Ray retains its swap chain.

For offscreen rendering, choose **Render** and leave **Native Level** enabled. When GRE supplies no shared queue, R4 creates its own D3D12 queue on the selected adapter. Each frame copies color and any requested depth to system memory. Call ``request_world_frame()`` from a graph and wait for ``world_frame_captured``. The image and scene revision belong to the same completed frame. Delivery can lag by several frames. This mode requires a D3D12 GPU. Select **Simulation Only** to run without rendering.

Incremental Windows builds
--------------------------

After a full Release build, use ``./tools/build.ps1 -GreModule xrRender_R4`` for a change confined to existing sources in R4. The same command accepts ``xrEngine`` and ``xrGame``. It compiles the selected project and links its GRE DLL using the last full object list. Run a full build after changing the shared ABI, source list or dependencies across projects.

Run ``./tools/build-gre-core.ps1`` for GammaCore. It checks the source and transitive headers reported by MSVC. Use ``-Rebuild`` after changing Windows SDK or include search paths. Relink the editor or player to pick up a changed static library. Verify both targets before accepting a milestone.

The standalone startup check ``./tools/probe.ps1`` verifies D3D12 texture readback and buffer replacement under memory pressure. GRE separately checks the import tables of GammaXR, xrRender_R4 and xrGame at link time. Runtime loading by the R4 compatibility path and Horizon preview remains possible.
