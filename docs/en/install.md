# Installation

## What to download

Download one small file, **ClairObscure-Setup.exe**, from the [releases page](https://github.com/abyssmemes/clairobscure-engine/releases/latest). It fetches the rest itself. A broken download goes on where it stopped.

Without internet: put all the parts `ClairObscure-Setup-*.bin` beside it. The asset library (parts 1–14) lies in [release 0.1.0](https://github.com/abyssmemes/clairobscure-engine/releases/tag/v0.1.0), the rest in the [latest one](https://github.com/abyssmemes/clairobscure-engine/releases/latest).

| You want | You need |
| --- | --- |
| to play | the installer. A separate Anomaly or GAMMA is not needed |
| to change our world, make mods and games | the same installer with "The editor" ticked. Nothing has to be built |
| to change the engine or the editor | the sources, see [Building](build.md) |

The game and the editor are installed apart or together. They share the asset library and the world, which are fetched once.

## Requirements

- Windows x64 and a graphics card with DirectX 11.
- Rays are optional and need a card with DirectX 12 ray tracing tier 1.1. They are off by default.
- Free disk space: the installer shows how much it needs and checks it before copying.

## Installing

1. Download `ClairObscure-Setup.exe`.
2. Start it. The window speaks the language of Windows, the keys `/RU` and `/EN` change it. The project has no code signing certificate, so Windows may show a SmartScreen warning. Download only from the links above.
3. Choose a folder whose path has only Latin letters, for example `D:\Games\Clair`. It must be empty or hold an earlier installation. Administrator rights are not needed, so avoid `Program Files`.
4. Tick what to install:

| Tick | What it is |
| --- | --- |
| The game | the game itself with the seamless world |
| The editor | Clair Obscure Editor with the engine and all its tools |
| Data for making the ground of the world anew | needed by the windows Land and Places when the ground, the roads and the navigation change. Other changes do without it |

5. Press Install. The game and the editor appear in the Start menu.

You have only the game and now want the editor, or the other way round? Run the installer again, choose the same folder and tick what is missing. Only that is fetched.

The first start is longer: shaders and small textures are prepared.

Installation without a window:

| Command | What it installs |
| --- | --- |
| `ClairObscure-Setup.exe /S /D=D:\Games\Clair` | the game |
| `ClairObscure-Setup.exe /S /EDITOR /D=D:\Games\Clair` | the editor |
| `ClairObscure-Setup.exe /S /GAME /EDITOR /LAND /D=D:\Games\Clair` | everything |
| `ClairObscure-Setup.exe /S /L /D=D:\Games\Clair` | only the asset library |

`/D=` must come last.

There is no map for deathmatch in the package. One can be [imported in the editor](modding.md) from a Counter-Strike 1.6 map.

## The editor

Start "Clair Obscure Editor" from the Start menu. The first time it prepares a project of the big world in `projects/Zone` and opens it. Later the last project is opened.

- New projects are made in File → Projects...
- Projects lie in the folder `projects` beside the game. Removing the program does not touch them.
- Changes of the world lie in the project, not in the game. To bring them into the game, [make a mod](modding.md#5-give-it-away). Ground that was calculated anew in the window Land changes the world itself and is seen in the installed game at once.

An editor built from source takes the folder `assets` as its library, see [building](build.md#first-project). It has the shape of GAMMA but keeps only the files that are really used. The mods whose work is in it are named in `assets/CREDITS.txt`.

## Update and removal

To update, run the new installer on the same folder. Settings and saves in `appdata` stay.

To remove, run `uninstall.exe` in the game folder. It removes both the game and the editor and asks what to do with your saves. The folder `projects` stays.

## DLSS

`nvngx_dlss.dll` is not included. If you have an NVIDIA card with DLSS, get the file from NVIDIA and put it beside the exe of the game. For the game started from the editor: into `editor/monolith/_build/_game/bin_dbg`. Without it the engine's own upscaling is available.

## Playing with friends

Co-op, voice and network matches exist but have not been tested with live people. Both sides need the same build and the same mods. See [troubleshooting](troubleshooting.md#playing-with-friends).

## Next

[First steps in the editor](editor.md) · [Making a mod](modding.md) · [Troubleshooting](troubleshooting.md)
