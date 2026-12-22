#requires -Version 7.0
[CmdletBinding()]
param([switch]$CookAndPlay,[switch]$Prefab,[switch]$Text,[switch]$Weather,[switch]$Graph)
if ($Graph -and ($Text -or $CookAndPlay -or $Weather -or $Prefab)) { throw 'Choose a single integration check' }
if (($Prefab -and $CookAndPlay) -or ($Text -and ($Prefab -or $CookAndPlay))) {throw 'Choose a single integration check'}
$ErrorActionPreference='Stop'
. "$PSScriptRoot/gre-test-workspace.ps1"

function Get-GreSectionHash([string]$Path,[uint32]$Section) {
    $inputFile=[IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        while ($inputFile.BaseStream.Position -lt $inputFile.BaseStream.Length) {
            $type=$inputFile.ReadUInt32()
            $size=$inputFile.ReadUInt32()
            if ($size -gt $inputFile.BaseStream.Length-$inputFile.BaseStream.Position) { throw "Invalid chunk in $Path" }
            if ($type -eq $Section) {
                return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($inputFile.ReadBytes($size)))
            }
            $inputFile.BaseStream.Position+=$size
        }
        throw "Missing section $Section in $Path"
    } finally { $inputFile.Dispose() }
}

if ($Weather) {
    if ($CookAndPlay -or $Prefab -or $Text) {throw 'Choose a single integration check'}
    Invoke-GreTestWorkspace sdk {
        param($scratch,$logs)
        $old=$env:GRE_PRESET_CHECK
        try {
            $env:GRE_PRESET_CHECK=$scratch
            [IO.File]::WriteAllText("$scratch/invalid.grw",'GRW3')
            & "$PSScriptRoot/editor-project.ps1" -VerifyTabs 'levels\zaton\zaton_tree_9.object' -VerifyPlay -VerifyWeather -LoadStart -Capture
            $bytes=[IO.File]::ReadAllBytes("$scratch/storm.grw")
            if ($bytes.Length -ne 604 -or [BitConverter]::ToInt32($bytes,0) -ne 0x45575247 -or [BitConverter]::ToInt32($bytes,404) -ne 58 -or [BitConverter]::ToInt32($bytes,412) -ne 84 -or [BitConverter]::ToInt32($bytes,56) -ne 173 -or
                [BitConverter]::ToInt32($bytes,420) -ne 67 -or [BitConverter]::ToInt32($bytes,424) -ne 42 -or [BitConverter]::ToInt32($bytes,428) -ne 81 -or
                [BitConverter]::ToInt32($bytes,432) -ne 85 -or [BitConverter]::ToInt32($bytes,436) -ne 75 -or
                [BitConverter]::ToInt32($bytes,440) -ne 17 -or [BitConverter]::ToInt32($bytes,444) -ne 62 -or
                [BitConverter]::ToInt32($bytes,448) -ne 1 -or [BitConverter]::ToInt32($bytes,452) -ne 125 -or
                [BitConverter]::ToInt32($bytes,456) -ne 72 -or [BitConverter]::ToInt32($bytes,460) -ne 132 -or
                [BitConverter]::ToInt32($bytes,464) -ne 94 -or [BitConverter]::ToInt32($bytes,468) -ne 1 -or
                [BitConverter]::ToInt32($bytes,472) -ne 17 -or [BitConverter]::ToInt32($bytes,476) -ne 84 -or
                [BitConverter]::ToInt32($bytes,480) -ne 65 -or [BitConverter]::ToInt32($bytes,484) -ne 39 -or
                [BitConverter]::ToInt32($bytes,488) -ne 1 -or
                [BitConverter]::ToInt32($bytes,492) -ne 18 -or
                [BitConverter]::ToInt32($bytes,496) -ne 13 -or
                [BitConverter]::ToInt32($bytes,500) -ne 28 -or
                [BitConverter]::ToInt32($bytes,504) -ne 51 -or
                [BitConverter]::ToInt32($bytes,508) -ne 15 -or
                [BitConverter]::ToInt32($bytes,512) -ne 21 -or
                [BitConverter]::ToInt32($bytes,516) -ne 42 -or
                [BitConverter]::ToInt32($bytes,520) -ne 1 -or [BitConverter]::ToInt32($bytes,524) -ne 65 -or
                [BitConverter]::ToInt32($bytes,528) -ne 2 -or [BitConverter]::ToInt32($bytes,532) -ne 1 -or
                [BitConverter]::ToInt32($bytes,536) -ne 37 -or
                [BitConverter]::ToInt32($bytes,36) -ne 25 -or [BitConverter]::ToInt32($bytes,48) -ne 48 -or
                [BitConverter]::ToInt32($bytes,540) -ne 1 -or [BitConverter]::ToInt32($bytes,544) -ne 76 -or
                [BitConverter]::ToInt32($bytes,548) -ne 410 -or [BitConverter]::ToInt32($bytes,552) -ne 1650 -or
                [BitConverter]::ToInt32($bytes,556) -ne 1 -or [BitConverter]::ToInt32($bytes,560) -ne 83 -or
                [BitConverter]::ToInt32($bytes,564) -ne 27 -or [BitConverter]::ToInt32($bytes,568) -ne 35 -or
                [BitConverter]::ToInt32($bytes,572) -ne 65 -or [BitConverter]::ToInt32($bytes,576) -ne 3 -or
                [BitConverter]::ToInt32($bytes,580) -ne 113 -or [BitConverter]::ToInt32($bytes,584) -ne 96 -or
                [BitConverter]::ToInt32($bytes,588) -ne 1 -or [BitConverter]::ToInt32($bytes,592) -ne 65 -or
                [BitConverter]::ToInt32($bytes,596) -ne 82 -or [BitConverter]::ToInt32($bytes,600) -ne -40) {throw 'Unexpected GRWE export'}
        } finally { $env:GRE_PRESET_CHECK=$old }
    }
    return
}

