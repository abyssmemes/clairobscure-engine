#requires -Version 7.0
# Test the actual R4 pass over synthetic G-buffer values.
param([switch]$Water,[switch]$Light,[switch]$Terrain,[string]$ProfileRoot)
if($Terrain -and ($Water -or $Light)){throw 'Run the terrain check separately'}
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/r4-scatter-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $root
try{
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc" "$build/GammaBridge.inc" "$build/GammaScatterR4.inc" "$build/GammaVolumeR4.inc" "$build/GammaWaterR4.inc" "$build/GammaSurfaceR4.inc" "$build/GammaCloudsR4.inc"
    if($LASTEXITCODE){throw 'Shader stage failed'}
}finally{Pop-Location}
Push-Location $build
try{
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /UNDEBUG /I. /I`"$root/engine`" `"$root/tools/check-scatter-r4.cpp`" `"$root/engine/GammaCloudsR4.cpp`" /link d3d11.lib d3dcompiler.lib user32.lib gdi32.lib"
    if($LASTEXITCODE){throw 'R4 scatter test compilation failed'}
    $options=@(if($Terrain){'terrain'};if($Water){'water'};if($Light){'light'})
    if($ProfileRoot){
        if(!$Terrain){throw 'Use -ProfileRoot with -Terrain'}
        $dir=(Resolve-Path -LiteralPath "$ProfileRoot/Gamma").Path
        $list="$dir/profiles/G.A.M.M.A/modlist.txt"
        $inputFiles='deffer_terrain_high_flat_d.ps','screenspace_common_ripples.h','settings_screenspace_puddles.h','settings_screenspace_terrain.h'
        $audit=Import-Csv "$root/design/gamma-audit/r3.csv"
        $layers=Import-Csv "$root/design/gamma-audit/mods.csv"
        $active=@(Get-Content -LiteralPath $list | Where-Object { $_.StartsWith('+') } | ForEach-Object { $_.Substring(1) })
        foreach($name in $inputFiles){
            $rel="gamedata/shaders/r3/$name"
            $id=($audit | Where-Object Path -eq $rel).MO2_ID
            $expected=($layers | Where-Object ID -eq $id).Layer
            $winner=$active | Where-Object { [IO.File]::Exists("$dir/mods/$_/$rel") } | Select-Object -First 1
            if(!$winner -or $winner -ne $expected -or [IO.File]::Exists("$dir/overwrite/$rel")){
                throw "Changed MO2 shader provider for $name, refresh the audit"
            }
            $options+="$dir/mods/$winner/$rel"
        }
    }
    ./check-scatter-r4.exe "$root/Advanced-X-Ray/Game/CallOfPripyat/gamedata/shaders/r3/combine_1.ps" @options
    if($LASTEXITCODE){throw 'R4 scatter test failed'}
}finally{Pop-Location}
