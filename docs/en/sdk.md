# Editor internals

This page is for people who change the editor. To use it, read [first steps](editor.md).

## How it is built from IX-Ray

IX-Ray is not stored in this repository. `tools/editor.ps1`:

1. fetches IX-Ray at revision `70897f6a88a0ae4a399f030aa0018f6b99bd3145` into `.build/ix`;
2. runs [`tools/ix-editor.mjs`](../../tools/ix-editor.mjs), which patches its sources;
3. configures CMake into `.build/ix-out` and builds `LevelEditor`, which becomes `GammaRayEditor.exe`;
4. runs `tools/build-editor-host.ps1`, which builds `GammaCook.exe` and `ClairSetup.exe`.

`ix-editor.mjs` is a list of replacements per file. Every replacement must match, otherwise the script stops. It compares the working copy with the original and with known earlier states; any other local change in `.build/ix` is an error. A `null` in a list marks an earlier state, so that a copy patched by a previous version can be updated. Therefore do not edit `.build/ix` by hand: add a replacement, or better, put the code in `sdk/ix`.

## Structure of `sdk/ix`

The patches only insert `#include` lines and calls. The code itself is in headers, namespace `GammaSDK`, compiled into the editor. The first lines of most files say what they do.

| Group | Files |
| --- | --- |
| Frame of the program | `GammaWorkspace.h` (tabs, menus, inspector), `GammaDock.h`, `GammaTheme.h`, `GammaCommands.h`, `GammaHierarchy.h`, `GammaHistory.h` |
| Projects and results | `GammaProject.h`, `GammaProjects.h`, `GammaSetup.h`, `GammaCompile.h` |
| Game beside the editor | `GammaPlayView.h` (start), `GammaGame.h` (page), `GammaLink.h` (live link), `GammaSceneSync.h` (difference between the scene and the build) |
| Library and import | `GammaCatalog.h`, `GammaThings.h`, `GammaPlace.h`, `GammaImport.h`, `GammaGltf.h`, `GammaBsp.h`, `GammaMods.h` |
| Properties of things | `GammaProperties.h`, `GammaMaterial.h`, `GammaTuning.h`, `GammaFactions.h` |
| Logic and scenes | `GammaGraph.h`, `GammaGraphCompiler.h`, `GammaBlueprint.h`, `GammaTimeline.h`, `GammaInterface.h`, `GammaMixer.h` |
| Big world | `GammaWorld.h`, `GammaLand.h`, `GammaNature.h`, `GammaPlaces.h`, `GammaWays.h` |
| Outside control | `GammaBridge.h` (MCP), `GammaExtensions.h` (Lua), `GammaHand.h` (second pointer) |

## Adding a tool with an MCP command

Take [`GammaLand.h`](../../sdk/ix/GammaLand.h) as an example.

1. Create `sdk/ix/GammaName.h` with a class that has `draw()` for the window and `serve(args)` for requests. Keep one place that does the work, so that the button and the command behave alike.
2. Register the window at the end of the file:

   ```cpp
   inline const bool namePanel=[] { drawPanels.push_back([] { Name::get().draw(); }); return true; }();
   ```

3. Include the header from the chain. `GammaLand.h`, for example, is included by `GammaExtensions.h`.
4. Add the operation: declare a task in `GammaBridge.h`, add `if (op=="name") return nameTask(args);`, and define `Bridge::nameTask` in your header. A header that is included after the bridge may instead fill `Bridge::more["name"]`, as `GammaProjects.h` does.
5. A `Bridge::Task` is called between frames until it returns `true`. Write the result into `reply` or the reason into `error`. Do not block the thread.
6. Add `editor_name` to [`tools/sdk-mcp/editor.mjs`](../../tools/sdk-mcp/editor.mjs) with a `zod` schema and a description, a row to its [README](../../tools/sdk-mcp/README.md), and raise the expected number of tools in `check.mjs`.
7. Rebuild with `./tools/editor.ps1`, then run `node tools/sdk-mcp/check.mjs`. `check-editor.mjs` drives a real editor on a private copy of the default project `.build/gre-gamma`.

An edit of the scene must be one step of undo. If the change should be seen in a running game, send it through the live link.

## Extensions

A tool that does not need C++ can be an extension: a folder with `addon.json` and optionally `main.lua`, `nodes/*.txt` and `gamedata/`. Extensions of a project lie in its `addons` folder, ready ones in `sdk/extensions`. Full description, in Russian: [`sdk/extensions/README.md`](../../sdk/extensions/README.md). Example: [`scatter`](../../sdk/extensions/scatter/main.lua).

In short: `coe.menu`, `coe.panel` and `coe.tool` add a menu item, a window and a tool for AI clients; `coe.<operation>{…}` calls any operation of the bridge; `ui.*` draws controls. Extension scripts have no access to files or programs of Windows, except project files through `coe.read` and `coe.write`. The operation `live` runs code in the game without these limits, so trust an extension as you would trust a mod.

## Blueprint nodes

Nodes are text, not C++. The base set is [`sdk/nodes/base.txt`](../../sdk/nodes/base.txt), whose first lines describe the format. A project adds its own in `rawdata/blueprints/nodes/*.txt`, an extension in `nodes/*.txt`.

```
[money] World / Give money | reward roubles
in: >, amount:number=1000
out: >
run: db.actor:give_money($amount)
```

| Line | Meaning |
| --- | --- |
| `[id] Group / Name \| words` | identifier, place in the menu, words for search |
| `in`, `out` | pins with types `number`, `flag`, `text`, `place`, `object`, `any`. `>` is the way of the run. `!name` is a value without a pin |
| `run` | Lua of an action |
| `is` | Lua expression of a value |
| `on`, `of`, `take` | script callback an event comes from |
| `when` | condition an event waits for |

A graph is compiled to `gamedata/scripts/bp_<name>.script` and is run by [`gre_bp.script`](../../sdk/play/gamedata/scripts/gre_bp.script). Example graphs are in [`sdk/nodes/examples`](../../sdk/nodes/examples).
