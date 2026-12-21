#requires -Version 7.0
# Build only the native AXR host and session. No game or editor framework is linked here.
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $out='.build\gre-source\bin\GammaXR'
    $obj='.build\gre-xrlink'
    $null=New-Item -ItemType Directory -Force -Path $obj,$out
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 C++ x64 required'}
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /Fo$obj\ /Fe$out\GammaPlayHost.exe engine\GammaPlayHost.cpp engine\GammaR4Session.cpp /link /INCREMENTAL:NO ole32.lib"
    if ($LASTEXITCODE) { throw "GammaPlayHost build failed ($LASTEXITCODE)" }
    Get-Item "$out/GammaPlayHost.exe"
} finally { Pop-Location }
