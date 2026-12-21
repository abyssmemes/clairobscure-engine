#requires -Version 7.0
param([switch]$Gpu)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
. "$PSScriptRoot/gre-test-workspace.ps1"
Invoke-GreTestWorkspace xray {
param($scratch,$logDir)
$locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $locator -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$obj="$root\.build\axr\OutputDirectory\Intermediate\Release\xrRender_R4\GammaLightR4.obj"
if(!(Test-Path -LiteralPath $obj)){throw 'Build R4 Release first'}
Push-Location $scratch
try{
    $post=Join-Path (Split-Path $obj) 'GammaPostR4.obj'
    $flags=if($Gpu){'/DGRE_CAPTURE_GPU "'+$post+'"'}else{""}
    & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /EHsc /std:c++17 /MD /O2 $flags ""$PSScriptRoot\check-gre-capture.cpp"" ""$obj"" /link /LTCG /OPT:REF /OUT:capture.exe" *> "$logDir/capture.log"
    if($LASTEXITCODE){Get-Content "$logDir/capture.log" -Tail 7;throw 'Capture test build failed'}
    & "$scratch/capture.exe"
    if($LASTEXITCODE){throw 'R4 image conversion failed'}
}finally{Pop-Location}
}
