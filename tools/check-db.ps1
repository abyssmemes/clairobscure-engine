#requires -Version 7.0
param([string[]]$Root,[switch]$MipOnly,[switch]$GeometryOnly,[switch]$JointsOnly)
if(@($GeometryOnly,$MipOnly,$JointsOnly).Where({$_}).Count -gt 1){throw 'Choose a single database check'}
$ErrorActionPreference='Stop'
$paths=@(foreach($item in $Root){(Resolve-Path -LiteralPath $item).Path})
if($MipOnly){
    if(!$paths.Count){throw 'MipOnly requires an archive root'}
    $paths=@('--mips')+$paths
}
Push-Location (Split-Path $PSScriptRoot)
try{
    $null=New-Item -ItemType Directory -Force .build
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    if($GeometryOnly -or $JointsOnly){
        $dbCheckMode=if($GeometryOnly){'--geometry'}else{'--joints'}
        if(!$paths.Count){throw "$dbCheckMode requires an archive root"}
        . "$PSScriptRoot/gre-test-workspace.ps1"
        Invoke-GreTestWorkspace xray {
            param($scratch,$logs)
            Push-Location $scratch
            try{
                & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /std:c++17 /EHsc /O2 /UNDEBUG ""$PSScriptRoot/check-db.cpp"" /link /OPT:REF /OUT:check-db.exe"
                if($LASTEXITCODE){throw "$dbCheckMode test build failed"}
                & "$scratch/check-db.exe" $dbCheckMode @paths
                if($LASTEXITCODE){throw "$dbCheckMode verification failed"}
            }finally{Pop-Location}
        }
        return
    }
    if($MipOnly){
        . "$PSScriptRoot/gre-test-workspace.ps1"
        $xr=(Resolve-Path '.build/axr/SourcesAXR/xrCore').Path
        Invoke-GreTestWorkspace xray {
            param($scratch,$logs)
            # Build the actual X-Ray compressor without xrCore's global PCH.
            (Get-Content -LiteralPath "$xr/rt_lzo1x_1.cpp" -Raw).Replace('#include "stdafx.h"','').Replace('#pragma hdrstop','') |
                Set-Content -LiteralPath "$scratch/codec.cpp" -Encoding utf8NoBOM
            Push-Location $scratch
            try{
                & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /std:c++17 /EHsc /O2 /UNDEBUG /DGRE_R4_MIPS /I""$xr"" ""$PSScriptRoot/check-db.cpp"" codec.cpp /link /OPT:REF /OUT:check-db.exe"
                if($LASTEXITCODE){throw 'Mip test build failed'}
                & "$scratch/check-db.exe" @paths
                if($LASTEXITCODE){throw 'Mip range verification failed'}
            }finally{Pop-Location}
        }
        return
    }
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /std:c++17 /EHsc /O2 /UNDEBUG /Fo.build/check-db.obj /Fe.build/check-db.exe tools/check-db.cpp"
    if($LASTEXITCODE){throw "compile"}
    & .build/check-db.exe @paths
    if($LASTEXITCODE){throw 'Database reader test failed'}
}finally{Pop-Location}
