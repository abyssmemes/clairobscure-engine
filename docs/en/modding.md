# Making a mod or a game

This guide goes from an empty project to a file you can give away. The first launch and the windows are described in [first steps](editor.md).

## 1. Make a project

Open **File → Projects...**, choose a template, a name and a folder, press **Create**.

| You want | Template |
| --- | --- |
| a game of your own | An empty game |
| to look at a small finished example | A small game |
| to change one GAMMA location | A location |
| to change the seamless world | The whole world |

Working from source with GAMMA in another folder? See [the note about projects](build.md#first-project).

| Folder of the project | Contents |
| --- | --- |
| `rawdata` | sources: scenes, models, blueprints, timelines |
| `gamedata` | files of the game that lie over GAMMA |
| `rawdata/import` | models and maps to import |
| `addons` | extensions of the project |
| `play` | working folder of the started game: settings, saves, logs |
| `build` | finished results |

`project.gamma.json` marks the folder as a project. For version control keep `project.gamma.json`, `rawdata`, `gamedata` and `addons`; the rest is made again.

## 2. Build the scene

Drag models, people and things from the library into the scene and set their properties in the inspector. Ctrl+Z undoes, Ctrl+S saves.

Your own models: put `.glb` or `.blend` into `rawdata/import` or drop the file on the window. `.blend` needs Blender installed. A model is imported again whenever its file is saved. `.bsp` maps of Counter-Strike 1.6 can be imported too.

Use only assets you have the right to give away. Assets of GAMMA belong to their authors.

## 3. Play

**Play** starts the scene in the Game page. Changes of the scene, properties and blueprints reach the running game. Shift+F1 gives the mouse back to the editor.

A location also needs a build for its geometry and lighting. The **Compile** menu:

| Item | When |
| --- | --- |
| Build level | geometry was changed |
| Build with lighting | the final result |
| Build with new paths | ground where people walk has changed |
| Verify level | to check a finished build |

## 4. Add logic

1. **File → New Blueprint...**, take the example `key_makes_a_box`.
2. Press Play and then the K key in the game: a box appears where you look.
3. Look at the graph: nodes that worked are highlighted and show their values. F9 puts a stop on a node.
4. Change the thing in the node and save. The graph is compiled to `gamedata/scripts/bp_<name>.script`.

For cutscenes there is Timeline, for windows and HUD Interface, for sound Mixer. Ordinary Lua scripts and `.ltx` files in `gamedata` work as in Anomaly.

## 5. Give it away

Save the scene and stop the game first. All items are in the **File** menu.

| Item | Result | Who can use it |
| --- | --- | --- |
| Check references | list of names that lead nowhere | you, before publishing |
| Make the mod | `build/<name>.zip` with `gamedata` of the project | players of Clair Obscure: unpack the folder `gamedata` of the archive beside `ClairObscure.exe`. With GAMMA, through Mod Organizer 2 |
| Make the game | folder `build/game` with its own exe and archives | anyone, GAMMA is not needed |
| Make the installer | an installer of the finished game | anyone |
| Give the map to the world | the location becomes a map for new worlds | your own built world |

The folder for finished games is set in the Projects window. "Make the game" does not write into a folder with other files. "Give the map to the world" needs a built game of your own with one location.

A mod zip does not contain our engine. What depends on it — our effects, buses, blueprints with engine functions — may not work in a usual GAMMA; test the zip in the setup you publish it for.

The installer needs no administrator rights. If there are parts beside its exe, all of them must be published and kept together. Install into a path of Latin letters.

The [engine licence](../../monolith/License.txt) forbids commercial use.

## Texts, menu and name of your own game

| What | Where in the project |
| --- | --- |
| name and texts | `gamedata/configs/text` |
| menu | `gamedata/configs/ui/menu.xml`, `gamedata/scripts/menu.script` |
| sound buses | `gamedata/configs/gamma_ray/mixer.ltx`, Mixer window |

If something fails: [troubleshooting](troubleshooting.md).
