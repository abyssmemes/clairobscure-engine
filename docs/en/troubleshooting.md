# Troubleshooting

Look at the end of the log first. Lines with `!` are errors.

## Logs

| What | Where |
| --- | --- |
| Installed game | `<game>/appdata/logs/xray_<user>.log` |
| Game started from the editor | `<project>/play/appdata/logs/xray_<user>.log` |
| The big world from source | `.build/gre-one/play/appdata/logs/xray_<user>.log` |
| Editor | `<project>/logs/leveleditor-*.log` |
| Level build | `<project>/logs/gre-cook.log` |
| Engine build | `.build/monolith-DX11.log` |
| Editor build | `.build/ix-config.log`, `.build/ix-build.log` |
| X-Ray Forge build | `.build/xrf-build.log` |

After a crash a `.mdmp` file may lie beside the game log. The log name, its paths and the dump may contain your Windows user name: look before you publish them.

## Game

| Symptom | What to do |
| --- | --- |
| Rays cannot be switched on, log: `GRE rays: the card or the system cannot cast rays` | The card or driver lacks the needed DirectX 12 features. Update the driver. Without support the game works without rays |
| `GRE rays: the card stopped` | The ray device was lost. Restart the game with `gre_rays 0` and update the driver |
| `GRE scale: DLSS does not work` | Needs an NVIDIA card that supports DLSS and `nvngx_dlss.dll` beside the exe. The file is not included. `gre_upscale 1` is our own upscaling |
| `r4_gamma_post` has no effect | It does not work together with MSAA |
| Low frame rate | Lower `gre_rays`, `gre_far_grass`, `gre_horizon`; try `gre_upscale 1`. `gre_frame_log 10` writes the cost of a frame to the log |
| Not enough video memory | Lower `gre_video_memory` or `gre_texture_budget`, then load the save again |
| Wrong pictures after an update | Close the game, delete `appdata/shaders_cache` and `appdata/small_textures.bin`. They are made again, the first start is longer |
| The game does not start after a change of settings | Rename `appdata/user.ltx` and start again |

## Playing with friends

Not tested with live people yet.

| Message | Meaning |
| --- | --- |
| Nobody answers. Is the world open? | The address cannot be reached. Forward the UDP port `coop_port` (27310 by default) on the router of the host, or switch `coop_router` on if the router supports UPnP. There is no relay server |
| The friend has another version of the game | Both need the same build |
| The friend has other mods. They must be the same | Mods and settings files must be equal |

## Installer

| Message | What to do |
| --- | --- |
| The folder must have a full path of Latin letters | Choose for example `D:\Games\Clair` |
| This folder is not empty, choose another one | Only an empty folder or an earlier installation is accepted |
| Not enough room on this disk | Choose another disk |
| The installer is damaged | Download it again. If there are parts, all must lie beside the exe |

## Editor

| Symptom | What to do |
| --- | --- |
| The project can not be prepared, see … | The reason is in `project.txt`, the message shows its path |
| Node did not start | The windows Land and Places need Node.js. An installed editor brings its own, for an editor from source it is installed apart |
| The whole world is not prepared | Run the installer again and tick "Data for making the ground of the world anew" |
| Projects are not created, the path to GAMMA is wrong | [Give the path explicitly](build.md#first-project) |
| `Missing project.gamma.json` | The folder is not a project, make one with `-Empty`, `-Import` or `-World` |
| `Absent MO2 layer …` | A mod enabled in the profile has no folder. Repair GAMMA in Mod Organizer |
| `GRE Play stopped: exit=…` | The game closed. The reason is in the log of the game, not of the editor |
| Blender is not installed | Install Blender or save the model as `.glb` |
| The folder … is not empty | "Make the game" protects files of others. Choose another folder for games |
| MCP: `The editor is not running. Call editor_start` | Start the editor or call `editor_start` |

## Build

| Message | What to do |
| --- | --- |
| `Unexpected IX-Ray source changes`, `Local IX-Ray changes in …` | `.build/ix` was changed by hand. Save your changes elsewhere and restore the file with Git inside `.build/ix` |
| `Build the engine first` | Run `./tools/build-monolith.ps1` |
| The compiler runs out of memory | `./tools/editor.ps1 -Jobs 1` |

If nothing helps, open an issue as described in [CONTRIBUTING](../../CONTRIBUTING.md).
