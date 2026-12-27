# Engine

The engine is a fork of xray-monolith, revision `4770d97207b576c0614969947143df8e5ad42f0e`. The sources are edited in place in `monolith/src`. New files start with `Gamma`; their headers explain how each part works. The complete table of changes, in Russian, is in [`monolith/GAMMA-RAY.md`](../../monolith/GAMMA-RAY.md).

Paths below are relative to `monolith/src`. `R4` stands for `Layers/xrRenderPC_R4`.

## Seamless world

The world is one level made of ordinary locations. `levels\<level>\world.ltx` lists the locations with their offsets. Each location keeps its own files; `<location>.cut` marks geometry that is hidden because it overlaps neighbours. A level without `world.ltx` loads as before.

| Task | Source |
| --- | --- |
| List of locations, numbering, coordinates | `xrCore/GammaWorld.*` |
| Geometry in 128 m chunks, read from disk around the player | `R4/GammaGeometry.*` |
| Textures: a small version is always present, the full one is loaded near the player | `R4/GammaTextures.*`, `GammaSmall.*`, `GammaMemory.*` |
| Collision: loaded from 300 m to a location, released after 550 m | `xrCDB/GammaCollision.*` |
| Navigation map without the size limits of version 10 (`world.ai`, version 11) | `xrGame/level_graph.cpp` |
| Hills behind the edge of the map | `R4/GammaEdge.*` |
| Background sounds that blend between locations | `xrGame/GammaAmbience.*` |

[How the world is built](world.md).

## Renderer

The picture is drawn with DirectX 11. Effects of GAMMA stay, ours are added beside them.

| Task | Source |
| --- | --- |
| Batches of trees, walls and other still geometry | `R4/GammaTrees.*`, `GammaBatches.*` |
| Culling on several cores, culling by depth of past frames | `R4/GammaCull.*`, `GammaOcclusion.*` |
| Cached shadows of still lamps | `R4/GammaLamps.*` |
| Mist, clouds, water, bounced light, glowing days, haze | `R4/GammaMist.*`, `GammaClouds.*`, `GammaWater.*`, `GammaBounce.*`, `GammaGlow.*`, `GammaHaze.*` |
| Particles in the air, smoke in rooms, cold weather | `R4/GammaAir.*`, `GammaSmoke.*`, `GammaCold.*` |
| Simple grass in the distance, near focus | `R4/GammaMeadow.*`, `GammaFocus.*` |
| Upscaling: our own or DLSS | `R4/GammaScale.*` |
| Post-processing, off by default, does not work with MSAA | `R4/GammaPost*` |
| Video recording to mp4 | `R4/GammaFilm.*` |

