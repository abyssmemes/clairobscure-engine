# Build the engine from monolith/. -Fast skips whole-program optimization.
param([string]$Configuration='DX11',[switch]$Fast)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath("$PSScriptRoot/..")
# ATL of Visual Studio 17.14 comes straight from Microsoft and stays in .build, nothing is installed.
$packages=[ordered]@{
    'Headers.base'='f8d375a254b6cfdbe0e7dc4fe7342d6212052068eb6394070dd932c815adb500','include/atlstr.h'
    'X64.base'='6dd0b7f8079c654db2b8fdaebc74900e8418b5204914a77bde93a5b01ac0998c','lib/x64/atls.lib'
}
foreach($id in $packages.Keys){
    $hash,$check=$packages[$id]
    if(Test-Path "$root/.build/atl-$id/Contents/VC/Tools/MSVC/14.44.35207/atlmfc/$check"){continue}
    $null=New-Item -ItemType Directory -Force -Path "$root/.build"
    $file="$root/.build/Microsoft.VC.14.44.17.14.ATL.$id.vsix"
    if(!(Test-Path $file) -or (Get-FileHash $file).Hash -ne $hash){
        Invoke-WebRequest "https://download.visualstudio.microsoft.com/download/pr/d2fa077f-a814-4fb2-b903-1fca7658d17e/$hash/$(Split-Path $file -Leaf)" -OutFile $file
    }
    if((Get-FileHash $file).Hash -ne $hash){throw "Unexpected SHA-256 for $file"}
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::ExtractToDirectory($file,"$root/.build/atl-$id",$true)
}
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
