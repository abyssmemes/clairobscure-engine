# Architecture

Clair Obscure Project has four parts: an engine, an editor, a mod with one seamless world, and a library of assets taken from S.T.A.L.K.E.R. Anomaly GAMMA. The target platform is Windows x64.

The project used to be called Gamma-Ray, and its editor GRE. Those names survive in folders, commands, environment variables, C++ namespaces and log lines (`gre_*`, `GRE_*`, `Gamma*.cpp`, `GammaRayEditor.exe`). They mean the same project.

## Parts

| Part | What it is | Where |
| --- | --- | --- |
| Clair Obscure Engine | C++ fork of [xray-monolith](https://github.com/themrdemonized/xray-monolith) (Modded Exes), edited in place. Runs the game, A-Life and Lua | [`monolith/`](../../monolith/GAMMA-RAY.md) |
| Clair Obscure Editor | [IX-Ray](https://github.com/ixray-team/ixray-1.6-stcop) SDK at a pinned revision, patched by a script, with our headers compiled in | `tools/ix-editor.mjs`, `sdk/ix` |
| The mod | Scripts, settings and texts of the seamless world, plus the tools that build it from GAMMA locations | `sdk/world`, `tools/world-*.mjs` |
| Asset library | Models, textures, sounds, shaders, scripts and configs of GAMMA. Not stored in Git | an installed GAMMA for work from source, a shared asset pack for the [installers](install.md) |

Two helper programs run beside the editor. X-Ray Forge (`xrf-cli.exe`, built from a pinned revision with our patches) compiles and decompiles levels and spawn files. `GammaCook.exe` (`sdk/cook`) drives it for one project.

## Data flow

```mermaid
flowchart LR
    GAMMA["GAMMA assets<br/>(read only)"]
    Project["Project folder<br/>rawdata + gamedata"]
    Editor["Editor<br/>GammaRayEditor.exe"]
    Cook["GammaCook + X-Ray Forge"]
    Engine["Engine<br/>AnomalyDX11.exe"]
    World["Seamless world<br/>.build/gre-one"]
    Tools["tools/world-*.mjs"]
    MCP["MCP server<br/>tools/sdk-mcp"]
    AI["AI client"]
    Out["Game, installer<br/>or mod zip"]

    GAMMA -->|mounts| Editor
    GAMMA -->|mounts| Engine
    GAMMA --> Tools --> World --> Engine
    Editor <--> Project
    Editor -->|build level| Cook --> Project
    Project --> Engine
    Editor <-->|"live link, pipe clair-live-PID"| Engine
    AI <-->|stdio| MCP <-->|"pipe GammaRayEditor"| Editor
    Project --> Out
    Engine -->|"packs the game (GRE_PACK)"| Out
```

### Layers of files

Nothing from GAMMA is copied into a project. `tools/gre-gamma-profile.ps1` reads the Mod Organizer 2 profile `G.A.M.M.A` and lists its archives and mod folders in load order. The list goes into the file system description of the engine (`fsgame.ltx`) and of the editor (`gre.generated.ltx`):

| Line | Meaning |
| --- | --- |
| `$gre_pack_N$` | mount one archive |
| `$gre_layer_N$` | mount one folder over the previous ones |
| `$gre_library$`, `$gre_library_end$` | between them only pictures, models, sounds and shaders are taken; used by games of their own |

The last layer wins. When a scene is started from the editor the order is: GAMMA, start scripts from `sdk/play/gamedata`, the look of our mod, `gamedata` of the project. A project that is a game of its own does not take scripts and settings of GAMMA.

The engine reads these lines in `monolith/src/xrCore/LocatorAPI.cpp`; the editor gets the same code from `tools/ix-editor.mjs`.

### Play and the live link

The editor and the engine are separate processes. Play starts `AnomalyDX11.exe` with `-gre_live`; the engine window is borderless and is kept exactly over the Game page (`-gre_host`, `-gre_place`). A crash of the game does not close the editor.

With `-gre_live` the engine opens the local pipe `\\.\pipe\clair-live-<pid>`. The editor sends pieces of Lua, the engine runs them between frames and returns text. The commands live in [`gre_live.script`](../../sdk/play/gamedata/scripts/gre_live.script). [`tools/live.mjs`](../../tools/live.mjs) talks to the same pipe from a terminal. Remote connections to the pipe are rejected.

`-gre_live` lets any local program run Lua in the game. It is a development key, do not use it for ordinary play.

### MCP

The editor listens on the local pipe `GammaRayEditor` ([`GammaBridge.h`](../../sdk/ix/GammaBridge.h)), one JSON object per line. The [MCP server](../../tools/sdk-mcp/README.md) turns its tools into these requests. They use the same scene, undo history and documents as the user's own actions. [Extensions](../../sdk/extensions/README.md) call the same operations from Lua.

## Folder map

| Folder | Contents |
| --- | --- |
| `monolith` | Engine sources. [`GAMMA-RAY.md`](../../monolith/GAMMA-RAY.md) lists our changes |
| `sdk/ix` | Our part of the editor, C++ headers |
| `sdk/cook` | Level builder `GammaCook` |
| `sdk/setup` | Installer of finished games |
| `sdk/nodes` | Blueprint nodes and example graphs |
| `sdk/templates` | Project templates |
| `sdk/extensions` | Extensions shipped with the editor |
| `sdk/play` | Game scripts needed by projects: blueprints, live link, match, co-op, timelines |
| `sdk/world` | Game scripts, settings and texts of the mod |
| `sdk/editor` | Settings and script classes of the editor program itself |
| `tools` | Build scripts, world tools, MCP server, checks, film recording |
| `branding` | Icons and splash screens |
| `design` | Internal plans and research, in Russian: [index](../../design/README.md) |
| `.build` | Everything downloaded or generated. Not in Git |

## Further reading

[Engine](engine.md) · [World](world.md) · [Editor internals](sdk.md) · [Building](build.md) · [Making mods](modding.md)
