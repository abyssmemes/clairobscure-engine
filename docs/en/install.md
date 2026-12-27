# Installation

## What to download

Download one small file, **ClairObscure-Setup.exe**, from the [releases page](https://github.com/abyssmemes/clairobscure-engine/releases/latest). It fetches the rest itself. A broken download goes on where it stopped.

Without internet: put all the parts `ClairObscure-Setup-*.bin` from the same page beside it.

| You want | You need |
| --- | --- |
| to play | the installer. A separate Anomaly or GAMMA is not needed |
| to make mods and games | the installer with "Only the asset library" ticked, and the editor [built from source](build.md) |
| to change the engine or the editor | the sources, see [Building](build.md) |

The asset library is shared: the game and the editor use the same one. In an installed game it lies in the folder `assets`, there is no need to fetch it again.

## Requirements

- Windows x64 and a graphics card with DirectX 11.
- Rays are optional and need a card with DirectX 12 ray tracing tier 1.1. They are off by default.
- Free disk space: the installer shows how much it needs and checks it before copying.

## Installing the game

1. Download `ClairObscure-Setup.exe`.
2. Start it. The window speaks the language of Windows, the keys `/RU` and `/EN` change it. The project has no code signing certificate, so Windows may show a SmartScreen warning. Download only from the links above.
3. Choose a folder whose path has only Latin letters, for example `D:\Games\Clair`. It must be empty or hold an earlier installation. Administrator rights are not needed, so avoid `Program Files`.
4. Press Install. When it ends, start the game from the Start menu.

The first start is longer: shaders and small textures are prepared.

Installation without a window: `ClairObscure-Setup.exe /S /D=D:\Games\Clair`. `/D=` must come last.

There is no map for deathmatch in the package. One can be [imported in the editor](modding.md) from a Counter-Strike 1.6 map.

## The asset library for the editor

1. Start the installer, tick "Only the asset library" and choose a folder. Without a window: `ClairObscure-Setup.exe /S /L /D=D:\ClairLibrary`.
2. [Build the editor](build.md).
3. Name the folder `assets` once, the editor remembers it:

```powershell
./tools/editor-project.ps1 -GammaProfile 'D:/ClairLibrary/assets' -Open
```

The folder of an installed GAMMA works too. The library has the same shape but keeps only the files that are really used. The mods whose work is in it are named in `assets/CREDITS.txt`.

## Update and removal

To update, run the new installer on the same folder. Settings and saves in `appdata` stay.

To remove, run `uninstall.exe` in the game folder. It asks what to do with your saves.

## DLSS

`nvngx_dlss.dll` is not included. If you have an NVIDIA card with DLSS, get the file from NVIDIA and put it beside the exe of the game. Without it the engine's own upscaling is available.

## Playing with friends

Co-op, voice and network matches exist but have not been tested with live people. Both sides need the same build and the same mods. See [troubleshooting](troubleshooting.md#playing-with-friends).

## Next

[First steps in the editor](editor.md) · [Making a mod](modding.md) · [Troubleshooting](troubleshooting.md)
