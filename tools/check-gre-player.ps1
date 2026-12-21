#requires -Version 7.0
param([Parameter(Mandatory)][string]$Lab,[string]$Exe,[switch]$DXR,[switch]$NativeFrame,[switch]$Cycle,[switch]$RegistryScale,[switch]$Travel,[switch]$SpawnResume,[switch]$Ladder,[switch]$Water,[switch]$Grip,[switch]$Guides,[switch]$Phantoms,[switch]$NpcBudget,[string]$Filesystem,[switch]$Readback)
if($Readback -and !$NativeFrame){throw 'Readback requires -NativeFrame'}
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!$Filesystem){$Filesystem="$root/.build/gre-cop/fsgame.ltx"}
$isolated=$Cycle -or $RegistryScale -or $Travel -or $SpawnResume -or $NpcBudget -or $Ladder -or $Water -or $Grip -or $Guides -or $Phantoms
if(@($Water,$Ladder,$Grip,$Guides,$Phantoms).Where({$_}).Count -gt 1){throw 'Choose only one scenario'}
if(($Ladder -or $Water -or $Grip -or $Guides -or $Phantoms) -and ($Travel -or $RegistryScale -or $SpawnResume -or $NpcBudget)){throw 'Choose one scenario'}
if($NpcBudget -and ($Travel -or $RegistryScale -or $SpawnResume)){throw 'Choose one scenario'}
if($SpawnResume -and ($Travel -or $RegistryScale)){throw 'Choose one scenario'}
if($Travel -and $RegistryScale){throw 'Choose one scenario'}
if($Cycle -and ($Travel -or $RegistryScale -or $SpawnResume -or $NpcBudget -or $Ladder -or $Water -or $Grip -or $Guides -or $Phantoms)){throw 'Choose only Cycle'}
if($isolated -and ($DXR -or $NativeFrame)){throw 'World tests run headless'}
if(!$isolated -and !(Test-Path "$Lab/author.tscn")){throw 'Expected the isolated project produced by check-gre-blueprints.ps1'}
. "$PSScriptRoot/gre-test-workspace.ps1"
Invoke-GreTestWorkspace player {
param($folder,$logDir)
$src="$folder/source"
$dest="$folder/release"
Write-Host $logDir
$null=New-Item -ItemType Directory -Path "$src/addons",$dest -Force
# Use the same scripts and resource UIDs as the project that authored the graphs.
Copy-Item -LiteralPath "$Lab/addons/gamma_core" -Destination "$src/addons" -Recurse
if($isolated){
    $graph=if($Guides){'twist-test.torch'}elseif($Phantoms){'phantoms-test.torch'}elseif($Grip){'grip-test.torch'}elseif($Water){'swim-test.torch'}elseif($Travel){'travel-test.torch'}else{'task-target-test.torch'}
    if($Travel -or $RegistryScale -or $Water -or $Grip -or $Guides -or $Phantoms){Copy-Item -LiteralPath "$Lab/$graph" -Destination $src}
    if($Phantoms){Copy-Item -LiteralPath "$Lab/poltergeist-test.torch" -Destination $src}
    if($Travel){Copy-Item -LiteralPath "$Lab/gre-travel-region.tscn","$Lab/drive-hinge-test.torch","$Lab/lamp-test.torch" -Destination $src}
    if($Guides){Copy-Item -LiteralPath "$Lab/drive-hinge-test.torch","$Lab/lamp-test.torch","$Lab/parked-guide-test.torch","$Lab/fracture-test.torch","$Lab/bone-break-test.torch" -Destination $src}
    if($Water){Copy-Item -LiteralPath "$Lab/buoyancy-test.torch","$Lab/hazard-test.torch" -Destination $src}
    if($Cycle -or $NpcBudget -or $Grip){Copy-Item -LiteralPath "$Lab/step-test.gd" -Destination $src}
    Copy-Item -LiteralPath "$Lab/test.gd" -Destination "$src/player.gd"
    $variant=""
}else{
Copy-Item -LiteralPath "$root/tools/godot-mcp/shared-frame-test.gd","$root/tools/godot-mcp/streaming-graph-test.gd" -Destination $src
Copy-Item -LiteralPath "$root/sdk/branding" -Destination $src -Recurse
Copy-Item "$Lab/attempt_*.torch","$Lab/author.tscn" -Destination $src
# Exercise the exported visual nodes. Change only the isolated copy.
$variant=''
if($DXR -or $NativeFrame){
    $graph=@(Get-ChildItem -Path "$src/attempt_*_gamma_optics.torch")
    if($graph.Count -ne 1){throw 'Expected a single Gamma Optics graph'}
    $text=[IO.File]::ReadAllText($graph[0].FullName)
    $pins=@('dx12','shadows','mirrors','bounce','fog','two_bounces')
    if($NativeFrame){$pins+=@('enabled','request_hdr')}
    foreach($pin in $pins){
        $pattern='("pin_name":\s*&"'+$pin+'"[^{}]*?"dv":\s*)false'
        if([regex]::Matches($text,$pattern).Count -ne 1){throw "Missing disabled Gamma Optics pin $pin"}
        $text=$text -replace $pattern,'$1true'
    }
    [IO.File]::WriteAllText($graph[0].FullName,$text)
    $variant=if($Readback){' dxr native readback'}elseif($NativeFrame){' dxr native'}else{' dxr'}
}
Copy-Item -LiteralPath "$root/tools/godot-mcp/step-test.gd","$root/tools/godot-mcp/step-test.torch","$root/tools/godot-mcp/impact-test.torch","$root/tools/godot-mcp/guide-test.torch","$root/tools/godot-mcp/cover-test.torch","$root/tools/godot-mcp/grade-test.torch","$root/tools/godot-mcp/frame-test.torch","$root/tools/godot-mcp/relocate-test.torch","$root/tools/godot-mcp/leap-test.torch","$root/tools/godot-mcp/impulse-test.torch","$root/tools/godot-mcp/rig-impulse-test.torch","$root/tools/godot-mcp/rig-hit-test.torch","$root/tools/godot-mcp/prop-hit-test.torch","$root/tools/godot-mcp/drive-hinge-test.torch","$root/tools/godot-mcp/stance-test.torch","$root/tools/godot-mcp/floor-test.torch","$root/tools/godot-mcp/gravity-test.torch","$root/tools/godot-mcp/release-test.torch" -Destination $src
Copy-Item -LiteralPath "$root/tools/godot-mcp/blueprint-player-test.gd" -Destination "$src/player.gd"
}
@"
config_version=5
[editor]
import/use_multiple_threads=false
[physics]
3d/physics_engine="Jolt Physics"
jolt_physics_3d/queries/enable_ray_cast_face_index=true
[application]
config/name="GRE Player Lab"
run/main_scene="res://player.tscn"
[editor_plugins]
enabled=PackedStringArray("res://addons/gamma_core/plugin.cfg")
[rendering]
renderer/rendering_method="gl_compatibility"
"@|Set-Content "$src/project.godot" -Encoding utf8
& "$PSScriptRoot/install-godot-addons.ps1" -Target $src
& "$PSScriptRoot/install-gre-orchestrator.ps1" -Target $src
@"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://player.gd" id="1"]
[node name="Test" type="Node"]
script = ExtResource("1")
"@|Set-Content "$src/player.tscn" -Encoding utf8
@"
[preset.0]
name="GRE"
platform="Windows Desktop"
export_filter="all_resources"
include_filter="*.torch"
exclude_filter="addons/phantom_camera/examples/*"
export_path="../release/Launch.exe"
[preset.0.options]
binary_format/architecture="x86_64"
application/modify_resources=false
debug/export_console_wrapper=0
gamma_ray/include_r4=true
"@|Set-Content "$src/export_presets.cfg" -Encoding utf8
function Run-GrePlayerStep([string]$file,[string]$name,[string]$options,[string]$cwd){
    $log="$logDir/$name.log"
    [IO.File]::WriteAllText($log, "")
    $mode=if($NativeFrame -and !$Readback -and $name -eq 'run'){'--rendering-method forward_plus --rendering-driver d3d12 --resolution 1280x720'}else{'--headless'}
    $extra=@{}
    if($NativeFrame -and $DXR -and $name -eq 'run'){
        $extra.Environment=@{GRE_AUDIT_DXR='1'}
    }
    $p=Start-Process @extra -FilePath $file -PassThru -WindowStyle Hidden -WorkingDirectory $cwd -ArgumentList "$mode --audio-driver Dummy --log-file `"$log`" $options"
    $elapsed=[Diagnostics.Stopwatch]::StartNew()
    [long]$peak=0
    while(!$p.WaitForExit(250)){
        if($elapsed.ElapsedMilliseconds -ge 120000){$p.Kill($true);$p.WaitForExit();throw "$name timeout"}
        $p.Refresh()
        if(!$p.HasExited){$peak=[Math]::Max($peak,$p.WorkingSet64)}
    }
    if($name -eq 'run'){"Sampled peak working set $peak bytes" | Set-Content -LiteralPath "$logDir/memory.log"}
    if($p.ExitCode -or !(Test-Path $log) -or (Select-String -LiteralPath $log -Pattern 'ERROR:')){throw "Failed $name. See $log"}
}
Run-GrePlayerStep $Exe 'import' '--import' $src
Run-GrePlayerStep $Exe 'export' '--export-release GRE' $src
foreach($file in 'Launch.exe','Launch.pck','GammaXR/GammaXR.dll','orchestrator.windows.64.release.dll'){
    if(!(Test-Path "$dest/$file")){throw "Missing $file"}
}
if(Test-Path -LiteralPath "$dest/GammaXR/d3dx11_43.dll"){throw 'Export still ships D3DX11'}
if((Test-Path "$dest/GammaXR/local.txt") -or (Test-Path "$dest/orchestrator.windows.64.editor.dll")){throw 'Leaked local or editor files'}
$since=[datetime]::UtcNow
Run-GrePlayerStep "$dest/Launch.exe" 'run' "--max-fps 60 -- `"$Filesystem`"$variant" $dest
if($Cycle){
    foreach($line in 'WORLD CYCLE true standalone true','REGION TURNS 16 persistent ','REGION BUDGET '){
        if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch $line)){throw "Exported cycle missing $line"}
    }
    Get-Content -LiteralPath "$logDir/run.log" -Tail 10
    return
}
if($Guides){
    Confirm-GreParticleRetirement $Filesystem $since
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "GUIDES true standalone true")){throw "Exported guides failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 8
    return
}
if($Phantoms){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "PHANTOMS true standalone true")){throw "Exported phantoms failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 10
    return
}
if($Grip){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "GRIP true standalone true")){throw "Exported grip failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 9
    return
}
if($Water){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "WATER true standalone true")){throw "Exported water failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 9
    return
}
if($Ladder){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "LADDER true standalone true")){throw "Exported ladder failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 9
    return
}
if($NpcBudget){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "NPC BUDGET true standalone true")){throw "Exported NPC budget failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 9
    return
}
if($SpawnResume){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "SPAWN RESUME true standalone true")){throw "Exported spawn recovery failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 5
    return
}
if($Travel){
    Confirm-GreSimulation $Filesystem $since "$logDir/player-simulation.log"
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "TRAVEL true standalone true")){throw "Exported travel verification failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 6
    return
}
if($RegistryScale){
    if(!(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch "REGISTRY SCALE true standalone true")){throw "Exported registry verification failed"}
    Get-Content -LiteralPath "$logDir/run.log" -Tail 4
    return
}
if(!(Select-String -LiteralPath "$logDir/run.log" -Pattern 'GRE PLAYER OK')){throw 'Graph did not finish'}
$logs=@(Get-ChildItem -LiteralPath "$root/.build/gre-cop/mfs_userdata/logs" -File -Filter "xray_*.log" |
    Where-Object {$_.LastWriteTimeUtc -ge $since})
