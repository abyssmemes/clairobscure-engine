#requires -Version 7.0
# The editor starts these two native workers without a second UI.
param([ValidateSet('All','Play','Cook')][string]$Target='All')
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
    if ($Target -eq 'All') {
        # The installer of finished games
        $bin='.build\ix-out\bin\RelWithDebInfo'
        $null=New-Item -ItemType Directory -Force -Path "$obj\setup",$bin
        & $env:ComSpec /d /c "call ""$vc"" >nul && rc /nologo /fo $obj\setup\setup.res sdk\setup\setup.rc && cl /nologo /utf-8 /EHsc /std:c++20 /O2 /MT /DNDEBUG /Fo$obj\setup\ /Fe$bin\ClairSetup.exe sdk\setup\setup.cpp $obj\setup\setup.res /link /INCREMENTAL:NO /SUBSYSTEM:WINDOWS"
        if ($LASTEXITCODE) { throw "ClairSetup build failed ($LASTEXITCODE)" }
    }
    if ($Target -ne 'Cook') {
        & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /Fo$obj\ /Fe$out\GammaPlayHost.exe engine\GammaPlayHost.cpp engine\GammaR4Session.cpp /link /INCREMENTAL:NO ole32.lib"
        if ($LASTEXITCODE) { throw "GammaPlayHost build failed ($LASTEXITCODE)" }
        Get-Item "$out/GammaPlayHost.exe"
    }
    if ($Target -ne 'Play') {
        & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /I.build\ix-out\_deps_header_only /Fo$obj\ /Fe$out\GammaCook.exe engine\GammaCook.cpp engine\GammaDatabase.cpp engine\GammaXRayLevel.cpp /link /INCREMENTAL:NO"
        if ($LASTEXITCODE) { throw "GammaCook build failed ($LASTEXITCODE)" }
        Get-Item "$out/GammaCook.exe"
    }
} finally { Pop-Location }