# Import into a private directory. Never send the save test to an existing project.
Invoke-GreTestWorkspace sdk {
    param($scratch,$logs)
    $root=Join-Path $scratch 'project'
    $editor=Join-Path $PSScriptRoot 'editor-project.ps1'
    $opts=@{Project=$root; VerifyTabs='levels\zaton\zaton_tree_9.object'; LoadStart=$true; VerifyActor=$true}
    if ($CookAndPlay) {
        $opts.VerifyTabs='levels\zaton\zaton_tree_0.object'
        $cook=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-source/bin/GammaXR/GammaCook.exe")
        $forge=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/xrf-tools/target/release/xrf-cli.exe")
        $db=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-cop")
        $probe=@('378.883850','34.314880','-36.269924','2.5')
    }
    $old=$env:GRE_SAVE_CHECK
    try {
        & $editor -Project $root -Import zaton | Out-Host
        $spawn="$root/rawdata/levels/zaton/spawn.part"
        $originalSpawn=(Get-FileHash -LiteralPath $spawn).Hash
        $env:GRE_SAVE_CHECK=$root
        if ($Graph) {
            $snapshot=''
            foreach ($pass in 1,2) {
                & $editor -Project $root -VerifyTabs $opts.VerifyTabs -VerifyGraph -LoadStart:($pass -eq 2) -Capture | Out-Host
                $files=@(Get-ChildItem -LiteralPath "$root/rawdata/blueprints" -Filter '*.grbp'|Sort-Object Name)
                if ($files.Count -ne 2) {throw 'Unexpected graph count'}
                $hashes=($files |Get-FileHash).Hash
                if ($hashes[0] -eq $hashes[1]) {throw 'Duplicate graph'}
                if ($pass -eq 2 -and $snapshot -cne ($hashes -join '|')) {throw 'Graph changed on reopen'}
                $snapshot=$hashes -join '|'
                Move-Item -LiteralPath "$root/screenshots/GRE-blueprint.png" -Destination "$logs/GRE-blueprint.png" -Force
                if ($pass -eq 2) {
                    Move-Item -LiteralPath "$root/screenshots/GRE-step.png" -Destination "$logs/GRE-step.png" -Force
                }
                "Blueprint pass $pass - two native graph tabs"
            }
            $compiled="$root/gamedata/scripts/gre_blueprints.script"
            foreach ($key in 'CycleWeather','CycleRain','CycleFog','NightLight','ShaftMode','Shafts','ShaftLength','ShaftRadius','Occlusion','AoStrength','AoRadius','AoRange','SunContact','EyeAdaptation','Exposure','Bloom','Metering','BrightMs','DarkMs','ColorGrading','LutStrength','LutFirst','LutSecond','LutBlend','ParallaxMaps','ObjectSteps','ObjectRange','ObjectHeight','ObjectAO','TerrainSteps','TerrainRange','TerrainHeight','DetailTextures','DetailRange','DetailColor','DetailNormal','DetailGloss','WaterOptics','WaterWaves','WaterRefraction','WaterTurbidity','WaterReflection','SSRStrength','SSRResolution','SSRBlur','SSRHistory','PuddleRipples','ObjectGloss','ObjectDrops','ObjectRunoff') {
                if (!(Select-String -LiteralPath $compiled -SimpleMatch "level.gamma_set_surface('$key'," -Quiet)) {throw "Missing compiled $key"}
            }
            if (!(Select-String -LiteralPath $compiled -SimpleMatch 'level.set_weather("default_clear",false)' -Quiet)) {throw 'Missing compiled weather cycle'}
            $hash=(Get-FileHash -LiteralPath $compiled).Hash
            $source=$files[0].FullName
            $graphData=Get-Content -LiteralPath $source -Raw|ConvertFrom-Json
            # Replace the integer source of Advance time by the Boolean output.
            $graphData.edges[-1][0]=$graphData.edges[3][0]
            [IO.File]::WriteAllText($source,($graphData|ConvertTo-Json -Depth 10))
            & $editor -Project $root -VerifyTabs $opts.VerifyTabs -VerifyGraph -InvalidGraph | Out-Host
            if ((Get-FileHash -LiteralPath $compiled).Hash -cne $hash) {throw 'Invalid graph overwrote Lua output'}
            "Invalid connection blocked, compiled module unchanged"
            return
        }
        if ($Text) {
            $null=[IO.Directory]::CreateDirectory("$root/gamedata/scripts")
            $file="$root/gamedata/scripts/loadscreen.script"
            $source=[IO.File]::ReadAllText("$PSScriptRoot/../Advanced-X-Ray/Game/CallOfPripyat/gamedata/scripts/loadscreen.script")
            $source=$source.Replace("`r`n","`n")
            foreach ($format in 'windows-1251','utf-8') {
                $encoding=if ($format -eq 'utf-8') {[Text.UTF8Encoding]::new($true)} else {[Text.Encoding]::GetEncoding(1251)}
                $newline=if ($format -eq 'utf-8') {"`n"} else {"`r`n"}
                $expected=$source.Replace("`n",$newline)
                [IO.File]::WriteAllText($file,$expected,$encoding)
                foreach ($pass in 1,2) {
                    $capture=$format -eq 'utf-8' -and $pass -eq 1
                    & $editor -Project $root -VerifyTabs $opts.VerifyTabs -VerifyText -Capture:$capture | Out-Host
                    $expected="-- GRE$newline$expected"
                    [byte[]]$bytes=$encoding.GetPreamble()+$encoding.GetBytes($expected)
                    if (![Linq.Enumerable]::SequenceEqual[byte]($bytes,[IO.File]::ReadAllBytes($file))) {throw "Text roundtrip failed $format pass $pass"}
                    if ($capture) {Move-Item -LiteralPath "$root/screenshots/GRE-text.png" -Destination "$logs/GRE-text.png" -Force}
                    "Text pass $pass - $format exact bytes"
                }
            }
            return
        }
        $expect=@{}
        $pass=0
        foreach($write in $true,$true,$false) {
            if ($Prefab) {
                $opts.VerifyPrefab=@('create','update','reopen')[$pass]
                if ($pass -eq 1) {
                    foreach ($suffix in '.object','.object.xrf.json') {
                        Rename-Item -LiteralPath "$root/rawdata/objects/levels/zaton/zaton_tree_0$suffix" -NewName "swamp_tree$suffix" -ErrorAction Stop
                    }
                    Rename-Item -LiteralPath "$root/rawdata/groups/grove.group" -NewName 'bank.group' -ErrorAction Stop
                }
            }
            $result=& $editor @opts -VerifySave:$write
            if ($Prefab) {
                $part=Get-Content "$root/rawdata/levels/zaton/scene_object.part" -Raw
                if ([regex]::Matches($part,'(?m)^\s*reference_name\s*=\s*levels\\zaton\\wet_tree\s*$').Count -ne 2) {
                    $links=[regex]::Matches($part,'(?m)^\s*gamma_resource\s*=').Count
                    $trees=[regex]::Matches($part,'(?m)^\s*reference_name\s*=.*\\(zaton_tree_1|wet_tree)\s*$')
                    throw "Move during edit lost references pass $pass with $links IDs, found $($trees.Value)"
                }
                $links=[regex]::Matches($part,'(?im)^\s*gamma_resource\s*=\s*([0-9a-f-]{36})\s*$')
                if ($links.Count -ne 3695) {throw "Only $($links.Count) model IDs persisted"}
                $refs=foreach ($block in $part -split '(?m)^\[object_\d+\]') {
                    if ($block -match '(?m)^\s*reference_name\s*=\s*levels\\zaton\\(swamp_tree|zaton_tree_0|zaton_tree_9)\s*$') {
                        $model=$Matches[1]
                        if ($model -ne 'zaton_tree_9' -and (($model -eq 'swamp_tree') -ne ($pass -gt 0))) {throw "Stale reference $model"}
                        if ($block -notmatch '(?m)^\s*gamma_resource\s*=\s*([0-9a-f-]{36})\s*$') {throw 'Missing resource identity'}
                        "$($model -eq 'zaton_tree_9') $($Matches[1])"
                    }
                }
                if (@($refs -like 'False *').Count -ne 6 -or @($refs|Sort-Object -Unique).Count -ne 2) {throw 'Unexpected tree identities'}
                $snapshot=($refs|Sort-Object) -join '|'
                if (!$pass) { $models=$snapshot } elseif ($models -cne $snapshot) {throw 'Model IDs changed'}
                "Resource pass $pass - $($links.Count) placements, six renamed links and edited model"
                $ids=@(Select-String -LiteralPath $result.Log -Pattern '^GRE group file (\S+ (?:[0-9a-f-]{36} ){4})scale ' |
                    ForEach-Object {$_.Matches[0].Groups[1].Value})
                if ($pass -eq 1 -and !(Select-String -LiteralPath $result.Log -SimpleMatch 'GRE reimport: updated 2 of 2 group instances' -Quiet)) {
                    throw 'No group reimport on publication'
                }
                if ($pass -eq 1 -and !(Select-String -LiteralPath $result.Log -SimpleMatch 'GRE history: nested template refresh undo/redo verified' -Quiet)) {
                    throw 'Missing nested refresh undo/redo verification'
                }
                $parent=@(Select-String -LiteralPath $result.Log -Pattern '^GRE nested scene ([0-9a-f-]{36})' | ForEach-Object {$_.Matches[0].Groups[1].Value})
                if ($parent.Count -ne 1) {throw 'Expected one nested scene'}
                if (!$pass) { $outer=$parent[0] } elseif ($parent[0] -cne $outer) {throw 'Parent scene ID changed'}
                $groupPart=Get-Content "$root/rawdata/levels/zaton/group.part" -Raw
                if ([regex]::Matches($groupPart,'(?m)^\[object_\d+_ingroup_\d+_ingroup_\d+\]').Count -ne 4) {throw 'Nested leaves missing'}
                if ($ids.Count -ne 2) {throw "Expected two GRE instances on pass $pass"}
                if (!$pass) { $original=$ids -join '|' }
                elseif ($original -cne ($ids -join '|')) {throw "Instance IDs changed on pass $pass"}
                "Prefab pass $pass - $original"
                $pass++
            }
            if (Test-Path -LiteralPath "$root/rawdata/levels/zaton/detail_object.part") {
                throw 'Saving an untouched level created a new detail layer'
            }
            if ((Get-FileHash -LiteralPath $spawn).Hash -ne $originalSpawn) {throw 'Saving geometry changed the spawn packet format'}
            $found=@{}
            foreach($line in Get-Content -LiteralPath $result.Log) {
                if ($line -notmatch 'GRE reload (\w+)=(\S+) expected=(\S+)') { continue }
                $key,$value,$next=$Matches[1],$Matches[2],$Matches[3]
                if ($found.ContainsKey($key) -or $value -eq $next) { throw "Invalid edit for $key" }
                $found[$key]=$value
                if ($expect.ContainsKey($key) -and $expect[$key] -cne $value) {
                    throw "Expected $key=$($expect[$key]), got $value after reopening"
                }
                if ($write) { $expect[$key]=$next }
            }
            foreach ($key in 'model','compiler','effect','group','placement','friction','priority','speed') {
                if (!$found.ContainsKey($key)) { throw "Missing $key in pass save=$write" }
            }
            if ((Get-GreSectionHash "$root/gamedata/gamemtl.xr" 0x1003) -cne
                (Get-GreSectionHash "$root/source/gamedata/gamemtl.xr" 0x1003)) { throw 'Material pair data changed' }
            foreach($section in 0,1,3) {
                if ((Get-GreSectionHash "$root/gamedata/shaders.xr" $section) -cne
                    (Get-GreSectionHash "$root/source/gamedata/shaders.xr" $section)) { throw "Shader section $section changed" }
            }
            $found
        }
        if ($Prefab) {
            $forge=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/xrf-tools/target/release/xrf-cli.exe")
            & $forge level build "$root/rawdata/levels/zaton.level" --dest "$scratch/compiled/zaton" --textures "$root/gamedata/textures" --game-materials "$root/gamedata/gamemtl.xr" --sdk-impostor-atlas --report "$scratch/geometry.json"
            if ($LASTEXITCODE) {throw 'Could not export nested scene to build.prj'}
            $geometry=(Get-Content "$scratch/geometry.json" -Raw | ConvertFrom-Json).result.geometry
            if ($geometry.multiUseReferences -ne 3534 -or $geometry.impostors -ne 57 -or
                ($geometry.staticObjects+$geometry.otherObjects+$geometry.multiUseReferences) -ne 3699) {
                throw "Nested scene export mismatch $($geometry|ConvertTo-Json -Compress)"
            }
            "Nested export - $($geometry.multiUseReferences) instances including four leaves, $($geometry.impostors) LOD strips"
        }
        foreach ($file in 'particles.xr','shaders_xrlc.xr') {
            if ((Get-Item -LiteralPath "$root/gamedata/$file").Length -eq 0) { throw "Empty $file" }
        }
        if ($CookAndPlay) {
            if ($found.placement -notmatch '^zaton_tree_0_0000/[0-9a-f-]+/381\.38385$') {
                throw "Unexpected relocation $($found.placement)"
            }
            Push-Location -LiteralPath $root
            try {
                & $cook probe-source zaton $forge $db @probe
                if ($LASTEXITCODE) { throw 'Source collision mismatch' }
                & $cook build zaton $forge $db
                if ($LASTEXITCODE) { throw 'Native build failed' }
                & $cook probe zaton $forge $db @probe
                if ($LASTEXITCODE) { throw 'Moved collision mismatch' }
            } finally { Pop-Location }
            & $editor @opts -VerifyPlay
        }
        if (Get-ChildItem -LiteralPath "$root/rawdata" -Filter '*.~*' -File -Recurse) { throw 'Unexpected level backup' }
        if (Get-ChildItem -LiteralPath $root -Filter '*.writing' -File -Recurse) { throw 'Unpublished resource' }
    } finally {
        $env:GRE_SAVE_CHECK=$old
        if ($Graph -and (Test-Path -LiteralPath "$root/mfs_userdata/logs")) {
            Get-ChildItem -LiteralPath "$root/mfs_userdata/logs" -File -Filter 'xray_*.log' |
                Sort-Object LastWriteTime -Descending | Select-Object -First 1 |
                Copy-Item -Destination "$logs/graph-play.log" -Force
        }
        if (Test-Path -LiteralPath "$root/logs") {
            Get-ChildItem -LiteralPath "$root/logs" -File -Filter 'leveleditor*.log' |
                Sort-Object LastWriteTime -Descending | Select-Object -First 1 |
                Copy-Item -Destination "$logs/native-save.log" -Force
        }
    }
}