DLSS is compiled in only when the NVIDIA SDK is present at build time. `nvngx_dlss.dll` is not included; see [Building](build.md#dlss).

### Rays

`R4/GammaRays.*` creates a DirectX 12 device on the same graphics card. It keeps the surroundings in a form suitable for ray tracing and returns sun shadows, scattered light and reflections to the DirectX 11 picture. The main frame is not moved to DirectX 12.

- `gre_rays 1`: rays for shadows, scattered light and reflections. `gre_rays 2`: all scattered light is path traced.
- The card must support ray tracing tier 1.1 and resource binding tier 3. Otherwise the mode is unavailable and the log says so.
- Off by default. A project can force or forbid it in `gamma_ray\rays.ltx`.

## A-Life and AI

| Task | Source |
| --- | --- |
| Squads: front line, confidence, flanking | `xrGame/GammaSquad.*` |
| Experience of fighters by rank | `xrGame/GammaRanks.*` |
| Which beast gives way to which | `xrGame/GammaBeasts.*`, `sdk/world/scripts/gre_beasts.script` |
| Short memory of repeated script answers in large fights | `xrGame/GammaMemo.h` |
| Time budget for thoughts of creatures | `xrEngine/xrSheduler.cpp` |
| Life far from the player in small portions | `xrGame/alife_update_manager.cpp` |
| Swarms drawn with one call per kind | `xrGame/GammaSwarm.*`, `R4/GammaSwarm.*` |
| Severed limbs, deep water, visible breath | `xrGame/GammaGore.*`, `GammaDive.*`, `GammaBreath.*` |

Goals of squads, ownership of camps, rumours and memory of the player are decided by scripts: [`clair_life.script`](../../sdk/world/scripts/clair_life.script) with the table `life.ltx`.

## Sound buses

`xrSound/GammaMixer.*` sends every sound through a bus and then through its parent buses. A bus is chosen by the folder of the sound. A bus has volume, low and high tones, reverb, echo and ducking; moods change several buses at once. The layout is `configs\gamma_ray\mixer.ltx` of the project and is edited in the Mixer window. Without that file sound works as in GAMMA.

`xrSound/GammaVoice.*` plays voices of other players from their place in the world.

## Playing with others

> Co-op, voice chat and the match over a network have not been tested with live people. Expect faults.

| Task | Source |
| --- | --- |
| Shared world | `xrGame/GammaCoop.*`, `sdk/play/gamedata/scripts/gre_coop.script` |
| Encrypted UDP connection and invitations | `xrGame/GammaLink.*` |
| Opening a port on a home router (UPnP) | `xrGame/GammaRouter.*` |
| Voice of nearby players | `xrGame/GammaTalk.*` |
| Things on the ground and in boxes | `xrGame/GammaThings.*` |
| Windows, chat, shared tasks | `sdk/world/scripts/clair_friends.script`, `clair_tasks.script` |

The host owns the world: A-Life, time, weather and tasks. A guest runs a full game whose creatures repeat those of the host. The host opens the world in the Friends window and sends the invitation text. No socket exists until a world is opened or joined. There is no relay server, so a connection from outside needs a reachable address: UPnP or a manually forwarded UDP port.

## Match

A match of two sides with bots, a shop and rounds is a script feature: [`gre_match.script`](../../sdk/play/gamedata/scripts/gre_match.script) holds the rules, `gamma_ray\match.ltx` the numbers, [`clair_match.script`](../../sdk/world/scripts/clair_match.script) the interface. Start places are put on the map in the editor.

## Console commands

The console opens in the game as in Anomaly. Values are saved in `user.ltx`. This is a selection; all registrations are in `Layers/xrRender/xrRender_console.cpp` and `xrGame/console_commands.cpp`.

| Command | Values | Meaning |
| --- | --- | --- |
| `gre_rays` | 0–2 | off, rays, path tracing |
| `gre_rays_bounces` | 1–6 | bounces of a path |
| `gre_rays_sun`, `gre_rays_light`, `gre_rays_mirrors` | 0–1, 0–3, 0–3 | strength of shadows, light, reflections |
| `gre_rays_reach` | 40–400 | distance, m |
| `gre_upscale` | 0–2 | off, our own, DLSS |
| `gre_upscale_quality` | 0–3 | full size, two thirds, 58 %, half |
| `gre_video_memory` | 0–65536 | MB for the whole game, 0 means automatic |
| `gre_texture_budget` | 256–16384 | MB for full textures |
| `gre_mist`, `gre_clouds`, `gre_water`, `gre_wet` | from 0 | strength, 0 is off |
| `gre_air`, `gre_smoke`, `gre_bounce`, `gre_glow`, `gre_snow`, `gre_frost` | from 0 | strength, 0 is off |
| `gre_far_grass` | 0–500 | simple grass up to this distance, m |
| `gre_horizon`, `gre_far_view` | 1–8, 1–10 | view distance in clear weather; in any weather, for filming |
| `gre_ai_budget` | 0–66 | ms per frame for creatures |
| `gre_ai_rest` | 0–1000 | how long script answers are remembered, ms |
| `gre_squads`, `gre_ranks`, `gre_gore` | 0–2 | off, on, on with log records |
| `gre_beasts` | 0–1 | relations between beasts |
| `gre_sound_speed` | 0–1000 | m/s, 0 removes the delay |
| `gre_frame_log` | 0–60 | period of frame cost reports in the log, s |
| `gre_film` | file, fps, Mbit/s, or `stop` | record video |
| `r4_gamma_post` | four numbers | effects, quality, focus, radius |
| `coop_name`, `coop_most`, `coop_port` | text, 2–30, 1024–65535 | name, number of players with the host, port |
| `coop_friendly_fire`, `coop_router`, `coop_map_show` | 0–1 | friendly fire, UPnP, show me on the map |
| `coop_voice`, `coop_voice_open`, `coop_voice_reach` | 0–1, 0–1, 5–150 | voice, open microphone, range in m |

For comparison of performance: `gre_tree_batches`, `gre_batches`, `gre_occlusion`, `gre_cull`, `gre_lamps_keep`, `gre_shadow_keep`, `gre_texture_stream`, `gre_geometry_stream` switch single optimizations off with 0. The last two apply when textures or a level are loaded.

## Start keys and environment

| Key | Meaning |
| --- | --- |
| `-nosplash`, `-nointro` | no splash screen, no intro videos |
| `-start server(all/single/alife/new) client(localhost)` | begin a new game at once |
| `-gre_live` | live link for the editor |
| `-gre_host <window>`, `-gre_place <x>,<y>,<w>,<h>` | put the window over a page of the editor |
| `--gre-clean-frame` | pictures without the interface |

| Variable | Meaning |
| --- | --- |
| `GRE_SAMPLER=10` | every 10 seconds write where threads spend time |
| `GRE_HEAP=<seconds>` | report who holds memory |
| `GRE_PACK=<folder>` | gather a finished game; the editor sets it ([`GammaPack.h`](../../monolith/src/xrEngine/GammaPack.h)) |

## Where settings live

| Place | Contents |
| --- | --- |
| `appdata/user.ltx` in the working folder of the game | settings of the player, console values |
| [`sdk/world/configs/gamma_ray`](../../sdk/world/configs/gamma_ray) | tables of the engine and mod: `air`, `mist`, `clouds`, `glow`, `smoke`, `cold`, `rays`, `gore`, `people`, `beasts`, `life`, `coop`, `match`, `maps`. Each line is commented |
| `configs\clair\places.ltx` | camps, lairs and anomaly fields of the world |

In the game the values are on the pages "Clair Obscure" and "Online play" of the settings. In the editor the tables are in the Tuning window, and changes to our own tables reach a running game at once.
