# Clair Obscure Editor: first steps

## Project

A project is a folder with levels, models, scripts and settings. The Projects window lists them and makes new ones.

| Template | What you get |
| --- | --- |
| An empty game | A game of your own: ground, sky, a player, a menu and saves. GAMMA stays a library of assets |
| A small game | An example: find all the boxes. Two blueprints do everything |
| The whole world | Changes of the big seamless world |
| A location | One location of GAMMA, taken apart for editing |
| Copy of this project | A copy of the open project |

Names of things and levels are small Latin letters; folders of projects may have any letters and spaces.

## Scene

The hierarchy is on the left, properties of the chosen object are on the right, the library is below. Drag a model or a thing from the library into the scene. `.blend` and `.glb` files are imported with their textures, skeleton and animations.

Play starts the game from the scene, nothing has to be built first. Shift+F1 gives the mouse back to the editor, a click on the game returns it. Changes of the scene show up in the running game.

Ctrl+Shift+P finds commands, Ctrl+Shift+O finds objects, Ctrl+S saves.

## Logic

File → New Blueprint... makes a graph, empty or from an example:

| Example | What it does |
| --- | --- |
| `key_makes_a_box` | The K key puts a box where the player looks |
| `ambush` | The player comes to a place, and people appear around it |
| `reward_for_a_beast` | Money for every beast that the player kills |
| `evening` | The weather changes in the evening |
| `healing_thing` | A thing heals whoever stands near it |
| `thing_to_take` | A thing that gives something when used and disappears |
| `count_and_win` | A counter of points and a victory |

A graph belongs to the world, to one thing or to all things of a kind. Nodes come in groups: events, flow, objects, world, sound, weather, values, variables. The node Call a function runs an existing script.

While the game runs you see which node has worked and its values. F9 sets a stop, F10 makes one step, F5 goes on.

Your own nodes go to `rawdata/blueprints/nodes/*.txt`, written as in [base.txt](../../sdk/nodes/base.txt).

## Finished game and mod

| Button | Result |
| --- | --- |
| Make the game | A folder with its own exe and archives that hold only the files the game needs |
| Make the mod | A zip for Mod Organizer |
| Check references | A list of names that lead nowhere |

The Projects window has the folder for finished games. In a game of your own the name and texts are in `gamedata/configs/text`, the menu is in `gamedata/configs/ui/menu.xml` and `gamedata/scripts/menu.script`.

More, in Russian: [extensions](../../sdk/extensions/README.md), [control of the editor by AI](../../tools/sdk-mcp/README.md).
