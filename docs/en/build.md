# Building from source

You need this to change the engine or the editor. To play, read [installation](install.md).

`<GAMMA>` below is the folder of an installed S.T.A.L.K.E.R. Anomaly GAMMA, the one that contains `Anomaly` and `Gamma`. The scripts only read it.

## Requirements

| What | For |
| --- | --- |
| Windows x64 | everything |
| Visual Studio 2022 Build Tools: C++ x64, toolset v143, Windows SDK, CMake | engine and editor |
| PowerShell 7 (`pwsh`) | build scripts. The editor itself needs only the PowerShell of Windows |
| Git | fetching IX-Ray and X-Ray Forge |
| Node.js 22.15 or newer | patches of the editor, world tools, MCP server |
| [rustup](https://rustup.rs) | X-Ray Forge; the script fetches the pinned Rust itself |
| GAMMA with the Mod Organizer 2 profile `G.A.M.M.A` | running a project from source |

The repository holds no assets of the games. Everything downloaded and built goes to `.build`, apart from the engine, whose output is in `monolith/_build`.

## Engine

```powershell
./tools/build-monolith.ps1         # full optimization
./tools/build-monolith.ps1 -Fast   # faster build for development
```

Result: `monolith/_build/_game/bin_dbg/AnomalyDX11.exe`. Log: `.build/monolith-DX11.log`. The first build downloads ATL packages from Microsoft.

Check on Cordon with the full GAMMA profile:

```powershell
./tools/check-monolith-world.ps1 -GammaProfile '<GAMMA>' -Shots .build/world-shots/monolith
```

Shaders of ours that are stored compiled are rebuilt by `tools/post.ps1` (post-processing) and `tools/rays.ps1` (rays).

### DLSS

DLSS is optional. Put the NVIDIA DLSS SDK into `.build/vendor/DLSS` before the build. Without it the engine is built with its own upscaling only.

The project does not include `nvngx_dlss.dll`. Get it from NVIDIA under its terms and put it beside `AnomalyDX11.exe`.

## Editor

```powershell
./tools/editor.ps1 -WithRuntime    # first time: editor and X-Ray Forge
./tools/editor.ps1                 # later: editor and its helper programs
```

| Parameter | Meaning |
| --- | --- |
| `-WithRuntime` | also build X-Ray Forge and check the libraries of the editor |
| `-Jobs 1…8` | parallel compilers, 2 by default. More need more memory |
| `-ConfigureOnly` | only fetch, patch and configure |
| `-Rebuild` | build everything anew |
| `-Target` | `LevelEditor`, `xrLevelBuilder` or `Both` |

| Result | Path |
| --- | --- |
| Editor | `.build/ix-out/bin/RelWithDebInfo/GammaRayEditor.exe` |
| Installer program | `ClairSetup.exe` beside the editor |
| Level builder | `.build/gre-cook/GammaCook.exe` |
| X-Ray Forge | `.build/xrf-tools/target/release/xrf-cli.exe` |

Logs: `.build/ix-config.log`, `.build/ix-build.log`, `.build/xrf-build.log`.

## First project

Build the engine and the editor first. Then:

```powershell
./tools/editor-project.ps1 -Project '<project folder>' -GammaProfile '<GAMMA>' -Empty -Open
```

`-Empty` makes a game of your own with ground and a player. Use `-Import l01_escape` instead to take Cordon apart for editing; this takes some minutes. Open the same project later with `-Project '<project folder>' -GammaProfile '<GAMMA>' -Open`.

> The folder given as `-GammaProfile` is remembered in `.build/library-root.txt`, and the Projects window of the editor uses it too. It is a GAMMA installation or the [asset library](install.md).

The big world is needed only for projects from the template "The whole world": [how it is built](world.md).

## Checks

| Command | What it does |
| --- | --- |
| `npm ci --prefix tools/sdk-mcp --ignore-scripts`, then `node tools/sdk-mcp/check.mjs` | checks the MCP server |
| `node tools/sdk-mcp/check-editor.mjs` | drives a real editor on a copy of the default project |
| `./tools/check-editor-project.ps1` | opens, edits and saves a project; `-CookAndPlay`, `-Prefab`, `-Text`, `-Weather` choose other checks |

## Making a release

`tools/release/stage.ps1` lays out the library and the game, `tools/release/pack.cpp` packs them into `ClairObscure-Setup.exe` and parts of at most 1.9 GB. The packer uses the same code as the editor (`sdk/ix/GammaSetup.h`), the installer is `sdk/setup/setup.cpp`.

```powershell
./tools/release/stage.ps1 -GammaProfile '<GAMMA>' -World .build/gre-one/gamedata -Out '<folder>'
```

`-Without '*name*'` leaves files of the world out. Compile `pack.cpp` as C++20 and start it without parameters to see its arguments. The installer fetches parts from the address given there; parts beside it are taken first.
