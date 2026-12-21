#requires -Version 7.0
param([string]$Exe, [string]$Filesystem, [switch]$Cycle, [switch]$RegistryScale, [switch]$Travel, [switch]$RunPlayer, [switch]$SpawnResume, [switch]$Ladder,[switch]$Water,[switch]$Grip,[switch]$Guides,[switch]$Phantoms, [switch]$NpcBudget, [switch]$NpcDeath, [ValidatePattern('^[A-Za-z0-9_]+(,[A-Za-z0-9_]+)*$')][string]$Mutants)
if(@($Water,$Ladder,$Grip,$Guides,$Phantoms).Where({$_}).Count -gt 1){throw 'Choose only one scenario'}
if(($Ladder -or $Water -or $Grip -or $Guides -or $Phantoms) -and ($SpawnResume -or $Travel -or $RegistryScale -or $Cycle -or $Mutants -or $NpcDeath -or $NpcBudget)){throw 'Choose only one world scenario'}
if($RunPlayer -and !$Cycle -and !$RegistryScale -and !$Travel -and !$SpawnResume -and !$NpcBudget -and !$Ladder -and !$Water -and !$Grip -and !$Guides -and !$Phantoms){throw "RunPlayer requires Cycle, RegistryScale, Travel, SpawnResume, Ladder, Water, Grip, Guides, Phantoms or NpcBudget"}
if($Travel -and ($RegistryScale -or $Cycle -or $Mutants -or $NpcDeath -or $NpcBudget -or $SpawnResume)){throw "Choose only Travel"}
if($RegistryScale -and ($Cycle -or $Mutants -or $NpcDeath -or $NpcBudget -or $SpawnResume)){throw "Choose only RegistryScale"}
if($Cycle -and ($Mutants -or $NpcDeath -or $NpcBudget -or $SpawnResume)){throw "Choose only Cycle"}
if($Mutants -and ($NpcDeath -or $NpcBudget)){throw 'Select a single world scenario'}
if($NpcDeath -or $Mutants){$NpcBudget=$true}
if($SpawnResume -and $NpcBudget){throw 'Select a single world scenario'}
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!$Filesystem){$Filesystem="$root/.build/gre-cop/fsgame.ltx"}
$Filesystem=(Resolve-Path -LiteralPath $Filesystem).Path
. "$PSScriptRoot/gre-test-workspace.ps1"
Invoke-GreTestWorkspace unified {
param($lab,$logDir)
Write-Host $logDir
$null=New-Item -ItemType Directory -Path "$lab/addons/gamma_core" -Force
"config_version=5`n[physics]`n3d/physics_engine=`"Jolt Physics`"`njolt_physics_3d/queries/enable_ray_cast_face_index=true"|Set-Content "$lab/project.godot"
Copy-Item "$root/sdk/addons/gamma_core/*" "$lab/addons/gamma_core" -Recurse -Force
Copy-Item -LiteralPath "$root/tools/godot-mcp/step-test.gd" -Destination $lab
if($RegistryScale -or $Travel -or $Water -or $Grip -or $Guides -or $Phantoms){
    & "$PSScriptRoot/install-gre-orchestrator.ps1" -Target $lab
    $graph=if($Guides){'twist-test.torch'}elseif($Phantoms){'phantoms-test.torch'}elseif($Grip){'grip-test.torch'}elseif($Water){'swim-test.torch'}elseif($Travel){'travel-test.torch'}else{'task-target-test.torch'}
    Copy-Item -LiteralPath "$root/tools/godot-mcp/$graph" -Destination $lab
    if($Phantoms){Copy-Item -LiteralPath "$root/tools/godot-mcp/poltergeist-test.torch" -Destination $lab}
    if($Travel){Copy-Item -LiteralPath "$root/tools/godot-mcp/gre-travel-region.tscn","$root/tools/godot-mcp/drive-hinge-test.torch","$root/tools/godot-mcp/lamp-test.torch" -Destination $lab}
    if($Guides){Copy-Item -LiteralPath "$root/tools/godot-mcp/drive-hinge-test.torch","$root/tools/godot-mcp/lamp-test.torch","$root/tools/godot-mcp/parked-guide-test.torch","$root/tools/godot-mcp/fracture-test.torch","$root/tools/godot-mcp/bone-break-test.torch" -Destination $lab}
    if($Water){Copy-Item -LiteralPath "$root/tools/godot-mcp/buoyancy-test.torch","$root/tools/godot-mcp/hazard-test.torch" -Destination $lab}
}
$scenario=if($Guides){'gre-guides-test.gd'}elseif($Phantoms){'gre-phantoms-test.gd'}elseif($Grip){'gre-grip-test.gd'}elseif($Water){'gre-water-test.gd'}elseif($Ladder){'gre-ladder-test.gd'}elseif($Travel){'gre-travel-test.gd'}elseif($RegistryScale){'gre-registry-scale-test.gd'}elseif($Cycle){'gre-cycle-test.gd'}elseif($NpcBudget){'gre-npc-budget-test.gd'}elseif($SpawnResume){'gre-spawn-resume-test.gd'}else{'gre-world-r4-test.gd'}
Copy-Item -LiteralPath "$root/tools/godot-mcp/$scenario" -Destination "$lab/test.gd"
function Invoke-GreLab([string]$label,[string]$options){
    $log="$logDir/$label.log"
    [IO.File]::WriteAllText($log, "")
    $p=Start-Process -FilePath $Exe -WorkingDirectory $lab -WindowStyle Hidden -PassThru -ArgumentList ('--audio-driver Dummy --log-file "'+$log+'" --headless --max-fps 60 '+$options)
    if(!$p.WaitForExit(160000)){$p.Kill($true);$p.WaitForExit();throw 'Timeout'}
    Get-Content $log -Tail 15
    Write-Host "Exit $($p.ExitCode)"
    $expected=if($Guides){'GUIDES true standalone false'}elseif($Phantoms){'PHANTOMS true standalone false'}elseif($Grip){'GRIP true standalone false'}elseif($Water){'WATER true standalone false'}elseif($Ladder){'LADDER true standalone false'}elseif($Travel){'TRAVEL true'}elseif($RegistryScale){'REGISTRY SCALE true'}elseif($Cycle){'WORLD CYCLE true'}elseif($Mutants){'MUTANTS true'}elseif($NpcDeath){'NPC DEATH true'}elseif($NpcBudget){'NPC BUDGET true'}elseif($SpawnResume){'SPAWN RESUME true standalone false'}else{'LIVE WORLD true'}
    if($p.ExitCode -or (Select-String -Path $log -Pattern 'ERROR:') -or
        ($label -eq 'world-live' -and !(Select-String -Path $log -Pattern $expected))){throw "$label failed $($p.ExitCode)"}
}
Invoke-GreLab 'import' '--import'
$mode=if($Mutants){" mutants $Mutants"}elseif($NpcDeath){' death'}else{''}
if($Cycle -or $RegistryScale -or $Travel -or $SpawnResume -or $NpcBudget -or $Ladder -or $Water -or $Grip -or $Guides -or $Phantoms){
    @"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://test.gd" id="1"]
[node name="Registry" type="Node"]
script = ExtResource("1")
"@|Set-Content "$lab/registry.tscn" -Encoding utf8
    $since=[datetime]::UtcNow
    Invoke-GreLab 'world-live' ('res://registry.tscn -- "'+$Filesystem+'"'+$mode)
    if($Guides){Confirm-GreParticleRetirement $Filesystem $since}
    if($Travel){Confirm-GreSimulation $Filesystem $since "$logDir/simulation.log"}
    if($RunPlayer){& "$PSScriptRoot/check-gre-player.ps1" -Exe $Exe -Lab $lab -Cycle:$Cycle -RegistryScale:$RegistryScale -Travel:$Travel -SpawnResume:$SpawnResume -NpcBudget:$NpcBudget -Ladder:$Ladder -Water:$Water -Grip:$Grip -Guides:$Guides -Phantoms:$Phantoms -Filesystem $Filesystem}
}else{
    Invoke-GreLab 'world-live' ('--script res://test.gd -- "'+$Filesystem+'"'+$mode)
}
}
