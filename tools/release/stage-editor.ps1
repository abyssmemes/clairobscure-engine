#requires -Version 7.0
# Lays out the editor for a release beside what stage.ps1 has made:
#   <Out>/world   the big world, common to the game and the editor (taken out of <Out>/game)
#   <Out>/editor  the editor with everything it starts. The folders stand as in the source, so every tool works as it is
#   <Out>/land    the data the ground of the world is made from
# Build first: tools/editor.ps1, tools/build-editor-host.ps1, tools/build-monolith.ps1, tools/build-xrf.ps1
param([Parameter(Mandatory)][string]$Out,[string]$Node=(Get-Command node.exe).Source)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath("$PSScriptRoot/../.."); $editor="$Out/editor/editor"; $land="$Out/land/editor"
function Copy-Tree([string]$Inner,[string]$To=$editor,[string[]]$Not=@()){
    $null=robocopy "$root/$Inner" "$To/$Inner" /MIR /MT:8 /NFL /NDL /NJH /NJS /NP $(if($Not){'/XF';$Not}) $(if($Inner -eq 'tools'){'/XD';"$root/tools/release";"$root/tools/films"})
    if($LASTEXITCODE -ge 8){throw "Not copied: $Inner"}
}
# --- the world and the words for those who read Russian, for both programs
if([IO.Directory]::Exists("$Out/game/world")){
    $null=New-Item -ItemType Directory -Force -Path "$Out/world"
    Move-Item -LiteralPath "$Out/game/world" -Destination "$Out/world/world"
}
$words="$Out/game/@ru/gamedata/configs/localization.ltx"
if([IO.File]::Exists($words)){
    $null=New-Item -ItemType Directory -Force -Path "$Out/world/@ru/world/gamedata/configs"
    Move-Item -LiteralPath $words -Destination "$Out/world/@ru/world/gamedata/configs/" -Force
    Remove-Item -LiteralPath "$Out/game/@ru" -Recurse
}
# --- the editor
foreach($one in 'tools','sdk/nodes','sdk/templates','sdk/editor','sdk/play','sdk/world','sdk/extensions','.build/ix/gamedata'){Copy-Tree $one}
$bin="$editor/.build/ix-out/bin/RelWithDebInfo"
$null=New-Item -ItemType Directory -Force -Path $bin,"$editor/.build/gre-cook","$editor/.build/xrf-tools/target/release","$editor/monolith/_build/_game/bin_dbg"
# The library of NVIDIA is not ours to give, the notes about projects are of this computer
foreach($f in Get-ChildItem "$root/.build/ix-out/bin/RelWithDebInfo" -File | Where-Object {$_.Extension -in '.exe','.dll','.ini' -and $_.Name -ne 'nvngx_dlss.dll'}){Copy-Item -LiteralPath $f.FullName $bin -Force}
Copy-Item -LiteralPath "$Out/game/appdata/user.ltx" "$editor/sdk/play" -Force # the pictures of the game in the editor are as in the game
foreach($f in 'fs.ltx','LICENSE.md'){Copy-Item -LiteralPath "$root/.build/ix/$f" "$editor/.build/ix" -Force}
Copy-Item -LiteralPath "$root/.build/gre-cook/GammaCook.exe" "$editor/.build/gre-cook" -Force
Copy-Item -LiteralPath "$root/.build/xrf-tools/target/release/xrf-cli.exe" "$editor/.build/xrf-tools/target/release" -Force
Copy-Item -LiteralPath "$root/monolith/_build/_game/bin_dbg/AnomalyDX11.exe" "$editor/monolith/_build/_game/bin_dbg" -Force
Copy-Item -LiteralPath "$root/monolith/License.txt" "$editor/monolith" -Force
Copy-Item -LiteralPath $Node "$bin/node.exe" -Force # beside the program it is found first
# The runtime of the compiler and DirectX, for each folder that holds a program
$vs=& "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe" -products '*' -latest -property installationPath
$kits=foreach($kit in 'CRT','OpenMP'){(Get-ChildItem "$vs/VC/Redist/MSVC/*/x64/Microsoft.VC143.$kit" -Directory|Sort-Object FullName|Select-Object -Last 1).FullName}
if(@($kits).Count -ne 2){throw 'The runtime of Visual C++ is not found'}
$system=@($kits|ForEach-Object{Get-ChildItem "$_/*.dll"})+@('d3dx9_43.dll','d3dx11_43.dll','d3dcompiler_47.dll'|ForEach-Object{Get-Item "$env:SystemRoot/System32/$_"})
foreach($to in $bin,"$editor/monolith/_build/_game/bin_dbg"){Copy-Item -LiteralPath $system.FullName $to -Force}
Copy-Item "$(@($kits)[0])/vcruntime140.dll" "$editor/.build/xrf-tools/target/release" -Force
# --- the data of the ground
Copy-Tree '.build/world' $land @('*.dds','*.bak','*.old')
Copy-Item -LiteralPath "$root/.build/world/map/map.dds" "$land/.build/world/map" -Force
$null=New-Item -ItemType Directory -Force -Path "$land/.build/gre-world/gamedata/textures/terrain"
Copy-Item "$root/.build/gre-world/gamedata/textures/terrain/terrain_join_01.thm" "$land/.build/gre-world/gamedata/textures/terrain" -Force
foreach($d in 'world','game','editor','land'){"${d}: $([math]::Round((Get-ChildItem "$Out/$d" -Recurse -File|Measure-Object Length -Sum).Sum/1GB,2)) GB"}
exit 0
