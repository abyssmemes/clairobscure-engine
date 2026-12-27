# The seamless world

The world joins 24 surface locations of GAMMA into one level with new land between them. Nine laboratories and undergrounds stand in the same level as separate rooms; their doors move the player without a loading screen. Names and distances of the joints, in Russian: [`design/world-map.md`](../../design/world-map.md).

The level is called `l01_escape`. Files of the locations are not merged: the engine reads each from its own folder and shifts it by the offset in `world.ltx` ([`GammaWorld.h`](../../monolith/src/xrCore/GammaWorld.h)).

> There is no single script that builds the world from nothing. The steps below are separate programs, and some inputs have to be prepared by hand, see [Known gaps](#known-gaps). To change the finished world you do not need this chain, use the [editor](#changing-a-finished-world).

## Folders

| Folder | Contents |
| --- | --- |
| `.build/world/src` | unpacked locations, `<name>/gamedata/levels/<name>/…` (`SRC`) |
| `.build/world/world.json` | places of the locations (`WORLD`) |
| `.build/world/land` | working data of the land: heights, roads, water (`LAND`) |
| `.build/world/map` | global map, `links.json`, unpacked spawn |
| `.build/world/cells` | new numbers of navigation cells (`CELLS`) |
| `.build/world/spawn-original`, `.build/world/spawn` | unpacked spawn of GAMMA and of the world |
| `.build/gre-one/gamedata` | the result (`GAME`) |
| `.build/gre-one/gamedata/levels/l01_escape` | the world level: `world.ltx`, `*.cut`, `world.ai`, `world.edge`, `vertices.bin` (`LEVEL`) |
| `.build/gre-one/play` | folder the game is started from |

Nothing of this is in Git. The scripts expect these paths where they do not take a parameter.

## Order

Run from the root of the repository. Parameters are described in the first lines of each script. Large steps need more memory: `node --max-old-space-size=8000 …`.

**Preparation.** Unpack the levels and `all.spawn` with `xrf-cli.exe` (`archive unpack`, `spawn unpack`).

| Step | Script | Result |
| --- | --- | --- |
| 1 | `world-links.mjs <map folder> <GAMMA>` | `links.json`: map rectangles and passages |
| 2 | `world-overlay.mjs <fsgame.ltx> SRC` | level files of enabled mods over the unpacked ones |
| 3 | `world-layout.mjs SRC <links.json> WORLD` | `world.json`, `world.ground.json` |
| 4 | `world-list.mjs SRC WORLD <links.json> LEVEL` | `world.ltx` for the engine |
| 5 | `world-cut.mjs SRC WORLD LEVEL LAND` | `.cut` lists of hidden geometry, ground of each location |
| 6 | `world-ground.mjs WORLD LAND <map.dds> <links.json>` | heights, roads, water |
| 7 | `world-fences.mjs SRC WORLD LEVEL LAND`, `world-hide.mjs SRC LEVEL` | old border fences and helper shields are hidden |
| 8 | `world-cover.mjs SRC WORLD LEVEL LAND`, run twice | where locations have ground of their own |
| 9 | `world-rims.mjs`, `world-trees.mjs` | slopes to open edges, hanging trees are hidden |
| 10 | `world-tiles.mjs SRC WORLD LAND <map.dds> GAME <sample .thm>` | land in pieces of 896 m. Plants come from `world-biome.mjs` |
| 11 | `world-check-picture.mjs`, then `world-tiles.mjs` again | ground without a picture is patched |
| 12 | `world-hom.mjs SRC WORLD LEVEL <levels> LAND` | occluders of removed houses go away |
| 13 | `world-grass-all.mjs SRC WORLD LAND GAME` | grass across borders |
| 14 | `world-lods.mjs SRC GAME`, `world-edge.mjs SRC LAND GAME` | distant trees, hills behind the edge |
| 15 | `world-ai.mjs SRC WORLD <world.ai> CELLS LAND` | joined navigation |
| 16 | `world-below.mjs SRC WORLD LEVEL CELLS <unpacked spawn>` | laboratories and undergrounds |
| 17 | `world-check-nav.mjs <world.ai> CELLS LAND fix` | paths follow the ground |
| 18 | `world-spawn-all.mjs <unpacked spawn> WORLD <world.ai> CELLS <output>` | people, things and paths in one spawn |
| 19 | `world-place-graph.mjs <places.ltx> WORLD <world.ai> <output>` | graph vertices for places between locations |
| 20 | `xrf-cli.exe spawn pack <output> --dest GAME/spawns/all.spawn -f` | packed spawn. Copy `vertices.bin` from the output folder to `LEVEL` |

After step 4 has been repeated, run steps 15 and 16 again: `world-list.mjs` writes the list anew and the rooms have to be added to it.

### Checks

| Script | Looks for |
| --- | --- |
| `world-check-seams.mjs` | holes and steps in the ground |
| `world-check-ground.mjs` | crossroads without ground below |
| `world-check-ai.mjs` | locations that cannot be reached on foot |
| `world-check-objects.mjs` | objects above or below the ground. Its report is the last parameter of `world-spawn-all.mjs` |

`world-map-picture.mjs` makes the map for the Places window. `world-places.mjs` turns clearings found by `world-wild.mjs` into `places.ltx`.

`world-join.mjs`, `world-nav.mjs`, `world-grass.mjs` and `world-spawn.mjs` are the earlier experiment with two locations and are not part of the chain. `world-lib.mjs` is a shared library.

## Changing a finished world

Open a project made from the template "The whole world".

| Window | What it does | Script it runs |
| --- | --- | --- |
| Land | slopes at edges, brushes that raise, lower, level and smooth. Strokes are kept in `rawdata/land.json` | `world-land.mjs` with `join`, `strokes` or `check` |
| Places | camps, lairs, anomalies, routes, events | `world-life.mjs` with `ground` or `find` |
| Regions | loads several regions into the scene | none |
| Nature | brush for trees, bushes and reeds | none |

Places are read by the game itself ([`clair_places.script`](../../sdk/world/scripts/clair_places.script)), so most changes need no calculation. Only places away from the roads need `ground`. The game must be stopped while land or ground is calculated; after `ground` start a new game.

## Starting

```powershell
./tools/world-tour/run.ps1 -GammaRoot '<GAMMA>'
./tools/world-tour/run.ps1 -GammaRoot '<GAMMA>' -Tour -Spawn .build/world/map/spawn
```

The first command copies `sdk/world` into the built world and starts it. The second visits the locations by itself, saves pictures to `.build/world-shots` and prints measurements.

## Known gaps

- `.build/gre-one/play` (`fsgame.ltx`, `axr_options.ltx`, `user.ltx`) has no script that creates it. `fsgame.ltx` has the form that `Get-GreMonolithFileSystem` in `tools/gre-gamma-profile.ps1` produces.
- `materials.json` in the land folder, read by `world-cut.mjs`, `world-fences.mjs`, `world-tiles.mjs` and `world-trees.mjs`, is a table "number of a game material: its name". No script writes it.
- `world-land.mjs` takes its sample `.thm` from `.build/gre-world`, a result of the earlier two-location experiment.
- `world-links.mjs` expects `game_maps_single.ltx` and the unpacked spawn in the map folder, `world-ground.mjs` needs the global map as an uncompressed RGBA `.dds`.
