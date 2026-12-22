#requires -Version 7.0
param([string]$Exe,[switch]$EditorOnly,[switch]$Capture,[string]$SdkLevel)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
. "$PSScriptRoot/gre-test-workspace.ps1"
Invoke-GreTestWorkspace authoring {
param($work,$logs)
$src="$work/project"
$dest="$work/release"
$null=New-Item -ItemType Directory -Path "$src/addons/probe",$dest
if($Capture){Copy-Item -LiteralPath "$root/sdk/branding" -Destination $src -Recurse}
Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$src/addons" -Recurse
Copy-Item -LiteralPath "$PSScriptRoot/godot-mcp/r4-author-test.gd" -Destination "$src/addons/probe/plugin.gd"
$driver=if($SdkLevel){'gre-sdk-game.gd'}else{'r4-authored-game.gd'}
Copy-Item -LiteralPath "$PSScriptRoot/godot-mcp/$driver" -Destination "$src/main.gd"
@'
[plugin]
name="Authoring check"
description="GRE"
author="GRE"
version="1"
script="plugin.gd"
'@|Set-Content "$src/addons/probe/plugin.cfg"
@'
config_version=5
[application]
config/name="GRE Authoring Lab"
run/main_scene="res://main.tscn"
[display]
window/size/viewport_width=1280
window/size/viewport_height=720
[physics]
3d/physics_engine="Jolt Physics"
jolt_physics_3d/queries/enable_ray_cast_face_index=true
[rendering]
rendering_device/driver.windows="d3d12"
[editor_plugins]
enabled=PackedStringArray("res://addons/gamma_core/plugin.cfg")
'@|Set-Content "$src/project.godot"
@'
[gd_scene format=3]
[ext_resource type="Script" path="res://main.gd" id="1"]
[node name="Root" type="Node3D"]
script = ExtResource("1")
'@|Set-Content "$src/main.tscn"
@'
[preset.0]
name="GRE"
platform="Windows Desktop"
export_filter="all_resources"
include_filter=""
exclude_filter="addons/probe/*"
export_path="../release/Launch.exe"
[preset.0.options]
binary_format/architecture="x86_64"
application/modify_resources=false
debug/export_console_wrapper=0
gamma_ray/include_r4=true
'@|Set-Content "$src/export_presets.cfg"
function Invoke-GreAuthorStep([string]$name,[string]$options,[string]$marker='',[string]$file=$Exe,[string]$cwd=$src){
    $log="$logs/$name.log"
    [IO.File]::WriteAllText($log,'')
    $p=Start-Process -FilePath $file -WorkingDirectory $cwd -WindowStyle Hidden -PassThru -ArgumentList "--audio-driver Dummy --log-file `"$log`" $options"
    $timeout=if($Capture -and $name -eq 'editor'){180000}else{90000}
    if(!$p.WaitForExit($timeout)){$p.Kill($true);$p.WaitForExit();throw "$name timeout"}
    $output=[IO.File]::ReadAllText($log)
    if($p.ExitCode -or $output -match 'ERROR:' -or !$output.Contains($marker)){
        Get-ChildItem "$work/.userdata" -Recurse -Filter godot.log |ForEach-Object {Get-Content $_.FullName -Tail 15}
        Get-Content $log -Tail 14
        throw "$name failed ($($p.ExitCode)). See $log"
    }
    Write-Host "$name $marker"
}
& "$PSScriptRoot/install-gre-orchestrator.ps1" -Target $src
Invoke-GreAuthorStep import '--headless --import'
$project=[IO.File]::ReadAllText("$src/project.godot")
$project.Replace('plugin.cfg")','plugin.cfg", "res://addons/probe/plugin.cfg")') |Set-Content "$src/project.godot"
$oldSdk=$env:GRE_SDK_LEVEL
$oldF5,$oldCapture=$env:GRE_AUTHOR_F5,$env:GRE_LEVEL_CAPTURE
try{
    $options='--headless --editor'
    if($Capture){
        $options='--editor --resolution 1600x900'
        $env:GRE_LEVEL_CAPTURE="$logs/level.png"
    }
    if($SdkLevel){
        $env:GRE_SDK_LEVEL=(Resolve-Path -LiteralPath $SdkLevel).Path.Replace('\','/')
    }else{Remove-Item Env:GRE_SDK_LEVEL -ErrorAction SilentlyContinue}
    if($EditorOnly){
        $marker=if($SdkLevel){'AUTHOR SDK saved'}else{'AUTHOR saved'}
        Invoke-GreAuthorStep editor "$options --quit-after 2400" $marker
    }else{
        $env:GRE_AUTHOR_F5="$work/f5.log"
        Invoke-GreAuthorStep editor $options 'AUTHOR F5 '
    }
}finally{$env:GRE_SDK_LEVEL=$oldSdk;$env:GRE_AUTHOR_F5,$env:GRE_LEVEL_CAPTURE=$oldF5,$oldCapture}
if($EditorOnly){return}
$project |Set-Content "$src/project.godot"
if(!$SdkLevel){
    $mount=[IO.File]::ReadAllText((Join-Path (Split-Path $Exe) 'GammaXR/local.txt')).Trim()
    if(![IO.File]::Exists($mount)){throw 'Local game mount missing'}
}
$render='--max-fps 60'
Invoke-GreAuthorStep export '--headless --export-release GRE'
if((Test-Path "$dest/GammaXR/local.txt") -or !(Test-Path "$dest/GammaXR/GammaXR.dll")){throw 'Invalid R4 export'}
if(!$SdkLevel){[IO.File]::WriteAllText("$dest/GammaXR/local.txt",$mount)}
Invoke-GreAuthorStep player "$render" 'AUTHOR played' "$dest/Launch.exe" $dest
}
