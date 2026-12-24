# Build the engine from monolith/. -Fast skips whole-program optimization.
param([string]$Configuration='DX11',[switch]$Fast)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath("$PSScriptRoot/..")
if(!(Test-Path "$root/.build/atl-X64.base")){throw 'ATL is missing in .build. Run tools/build.ps1 once to fetch it'}
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -property installationPath
if(!$vs){throw 'Install Visual Studio 2022 Build Tools with C++ x64'}
# LuaJIT starts msvcbuild.bat from the current directory.
Remove-Item Env:NoDefaultCurrentDirectoryInExePath -ErrorAction SilentlyContinue
Push-Location "$root/monolith"
try{
    & "$vs\MSBuild\Current\Bin\amd64\MSBuild.exe" src\engine-vs2022.sln /m:4 /nr:false "/p:Configuration=$Configuration" /p:Platform=x64 "/p:GammaFast=$([int]$Fast.IsPresent)" /p:CL_MPCount=8 "/p:ForceImportBeforeCppTargets=$root\tools\monolith.props" /nologo /clp:ErrorsOnly /fl "/flp:logfile=$root\.build\monolith-$Configuration.log;verbosity=minimal;encoding=utf-8"
    if($LASTEXITCODE){throw "Engine build failed. See .build/monolith-$Configuration.log"}
}finally{Pop-Location}
$dlss="$root/.build/vendor/DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll"
if(Test-Path $dlss){Copy-Item $dlss "$root/monolith/_build/_game/bin_dbg/"}
Get-Item "$root/monolith/_build/_game/bin_dbg/Anomaly$Configuration.exe"