if($logs.Count -ne 1){throw "Expected a single fresh gameplay log"}
if($NativeFrame -and $DXR){
    # Inline ray queries execute inside draws. The legacy dispatch count
    # cannot prove that any shadow, reflection, bounce or fog ray ran.
    $lines=@(Select-String -LiteralPath $logs[0].FullName -SimpleMatch 'GRE inline DXR frame=' | ForEach-Object Line)
    if(!$lines.Count){throw 'No completed inline DXR queries were reported by the GPU'}
    foreach($effect in 'shadow','reflection','bounce','second','fog'){
        $queries=0L
        $hits=0L
        foreach($line in $lines){
            if($line -notmatch (" "+$effect+"=(\d+)/(\d+)")){throw "Missing $effect counts in $line"}
            if([long]$Matches[2] -gt [long]$Matches[1]){throw "Invalid $effect counters in $line"}
            $queries+=[long]$Matches[1]
            $hits+=[long]$Matches[2]
        }
        Write-Host "Inline DXR $effect $queries queries, $hits hits"
        if(!$queries -or !$hits){throw "No GPU evidence for $effect on the DXR test route"}
    }
}
if($NativeFrame){
    Confirm-GreRasterDevice $logs[0].FullName $false
    if($Readback -and !(Select-String -LiteralPath $logs[0].FullName -SimpleMatch 'GRE Frame12: offscreen readback')){throw 'No offscreen device'}
    Confirm-GreBaseImages $logs[0].FullName "$logDir/player-base-images.log"
    $mips=@(Select-String -LiteralPath $logs[0].FullName -SimpleMatch 'GRE mip residency:' | ForEach-Object Line)
    $mips | Set-Content -LiteralPath "$logDir/player-mips.log"
    if(!($mips -match 'sources=[1-9]\d* uploads=[1-9]\d* .*highKiB=[1-9]') -or ($mips -match 'errors=[1-9]')){
        throw 'Missing native level texture uploads or failed background reads'
    }
    $residency=Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE native resources: deferred files=[1-9]\d* sky frames=[1-9]\d*'
    if(!$residency){throw 'Native texture and environment deferral missing'}
    $late=Select-String -LiteralPath $logs[0].FullName -Pattern 'Load Texture:.*\\(ui|map|sky|grad|wm)\\|GRE textures: compatibility batch restored'
    if($late){throw "Unexpected legacy surfaces on the native route: $($late[0].Line)"}
    $residency.Line|Set-Content -LiteralPath "$logDir/player-residency.log"
}
$physics=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE player: ' | ForEach-Object Line)
$physics | Set-Content -LiteralPath "$logDir/player-physics.log"
$cycles=@(Select-String -LiteralPath $logs[0].FullName -SimpleMatch 'GRE world: ' | ForEach-Object Line)
if($cycles.Count -ne 7 -or $cycles[0] -notmatch 'new game frame=' -or $cycles[1] -notmatch 'level released frame=' -or
    $cycles[2] -notmatch 'new game frame=' -or $cycles[3] -notmatch 'level released frame=' -or $cycles[4] -notmatch 'checkpoint frame=' -or
    $cycles[5] -notmatch 'level released frame=' -or $cycles[6] -notmatch 'checkpoint frame=' -or
    !(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch 'LIVE CHECKPOINT [47, 47] errors [] starts [] stops [1] menus [] retired true') -or
    !(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch 'REGION TURNS 16 persistent ') -or
    !(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch 'EXPORTED MENU RESTORE true') -or
    !(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch 'EXPORTED WORLD CYCLE true')){
    throw "Incomplete menu cycle $cycles"
}
# During the second world the region test moves the observer out and back
# twice. The player test also checks the matching pending/active transitions.
$expected=foreach($count in 1,3,1,1){
    'reserved direct spawn id=0'
    for($i=0;$i -lt $count;$i++){'acquired direct spawn id=0 legacy_body=0'}
    'shutdown legacy_body=0'
}
$actual=$physics -replace '^.*GRE player: ', ''
if(($actual -join '|') -cne ($expected -join '|') -or
   !(Select-String -LiteralPath "$logDir/run.log" -SimpleMatch 'EXPORTED PLAYER WINDOW ["park", "resume", "park", "resume"]')){
    throw 'Unexpected player ownership at startup or shutdown'
}
Get-Content "$logDir/run.log" -Tail 4
}
