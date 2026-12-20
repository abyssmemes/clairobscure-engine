#requires -Version 7.0
param([string]$Exe,[string]$Mount,[switch]$Compatibility,[switch]$GeometryOnly,[switch]$ExportGeometry,[string]$StaticLevel,[string]$Textures,[string]$ArchiveRoot,[string]$ArchiveLevel,[switch]$LifeGraph,[switch]$Skeleton,[switch]$SharedSkin,[switch]$MipTurn,[switch]$Readback,[string]$AtlasLayout,[string]$ArchiveLayout)
if($AtlasLayout -and (!$StaticLevel -or $Skeleton -or $LifeGraph -or $ArchiveLevel)){throw 'Atlas needs a layout and a local levels directory'}
if($Readback -and ($MipTurn -or $SharedSkin -or $Compatibility -or $LifeGraph -or $Skeleton -or $StaticLevel -or $ArchiveRoot -or $GeometryOnly -or $ExportGeometry -or $Mount)){throw 'Readback uses the local headless R4 mount'}
if($MipTurn -and ($SharedSkin -or $Compatibility -or $LifeGraph -or $Skeleton -or $StaticLevel -or $ArchiveRoot -or $GeometryOnly -or $ExportGeometry -or $Mount)){throw 'MipTurn uses the local D3D12 lab mount'}
if($SharedSkin -and ($Compatibility -or $LifeGraph -or $Skeleton -or $StaticLevel -or $ArchiveRoot -or $GeometryOnly -or $ExportGeometry)){throw 'SharedSkin requires the embedded D3D12 runtime'}
if($Skeleton -and (!$ArchiveRoot -or $LifeGraph -or $StaticLevel -or $ArchiveLevel)){throw 'Specify only the archive root for the skeleton test'}
if($LifeGraph -and (!$ArchiveRoot -or $StaticLevel -or $ArchiveLevel)){throw 'Specify only the archive root for the graph test'}
if($ArchiveLevel -and ($StaticLevel -or !$ArchiveRoot -or $ArchiveLevel -notmatch '^[a-zA-Z_][a-zA-Z_0-9]*$')){throw 'Specify a DB root and a level identifier without a loose level'}
if(!$LifeGraph -and !$Skeleton -and $ArchiveRoot -and !$StaticLevel -and !$ArchiveLevel){throw 'Specify a level'}
$checkLevel=$StaticLevel -or $ArchiveLevel
if($Skeleton -or $LifeGraph -or $ExportGeometry -or $checkLevel){$GeometryOnly=$true}
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!$Mount){$Mount="$root/.build/gre-cop/fsgame.ltx"}
if($GeometryOnly -and $Compatibility){throw "Native geometry requires D3D12"}
if(!$GeometryOnly -and !(Test-Path -LiteralPath $Mount)){throw 'Prepare the local R4 lab mount first'}
. "$PSScriptRoot/gre-test-workspace.ps1"
Invoke-GreTestWorkspace native {
param($scratch,$logDir)
$lab=Join-Path $scratch 'project'
Write-Host $logDir
$null=New-Item -ItemType Directory -Force "$lab/addons"
Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$lab/addons" -Recurse
Copy-Item -LiteralPath "$root/tools/godot-mcp/shared-frame-test.gd" -Destination $lab
'config_version=5'|Set-Content -LiteralPath "$lab/project.godot" -Encoding ascii
$work=$lab
if($GeometryOnly){
    if($LifeGraph -or $Skeleton){& "$root/tools/install-gre-orchestrator.ps1" -Target $lab}
    if($LifeGraph){
        $null=New-Item -ItemType Directory -Path "$lab/test-config" -Force
        @"
[base]
class = S_FOOD
inv_weight = 0.33
slot = -1
cost = 2
eat_portions_num = 2
"@ | Set-Content -LiteralPath "$lab/test-config/base.ltx" -Encoding utf8NoBOM
        @"
#include "base.ltx"
[fruit]:base
inv_name = "Тестовый фрукт"
cost = 7
eat_satiety = 0.2
"@ | Set-Content -LiteralPath "$lab/test-config/system.ltx" -Encoding utf8NoBOM
    @"
[gd_scene format=3]
[node name="NavigationRegion" type="Node3D"]
"@ | Set-Content -LiteralPath "$lab/nav_region.tscn" -Encoding ascii
    }
    $test=if($AtlasLayout){'xray-level-test.gd'}elseif($Skeleton){'gre-skeleton-test.gd'}elseif($LifeGraph){'gre-life-test.gd'}elseif($checkLevel){'gre-level-test.gd'}else{'gre-geometry-test.gd'}
    Copy-Item -LiteralPath "$root/tools/godot-mcp/$test" -Destination "$lab/test.gd"
    @"
[application]
config/name="GRE Native Geometry"
run/main_scene="res://main.tscn"
[physics]
3d/physics_engine="Jolt Physics"
jolt_physics_3d/queries/enable_ray_cast_face_index=true
[rendering]
rendering_device/driver.windows="d3d12"
"@ | Add-Content -LiteralPath "$lab/project.godot" -Encoding ascii
    @"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://test.gd" id="1"]
[node name="Native" type="Node"]
script = ExtResource("1")
"@ | Set-Content -LiteralPath "$lab/main.tscn" -Encoding ascii
}
if($ExportGeometry){
    $includeFiles=if($LifeGraph){"test-config/*.ltx"}else{""}
    $release="$lab-player"
    $null=New-Item -ItemType Directory -Path $release
    @"
[preset.0]
name="GRE"
platform="Windows Desktop"
export_filter="all_resources"
include_filter="$includeFiles"
exclude_filter=""
[preset.0.options]
binary_format/architecture="x86_64"
application/modify_resources=false
debug/export_console_wrapper=0
gamma_ray/include_r4=false
"@ | Set-Content -LiteralPath "$lab/export_presets.cfg" -Encoding ascii
}
function Confirm-GreLevelResidency([datetime]$since,[bool]$restore){
    # Only the local CoP fixture has a known X-Ray log path and level layout.
    if($Compatibility -or [IO.Path]::GetFullPath($Mount) -ne [IO.Path]::GetFullPath("$root/.build/gre-cop/fsgame.ltx")){return}
    $logs=@(Get-ChildItem -LiteralPath "$root/.build/gre-cop/mfs_userdata/logs" -File -Filter 'xray_*.log' |
        Where-Object LastWriteTimeUtc -ge $since |
        Where-Object {Select-String -LiteralPath $_.FullName -SimpleMatch 'GRE Frame12: decoded' -Quiet})
    if($logs.Count -ne 1){throw "Expected a single fresh level log, found $($logs.Count)"}
    Confirm-GreRasterDevice $logs[0].FullName $restore
    if($Readback){
        if(!(Select-String -LiteralPath $logs[0].FullName -SimpleMatch 'GRE Frame12: offscreen readback')){throw 'Missing Frame12 readback device'}
        Confirm-GreBaseImages $logs[0].FullName "$logDir/base-images.log"
    }
    $mips=@(Select-String -LiteralPath $logs[0].FullName -SimpleMatch 'GRE mip residency:' | ForEach-Object Line)
    $mips | Set-Content -LiteralPath "$logDir/mips.log"
    if($MipTurn){
        Confirm-GreBaseImages $logs[0].FullName "$logDir/base-images.log"
        if(!($mips -match 'prefetched=[1-9]\d* hits=[1-9]\d*')){
            throw 'No prefetched mip was used after entering the view'
        }
        $evicted=-1
        $returned=$false
        foreach($row in $mips){
            if($row -notmatch 'sources=[1-9]\d* uploads=(\d+) released=(\d+) obsolete=\d+ errors=0 baseKiB=(\d+) highKiB=(\d+)'){throw "Invalid streaming counters $row"}
            if([long]$Matches[3]+[long]$Matches[4] -gt 524288){throw 'Level texture budget exceeded'}
            if($evicted -ge 0 -and [int]$Matches[1] -gt $evicted){$returned=$true}
            if($evicted -lt 0 -and [int]$Matches[2] -gt 0){$evicted=[int]$Matches[1]}
        }
        if(!$returned){throw 'Expected high mips to be released and uploaded again after turning'}
    }
    $ui=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE UI: ' | ForEach-Object Line)
    if(!($ui -match 'renderer backend=none') -or !($ui -match 'shutdown backend=none') -or ($ui -match 'backend=unexpected')){
        throw 'Unexpected embedded ImGui renderer state'
    }
    $ui | Set-Content -LiteralPath "$logDir/ui-backend.log"
    $targets=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE targets: ' | ForEach-Object Line)
    $targets | Set-Content -LiteralPath "$logDir/targets.log"
    $aux=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE auxiliary: ' | ForEach-Object Line)
    $aux | Set-Content -LiteralPath "$logDir/auxiliary.log"
    $previews=@(Get-ChildItem -LiteralPath "$root/.build/gre-cop/mfs_userdata/savedgames" -File -Filter '*.dds' |
        Where-Object {$_.LastWriteTimeUtc -ge $since})
    $captures=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE save preview: D3D12 BC1 ' | ForEach-Object Line)
    if($previews.Count -or $captures.Count){
        if(!$previews.Count -or !$captures.Count){throw 'Native autosave preview missing'}
        foreach($file in $previews){
            $bytes=[IO.File]::ReadAllBytes($file.FullName)
            $side=[BitConverter]::ToUInt32($bytes,12)
            $blocks=[Math]::Ceiling($side/4.0)
            if(!$side -or $side -gt 2048 -or [BitConverter]::ToUInt32($bytes,16) -ne $side -or
                [Text.Encoding]::ASCII.GetString($bytes,0,4) -ne 'DDS ' -or
                [Text.Encoding]::ASCII.GetString($bytes,84,4) -ne 'DXT1' -or $bytes.Length -ne (128+8*$blocks*$blocks)){
                throw 'Invalid native save thumbnail'
            }
            $tile=[BitConverter]::ToUInt64($bytes,128)
            $different=$false
            for($i=136;$i -lt $bytes.Length;$i+=8){
                if($tile -ne [BitConverter]::ToUInt64($bytes,$i)){$different=$true;break}
            }
            if(!$different){throw 'Uniform native save thumbnail'}
        }
        $captures | Set-Content -LiteralPath "$logDir/save-preview.log"
    }
    if(!$aux.Count -or $aux[0] -notmatch 'boot events=0 fluid=0 colorViews=0 depthViews=0$'){throw 'Legacy GPU events or fluid allocated at boot'}
    if($restore){
        if(@($aux -match 'sync events=[1-9]').Count -ne 1 -or $aux[-1] -notmatch 'end events=[1-9]\d* fluid=[01] colorViews=2 depthViews=2$'){
            throw 'Expected a single GPU event pool for the compatibility world'
        }
        if(@($aux -match 'volume events=').Count -gt 1){throw 'Duplicate fluid initialization'}
    }elseif($aux.Count -ne 2 -or $aux[-1] -notmatch 'end events=0 fluid=0 colorViews=0 depthViews=0$'){
        throw 'Unexpected GPU events or fluid resources in native mode'
    }
    if(!($targets -match 'boot gbuffer=0 shadows=0 post=0 ready=0 generic=0 capture=0')){throw 'Legacy world targets allocated on startup'}
    if($restore){
        if(@($targets -match 'compatibility gbuffer=[3-6] shadows=[12] post=[1-9]\d+ ready=1 generic=1 capture=1').Count -ne 1){
            throw 'Expected a single G-buffer, shadow and post-processing restoration'
        }
    }elseif(($targets -match 'compatibility') -or !($targets -match 'end gbuffer=0 shadows=0 post=0 ready=0 generic=0 capture=0')){
        throw 'Unexpected compatibility targets on the native path'
    }
    $batches=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE textures: |CResourceManager::DeferredUpload .*START|t-report - base:' | ForEach-Object Line)
    $batches | Set-Content -LiteralPath "$logDir/texture-batches.log"
    # Named materials remain CPU descriptions at startup. Only internal slots
    # should exist before game objects register their late file textures.
    if(!($batches -match 'native registered=[1-9]\d* deferred=0$') -or !($batches -match 't-report - base:\s*\d+, 0 K$')){
        throw 'Unexpected compatibility texture residency at native startup'
    }
    $starts=@($batches -match 'DeferredUpload .*START')
    $flushes=@($batches -match 'compatibility batch restored')
    if($starts.Count -ne [int]$restore -or $flushes.Count -ne [int]$restore){
        throw 'Unexpected compatibility texture batch count'
    }
    $lines=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE R4 residency |\[Loading (VB|IB)\]' | ForEach-Object Line)
    $lines | Where-Object {$_ -match 'GRE R4 residency '} | Tee-Object -FilePath "$logDir/residency.log"
    if(!$lines.Count -or $lines[0] -notmatch 'residency native sectors=([1-9]\d*) visuals=0 vb=0 ib=0 shaders=0 details=0'){
        throw "D3D11 level resources were allocated during native startup. See $($logs[0].Name)"
    }
    $sectors=$Matches[1]
    $skins=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE skin (materials|buffers) ' | ForEach-Object Line)
    $skins | Tee-Object -FilePath "$logDir/residency.log" -Append
    $phase=if($restore){'native'}else{'end'}
    if(!($skins -match "buffers $phase deferred=[1-9]\d* restored=0 reused=0") -or
       !($skins -match "materials $phase pending=[1-9]\d*")){
        throw 'Missing deferred skin data or premature D3D11 skin restoration'
    }
    if($restore){
        if(@($skins -match 'materials restored=[1-9]\d*').Count -ne 1 -or
           !($skins -match 'buffers end deferred=[1-9]\d* restored=[1-9]\d*')){
            throw 'Expected a single shader restoration and at least one visible compatibility skin'
        }
    }elseif($skins -match '(materials restored=|buffers .* restored=[1-9])'){
        throw 'Unexpected skin restoration on the native path'
    }
    if(!$restore){
        if($lines.Count -ne 1){throw 'Unexpected D3D11 geometry on the native path'}
        return
    }
    if($lines[-1] -notmatch "residency restored sectors=$sectors visuals=[1-9]\d* vb=([1-9]\d*) ib=([1-9]\d*) shaders=[1-9]\d* details=1"){
        throw "Compatibility resources were not restored. See $($logs[0].Name)"
    }
    $vb=[int]$Matches[1]
    $ib=[int]$Matches[2]
    if(@($lines -match '\[Loading VB\]').Count -ne $vb -or @($lines -match '\[Loading IB\]').Count -ne $ib -or $lines.Count -ne (2+$vb+$ib)){
        throw 'Unexpected buffer count or repeated restoration'
    }
}
function Invoke-GreNativeStage([string]$stage,[string]$arguments){
    $since=[datetime]::UtcNow
    $log="$logDir/$stage.log"
    [IO.File]::WriteAllText($log,'')
    # Keep user:// output from the screenshot check in this run's isolated lab.
    $appDataBefore=$env:APPDATA
    try{
        if($stage -eq 'native-world'){$env:APPDATA="$lab/.godot/user-data"}
        $p=Start-Process -FilePath $Exe -WorkingDirectory $work -PassThru -WindowStyle Hidden -ArgumentList ('--audio-driver Dummy --log-file "'+$log+'" '+$arguments)
    }finally{$env:APPDATA=$appDataBefore}
    if(!$p.WaitForExit(150000)){$p.Kill($true);$p.WaitForExit();throw "Timeout in $stage"}
    if($p.ExitCode -or !(Test-Path $log) -or (Select-String -LiteralPath $log -Pattern 'ERROR:')){
        throw "Failed $stage. See $log"
    }
    if($stage -in 'shared-skin','native-world','mip-turn','readback'){Confirm-GreLevelResidency $since ($stage -eq 'native-world')}
}
Invoke-GreNativeStage 'import' '--headless --import'
if($Readback){
    Invoke-GreNativeStage 'readback' ('--headless --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'" readback')
    if(!(Select-String -LiteralPath "$logDir/readback.log" -Pattern 'NATIVE FRAME RESULT true')){throw 'Offscreen Frame12 failed'}
    Get-Content -LiteralPath "$logDir/readback.log" -Tail 7
    return
}
$driver=if($Compatibility){'--rendering-method gl_compatibility'}else{'--rendering-method forward_plus --rendering-driver d3d12'}
if($GeometryOnly){
    if($Skeleton){
        Invoke-GreNativeStage 'template' ('--headless --script "'+$root+'/tools/godot-mcp/gre-skeleton-graph.gd"')
    }
    if($LifeGraph){
        Invoke-GreNativeStage 'template' ('--headless --script "'+$root+'/tools/godot-mcp/gre-life-graph-build.gd"')
    }
    if($ExportGeometry){
        Invoke-GreNativeStage 'export' ('--headless --export-release GRE "'+$release+'/Native.exe"')
        if((Test-Path "$release/GammaXR") -or (Get-ChildItem -LiteralPath $release -Filter 'xr*.dll' -Recurse)){
            throw "Legacy runtime present in standalone GRE geometry export"
        }
        $Exe="$release/Native.exe"
        $work=$release
    }
    if($AtlasLayout){
        $layoutFile=(Resolve-Path -LiteralPath $AtlasLayout).Path
        $dbLayout=if($ArchiveRoot -and $ArchiveLayout){(Resolve-Path -LiteralPath $ArchiveLayout).Path}else{$layoutFile}
        $levels=(Resolve-Path -LiteralPath $StaticLevel).Path
        $db=if($ArchiveRoot){(Resolve-Path -LiteralPath $ArchiveRoot).Path}else{'-'}
        $stage=if($ExportGeometry){'atlas-player'}else{'atlas'}
        Invoke-GreNativeStage $stage ('--headless --max-fps 120 --quit-after 5400 -- "'+$levels+'" "'+$layoutFile+'" "'+$db+'" "'+$dbLayout+'"')
        Get-Content -LiteralPath "$logDir/$stage.log" -Tail 17
        $expected="XR LEVELS OK standalone "+([bool]$ExportGeometry).ToString().ToLowerInvariant()
        if(!(Select-String -LiteralPath "$logDir/$stage.log" -SimpleMatch $expected)){throw 'Atlas checks failed'}
        return
    }
    if($Skeleton){
        $db=(Resolve-Path -LiteralPath $ArchiveRoot).Path
        Invoke-GreNativeStage 'skeleton' ($driver+' --resolution 640x360 --fixed-fps 60 -- "'+$db+'" "'+$lab+'/actor.scn"')
        if(!(Select-String -LiteralPath "$logDir/skeleton.log" -Pattern 'GRE SKELETON true')){throw 'Skeleton playback failed'}
        Get-Content -LiteralPath "$logDir/skeleton.log" -Tail 9
        return
    }
    if($LifeGraph){
        $db=(Resolve-Path -LiteralPath $ArchiveRoot).Path
        Invoke-GreNativeStage 'routes' ('--headless --fixed-fps 60 --quit-after 2400 -- "'+$db+'"')
        if(!(Select-String -LiteralPath "$logDir/routes.log" -Pattern 'GRE LIFE true')){throw 'Life graph test failed'}
        Get-Content -LiteralPath "$logDir/routes.log" -Tail 7
        return
    }
    if($checkLevel){
        $level=if($StaticLevel){(Resolve-Path -LiteralPath $StaticLevel).Path}else{'-'}
        if(!$Textures -and $StaticLevel){$Textures=Join-Path (Split-Path (Split-Path $level)) 'textures'}
        $images=if($Textures){(Resolve-Path -LiteralPath $Textures).Path}else{'-'}
        $db=if($ArchiveRoot){(Resolve-Path -LiteralPath $ArchiveRoot).Path}else{'-'}
        if(!$ArchiveLevel){$ArchiveLevel='-'}
        Invoke-GreNativeStage 'level' ($driver+' --resolution 1280x720 --max-fps 60 -- "'+$level+'" "'+$images+'" "'+$lab+'" "'+$db+'" "'+$ArchiveLevel+'"')
        if(!(Select-String -LiteralPath "$logDir/level.log" -Pattern 'NATIVE LEVEL true')){throw 'Native level failed'}
        Get-Content -LiteralPath "$logDir/level.log" -Tail 7
        return
    }
    Invoke-GreNativeStage 'geometry' ($driver+' --resolution 640x360 --max-fps 60')
    if(!(Select-String -LiteralPath "$logDir/geometry.log" -Pattern 'NATIVE GEOMETRY true')){throw 'Native geometry test failed'}
    Get-Content -LiteralPath "$logDir/geometry.log" -Tail 10
    return
}
if($MipTurn){
    Invoke-GreNativeStage 'mip-turn' ($driver+' --resolution 1280x720 --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'" mip-turn')
    Get-Content -LiteralPath "$logDir/mips.log"
    Select-String -LiteralPath "$logDir/mip-turn.log" -SimpleMatch 'MIP TURN ' | ForEach-Object Line
    return
}
if($SharedSkin){
    Invoke-GreNativeStage 'shared-skin' ($driver+' --resolution 1280x720 --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'" shared-skin')
    if(!(Select-String -LiteralPath "$logDir/shared-skin.log" -Pattern 'NATIVE FRAME RESULT true')){throw 'Shared skinned scene failed'}
    Get-Content -LiteralPath "$logDir/shared-skin.log" -Tail 9
    return
}
Invoke-GreNativeStage 'native-world' ($driver+' --resolution 1280x720 --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'"')
$log="$logDir/native-world.log"
if(!(Select-String -LiteralPath $log -Pattern 'NATIVE FRAME RESULT true')){throw 'Native frame did not complete'}
if(!$Compatibility -and (!(Select-String -LiteralPath $log -Pattern 'WINDOW DRIVER d3d12') -or !(Select-String -LiteralPath $log -Pattern 'FP16 TEST READBACK'))){throw 'Missing D3D12 presentation or FP16 readback'}
Get-Content -LiteralPath $log -Tail 16
}
