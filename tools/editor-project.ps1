#requires -Version 7.0
[CmdletBinding()]
param([string]$Project="$PSScriptRoot/../.build/gre-sdk",
      [string]$GammaProfile,
      [string]$Resources="$PSScriptRoot/../.build/gre-cop/resources",
      [ValidatePattern('^[a-z0-9_-]{1,63}$')][string]$Initialize,
      [ValidatePattern('^[a-z][a-z0-9_-]{0,62}$')][string]$Import,
      [switch]$Open,[switch]$LoadStart,[switch]$VerifyActor,[switch]$VerifyPlay,[switch]$VerifyBuild,[switch]$VerifySave,[switch]$VerifyNative,[switch]$VerifyHierarchy,[switch]$VerifyText,[switch]$VerifyGraph,[switch]$InvalidGraph,[switch]$VerifyCommands,[switch]$VerifyWeather,[switch]$VerifyInspector,
      [ValidateSet('create','update','reopen')][string]$VerifyPrefab,
      [ValidatePattern('^[\w.-]+(?:[\\/][\w.-]+)*\.object$')][string]$VerifyTabs, [switch]$Capture)
$ErrorActionPreference='Stop'
if ($Import) {
    if ($Initialize -or $VerifyTabs) {throw '-Import initializes a new project and cannot verify an existing one'}
    if (!(Test-Path -LiteralPath $Project)) { $null=New-Item -ItemType Directory -Path $Project }
}
$projectDir=(Get-Item -LiteralPath $Project).FullName
$playFile=Join-Path $projectDir 'gre.play.ltx'
if(!$GammaProfile -and (Test-Path -LiteralPath $playFile -PathType Leaf)){
    $first=Get-Content -LiteralPath $playFile -TotalCount 1
    if($first -match '^;GRE GAMMA (.+)$'){$GammaProfile=$Matches[1]}
}
if($GammaProfile){
    . "$PSScriptRoot/gre-gamma-profile.ps1"
    $profileData=Get-GreGammaProfile $GammaProfile
    $play=New-GreGammaFileSystem $profileData $projectDir
}
$ix=(Get-Item -LiteralPath "$PSScriptRoot/../.build/ix").FullName
function Test-GreSdkRun([string]$Folder) {
    if (!$Folder) { return $false }
    $parent=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-check-sdk")
    $item=Get-Item -LiteralPath $Folder -Force
    return $item.Name -cmatch '^run-[0-9a-f]{12}$' -and $item.Parent.FullName -ceq $parent -and
        $item.FullName -ceq $Folder -and !($item.Attributes -band [IO.FileAttributes]::ReparsePoint)
}
if ($VerifyPrefab -and (!$VerifyTabs -or !$LoadStart -or $projectDir -cne $env:GRE_SAVE_CHECK -or
    [bool]$VerifySave -ne ($VerifyPrefab -ne 'reopen'))) {throw 'Prefab check requires a private save test'}
if ($VerifyInspector -and (!$VerifyTabs -or !$LoadStart -or $VerifySave -or $VerifyHierarchy -or $VerifyActor -or $VerifyPlay -or $VerifyBuild)) {throw 'Inspector check requires a standalone level test'}
if ($VerifyWeather -and (!$VerifyPlay -or !(Test-GreSdkRun $env:GRE_PRESET_CHECK))) {throw 'Weather check requires the SDK test workspace'}
if ($VerifyCommands -and (!$VerifyTabs -or $VerifyText -or $LoadStart -or $VerifyActor -or $VerifySave)) {throw 'Command check requires a standalone tab test'}
if ($InvalidGraph -and (!$VerifyGraph -or $LoadStart -or $Capture)) {throw 'Invalid graph check requires a private graph project'}
if ($VerifyGraph -and ($VerifyText -or $VerifyCommands -or $VerifyInspector)) { throw 'Choose one document check' }
if (($VerifyText -or $VerifyGraph) -and (!$VerifyTabs -or ($LoadStart -and !$VerifyGraph) -or $VerifyActor -or $VerifySave -or
    [IO.Path]::GetFileName($projectDir) -cne 'project' -or !(Test-GreSdkRun ([IO.Path]::GetDirectoryName($projectDir))) -or
    $projectDir -cne $env:GRE_SAVE_CHECK)) {throw 'Text check requires a private project'}
if ($VerifySave -and (!$VerifyTabs -or !$LoadStart -or $VerifyPlay -or $VerifyBuild -or
    [IO.Path]::GetFileName($projectDir) -cne 'project' -or !(Test-GreSdkRun ([IO.Path]::GetDirectoryName($projectDir))) -or
    $projectDir -cne $env:GRE_SAVE_CHECK)) {throw 'Save check requires an isolated, newly imported level'}
if ($VerifyHierarchy -and (!$VerifyTabs -or !$LoadStart -or $VerifySave)) {throw 'Hierarchy check requires a read-only level test'}
if ($VerifyNative -and !$VerifyPlay) {throw '-VerifyNative requires -VerifyPlay'}
if ($Open -and $VerifyTabs) {throw 'Choose either -Open or -VerifyTabs'}
if ($VerifyActor -and !$VerifyTabs) {throw '-VerifyActor requires -VerifyTabs'}
if ($Capture -and !$VerifyTabs) {throw '-Capture requires -VerifyTabs'}
if (($VerifyBuild -or $VerifyPlay) -and (!$VerifyTabs -or !$LoadStart)) {throw 'Build and Play checks require -VerifyTabs and -LoadStart'}
$runtime=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-source/bin/GammaXR")
$forge=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/xrf-tools/target/release")
$base=(Get-Item -LiteralPath "$PSScriptRoot/../Advanced-X-Ray/Game/CallOfPripyat").FullName
$marker=Join-Path $projectDir 'project.gamma.json'
$archives=(Get-Item -LiteralPath $Resources).FullName
$installation=Split-Path $archives
if ($Import) {
    if (Get-ChildItem -LiteralPath $projectDir -Force | Select-Object -First 1) {throw 'Import requires an empty project directory'}
    if ($projectDir -match '[^\x20-\x7e]|[|;]') {throw 'Unsupported IX project path'}
    Push-Location -LiteralPath $projectDir
    try {
        & "$runtime/GammaCook.exe" import $Import "$forge/xrf-cli.exe" $installation
        if ($LASTEXITCODE) {throw "Native import failed ($LASTEXITCODE)"}
    } finally { Pop-Location }
    $Initialize=$Import
}
if ($Initialize) {
    if(Test-Path -LiteralPath $marker){throw "Project already exists at $marker"}
    $regions=@(Get-ChildItem -LiteralPath "$projectDir/rawdata/levels" -File -Filter '*.level' |
        Sort-Object Name | ForEach-Object { $_.BaseName })
    if($regions -cnotcontains $Initialize -or @($regions | Where-Object {$_ -cnotmatch '^[a-z0-9_-]{1,63}$'}).Count) {throw 'Invalid region name or missing start level'}
    $metadata=[ordered]@{
        version=2
        id="p_$([Guid]::NewGuid().ToString('N'))"
        name=(Split-Path $projectDir -Leaf)
        tags=@()
        libraries=[ordered]@{objects='rawdata/objects';levels='rawdata/levels';game='gamedata'}
        regions=$regions
        start=$Initialize
    }
}
$game=Join-Path $projectDir 'gamedata'
$levels=Join-Path $installation 'levels'
$patches=Join-Path $installation 'patches'
foreach($required in "$levels/levels.db0","$ix/gamedata/configs/system.ltx","$ix/gamedata/shaders/editor","$ix/gamedata/textures/ed","$projectDir/rawdata/objects","$projectDir/rawdata/levels",$game,"$archives/resources.db0","$archives/configs.db"){
    if(!(Test-Path -LiteralPath $required)){throw "Missing editor input $required"}
}
# Derive IX filesystem aliases from the pinned SDK. All project outputs stay
# in the project, never under the runtime or the editor source tree.
$paths=@{
    game_data=$game
    game_levels="$projectDir\gamedata\levels"
    game_textures="$game\textures"
    game_config="$ix\gamedata\configs"
    game_scripts="$ix\gamedata\scripts"
    game_fonts="$ix\gamedata\fonts"
    game_shaders="$ix\gamedata\shaders"
    game_anims="$game\anims"
    game_sounds="$game\sounds"
    server_data_root="$projectDir\rawdata"
}
$lines=foreach($line in Get-Content -LiteralPath "$ix/fs.ltx"){
    if($line -match '^(\$([a-z_]+)\$\s*=\s*[^|]+\|[^|]+\|)\s*([^|]+)(\|[^|]*)?(.*)$' -and $paths.ContainsKey($Matches[2])){
        $path=$paths[$Matches[2]]
        if($path.IndexOfAny([char[]]"|;") -ge 0 -or $path -match '[^\x20-\x7e]'){throw "Unsupported IX mount path $path"}
        if($Matches[2] -eq 'game_data'){
            if($archives -match '[^\x20-\x7e]|[|;]'){throw "Unsupported archive mount path $archives"}
            '$gre_presets$ = false| false| '+$projectDir+'\import\||grw|Weather presets'
            '$gre_forge$ = false| false| '+$forge+'\|'
            '$gre_runtime$ = false| false| '+$runtime+'\'
            '$gre_editor_textures$ = true| false| '+$ix+'\gamedata\textures\'
            if(Test-Path -LiteralPath "$projectDir/source/gamedata/textures" -PathType Container){
                '$gre_source_textures$ = true| false| '+$projectDir+'\source\gamedata\textures\'
            }
            '$gre_level_archives$ = true| false| '+$levels+'\'
            '$gre_archives$ = true| false| '+$archives+'\'
            if(Test-Path -LiteralPath $patches -PathType Container){'$gre_patches$ = true| false| '+$patches+'\'}
        }
        "$($Matches[1]) $path\|$($Matches[5])"
    }else{$line}
}
if ($Initialize) {
    $json=$metadata | ConvertTo-Json -Depth 5
    $output=[IO.File]::Open($marker,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write)
    try {
        $bytes=[Text.Encoding]::UTF8.GetBytes($json)
        $output.Write($bytes,0,$bytes.Length)
    } finally { $output.Dispose() }
}
if(!(Test-Path -LiteralPath $marker -PathType Leaf)){throw 'Missing project.gamma.json. For an existing rawdata tree use -Initialize <start-level> once.'}
$dest=Join-Path $projectDir 'gre.generated.ltx'
$lines | Set-Content -LiteralPath $dest -Encoding ascii
# Play uses a separate AXR VFS rooted in the same project. Keep AXR's
# archive order. Loose game data overrides the shared engine base.
if(!$GammaProfile){
    $mounts=@{game_arch_mp='mp';arch_dir_levels='levels';arch_dir_resources='resources';arch_dir_localization='localization';arch_dir_patches='patches'}
    $play=foreach($row in Get-Content -LiteralPath "$base/fsgame.ltx") {
        if ($row -match '^(\$([a-z_]+)\$\s*=\s*[^|]+\|[^|]+\|)' -and $mounts.ContainsKey($Matches[2])) {
            $Matches[1]+' '+(Join-Path $installation $mounts[$Matches[2]])+'\|'
            continue
        }
        if ($row.StartsWith('$game_data$')) { '$gre_base$ = true| false| '+$base+'\gamedata\|' }
        $row
    }
}
$play | Set-Content -LiteralPath $playFile -Encoding ascii
$user=Join-Path $projectDir 'mfs_userdata'
$null=New-Item -ItemType Directory -Force -Path $user
if (!(Test-Path -LiteralPath "$user/gamma-gre.ltx")) {
    $settings=@('renderer renderer_r4','rs_fullscreen off','vid_mode 1280x720','rs_v_sync off','keypress_on_start 0','default_controls')
    if($GammaProfile){$settings+=@(Get-GreGammaViewCommands $profileData)}
    $settings | Set-Content -LiteralPath "$user/gamma-gre.ltx" -Encoding ascii
}
if(!$Open -and !$VerifyTabs){return Get-Item -LiteralPath $dest}
$exe=Get-Item -LiteralPath "$PSScriptRoot/../.build/ix-out/bin/RelWithDebInfo/GammaRayEditor.exe"
if($Open){
    return Start-Process -FilePath $exe.FullName -WorkingDirectory $projectDir -ArgumentList '-fsltx gre.generated.ltx -gamma-load-start' -PassThru
}
$objects=Join-Path $projectDir 'rawdata/objects'
$model=Get-Item -LiteralPath "$objects/$VerifyTabs"
if(!$model.FullName.StartsWith("$objects\",[StringComparison]::OrdinalIgnoreCase)){throw 'Object must be in the project'}
$hash=(Get-FileHash -LiteralPath $model.FullName).Hash
$captureFlag=''
if($Capture){
    $null=New-Item -ItemType Directory -Force -Path "$projectDir/screenshots"
    $captureFlag='-gamma-capture-tabs '
}
$frames=31
if ($VerifyInspector) { $captureFlag+='-gamma-verify-inspector '; $frames=17 }
if ($VerifyCommands) { $captureFlag+='-gamma-verify-commands '; $frames=13 }
if ($VerifyGraph) { $captureFlag+='-gamma-verify-graph '; $frames=16 }
if ($VerifyText) { $captureFlag+='-gamma-verify-text '; $frames=10 }
if ($InvalidGraph) { $captureFlag+='-gamma-invalid-graph '; $frames=3 }
if ($VerifySave) { $captureFlag+='-gamma-verify-save ' }
if ($VerifyPrefab) { $captureFlag+="-gamma-$VerifyPrefab-group " }
if ($VerifyHierarchy) { $captureFlag+='-gamma-verify-hierarchy ' }
if ($VerifyActor) {
    $captureFlag+='-gamma-verify-actor '
    $frames=40
}
if ($VerifyBuild) { $captureFlag+='-gamma-verify-build ' }
if ($VerifyWeather) { $captureFlag+='-gamma-verify-weather ' }
if ($VerifyPlay) { $captureFlag+='-gamma-verify-play ' }
if ($LoadStart) {
    $captureFlag+='-gamma-load-start '
    $initial=(Get-Content -LiteralPath $marker -Raw | ConvertFrom-Json).start
    if($initial -cnotmatch '^[a-z0-9_-]{1,63}$'){throw 'Invalid start level'}
    $part=Get-Item -LiteralPath "$projectDir/rawdata/levels/$initial/scene_object.part"
    $before=(Get-FileHash -LiteralPath $part.FullName).Hash
    $placements=(Select-String -LiteralPath $part.FullName -Pattern '^\s*objects_count\s*=\s*(\d+)' -List).Matches[0].Groups[1].Value
    foreach ($group in Get-ChildItem -LiteralPath $part.DirectoryName -Filter 'group.part*' -File) {
        if ($group.Name -notmatch '^group\.part\d*$') {continue}
        $placements=[int]$placements+@(Select-String -LiteralPath $group.FullName -Pattern '^\s*clsid\s*=\s*2\s*$').Count
    }
}
$start=Get-Date
$systemPath=$env:PATH
try {
    if ($VerifyNative) {
        $env:PATH="$env:SystemRoot\System32;$env:SystemRoot"
        $seen=@{}
        $unexpected=[Collections.Generic.HashSet[string]]::new()
    }
    $p=Start-Process -FilePath $exe.FullName -WorkingDirectory $projectDir -ArgumentList "-fsltx gre.generated.ltx ${captureFlag}-gamma-verify-tabs $VerifyTabs" -WindowStyle Hidden -PassThru
} finally { $env:PATH=$systemPath }
try {
    $editorId=$p.Id
    $limit=if($VerifyPlay -or ($VerifyGraph -and $LoadStart)){155000}elseif($LoadStart){90000}else{30000}
    if ($VerifyNative) {
        $clock=[Diagnostics.Stopwatch]::StartNew()
        while ($clock.ElapsedMilliseconds -lt $limit -and !$p.WaitForExit(400)) {
            # Only inspect this test's hidden editor and its own Play workers.
            $children=Get-Process -Name GammaPlayHost -ErrorAction SilentlyContinue
            foreach ($proc in @($p)+@($children)) {
                if (!$proc) {continue}
                try {
                    $proc.Refresh()
                    if ($proc.Id -ne $p.Id -and $proc.Parent.Id -ne $p.Id) {continue}
                    $modules=$proc.Modules
                    foreach ($module in $modules) {
                        $name=$module.ModuleName
                        if ($name -match 'godot|gdextension|orchestrator') { $null=$unexpected.Add($name) }
                        if ($name -notin 'xrECore.dll','GammaXR.dll','xrGame.dll','xrRender_R4.dll') {continue}
                        $expected=if ($proc.Id -eq $p.Id) {$exe.DirectoryName} else {$runtime}
                        if ($module.FileName -ne (Join-Path $expected $name)) { $null=$unexpected.Add($module.FileName) }
                        $seen["$($proc.Id)/$name"]=$true
                    }
                } catch {
                    if (!$proc.HasExited) {throw}
                } finally {
                    if ($proc.Id -ne $p.Id) { $proc.Dispose() }
                }
            }
        }
        $limit=[Math]::Max(0,$limit-[int]$clock.ElapsedMilliseconds)
    }
    if(!$p.WaitForExit($limit)){
        throw "Timeout during editor check. See $projectDir/logs"
    }
    if($p.ExitCode -ne 0){throw "Workspace check failed ($($p.ExitCode)). See GammaWorkspace.h"}
}finally{
    if (!$p.HasExited) {
        $p.Kill($true)
        if (!$p.WaitForExit(15000)) { throw 'Editor still holds the private project' }
    }
    $p.Dispose()
}
$log=Get-ChildItem -LiteralPath "$projectDir/logs" -Filter 'leveleditor*.log' -File |
    Where-Object LastWriteTime -ge $start | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($VerifyBuild -and $log) {
    $final=Select-String -LiteralPath $log.FullName -Pattern 'GRE documents: result=0 frame=(\d+)'
    $build=Get-Item "$projectDir/logs/gre-cook.log"
    if (!$final -or $build.LastWriteTime -lt $start -or !(Select-String -LiteralPath $build.FullName -SimpleMatch 'Verification of the level: passed' -Quiet)) {throw 'Forge verification failed'}
    $frames=[int]$final.Matches[0].Groups[1].Value
}
if ($VerifyHierarchy -and (!$log -or !(Select-String -LiteralPath $log.FullName -SimpleMatch 'group and filtered ancestry verified' -Quiet))) {
    throw 'Missing hierarchy check'
}
if ($VerifyPlay -and $log) {
    $final=Select-String -LiteralPath $log.FullName -Pattern 'GRE documents: result=0 frame=(\d+)'
    if (!$final -or @(Select-String -LiteralPath $log.FullName -Pattern 'GRE Play stopped: exit=0 frames=').Count -ne 2) {throw 'Play restart test failed'}
    $frames=[int]$final.Matches[0].Groups[1].Value
    if ($VerifyNative) {
        if ($unexpected.Count) {throw "Unexpected modules $($unexpected -join ', ')"}
        $hosts=@(Select-String -LiteralPath $log.FullName -Pattern 'GRE Play started: pid=(\d+)' |
            ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique)
        if ($hosts.Count -ne 2 -or !$seen["$editorId/xrECore.dll"]) {throw 'Missing native editor or Play workers'}
        foreach ($worker in $hosts) {
            foreach ($name in 'GammaXR.dll','xrGame.dll','xrRender_R4.dll') {
                if (!$seen["$worker/$name"]) {throw "Worker $worker did not load $name"}
            }
        }
        Write-Verbose "Native modules on system PATH only - $($seen.Keys -join ', ')"
    }
    $keys=@('GRE Play frame: level=','GRE Play input: camera')
    if ($Capture) { $keys+='GRE Play capture: 00000000' }
    foreach ($key in $keys) {
        if (@(Select-String -LiteralPath $log.FullName -SimpleMatch $key).Count -ne 2) {throw "Play check failed for $key"}
    }
    $runs=@(Get-ChildItem -LiteralPath "$projectDir/mfs_userdata/logs" -Filter 'xray_*.log' -File | Where-Object LastWriteTime -ge $start)
    if ($runs.Count -ne 2) {throw 'Expected two fresh AXR sessions'}
    if ($VerifyWeather) {
        $values=foreach ($run in $runs) {
            $entry=Select-String -LiteralPath $run.FullName -Pattern 'Gamma weather: GRWE mist (\d+) haze 80 rain 95 shafts 20 wetMaterials 1 gloss 58 objects 67 42 81' -List
            if (!$entry) {throw "Missing GRWE in $run"}
            if (!(Select-String -LiteralPath $run.FullName -SimpleMatch 'Gamma terrain: bound gloss 0.58 film 0.25 ripple 0.84 relief 1.00' -Quiet)) {
                throw "Missing R4 terrain constants in $run"
            }
            foreach ($pom in 'Gamma shafts: mode 3 strength 0.20 length 1.13 radius 0.96','Gamma AO: strength 0.83 radius 0.27 range 35 contact 0.65','Gamma eye: gain 1.189 bloom 0.48 meter 0.76 bright 410 dark 1650','Gamma LUT: strength 0.65 first 2 second 1 blend 0.37','Gamma POM: object steps 18 range 13 height 0.028 fourth 0.51','Gamma POM: terrain steps 15 range 21 height 0.042 fourth '){
                if (!(Select-String -LiteralPath $run.FullName -SimpleMatch $pom -Quiet)){throw "Missing $pom in $run"}
            }
            if (!(Select-String -LiteralPath $run.FullName -SimpleMatch 'Gamma details: bound range 17 color 0.84 normal 0.65 gloss 0.39' -Quiet)) {
                throw "Missing object detail preset binding in $run"
            }
            if (!(Select-String -LiteralPath $run.FullName -SimpleMatch 'Gamma water: bound waves 1.25 refraction 0.72 turbidity 1.32 reflection 0.94' -Quiet)) {
                throw "Missing water preset binding in $run"
            }
            if (!(Select-String -LiteralPath $run.FullName -SimpleMatch 'Gamma SSR: strength 0.85 scale 0.75 blur 0.17 history 0.62' -Quiet)) {
                throw 'SSR preset did not reach the R4 reflection pass'
            }
            if (!(Select-String -LiteralPath $run.FullName -SimpleMatch 'Gamma rain: bound gloss 0.67 drops 0.42 runoff 0.81' -Quiet)) {
                throw "Missing R4 rain constants in $run"
            }
            $entry.Matches[0].Groups[1].Value
        }
        if (($values | Sort-Object) -join ',' -ne '111,173') {throw "Unexpected mist levels $values"}
    }
    foreach ($run in $runs) {
        foreach ($file in 'level','level.geom','level.cform') {
            $size=(Get-Item -LiteralPath "$projectDir/gamedata/levels/$initial/$file").Length
            if (!(Select-String -LiteralPath $run.FullName -SimpleMatch "GRE level input: $file source=project bytes=$size" -Quiet)) {
                throw "AXR did not open the compiled project file $file"
            }
        }
    }
}
if ($VerifyGraph -and $LoadStart) {
    $end=Select-String -LiteralPath $log.FullName -Pattern 'GRE documents: result=0 frame=(\d+)'
    $time=Select-String -LiteralPath $log.FullName -Pattern 'GRE graph: 2 started, clock (\d+) -> (\d+)'
    if (!$end -or !$time -or (([int]$time.Matches[0].Groups[2].Value-[int]$time.Matches[0].Groups[1].Value+1440)%1440) -ne 1) {
        throw "Graph clock mismatch $time"
    }
    $frames=[int]$end.Matches[0].Groups[1].Value
    if (!(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE Blueprint checkpoint: stage 5' -Quiet)) {throw 'Graph timer did not resume'}
    $pauses=@(Select-String -LiteralPath $log.FullName -Pattern 'GRE graph suspended: (\S+) (.*)$')
    if ($pauses.Count -ne 2 -or $pauses[0].Matches[0].Groups[1].Value -cne $pauses[1].Matches[0].Groups[1].Value -or
        $pauses[0].Matches[0].Groups[2].Value -cne '8' -or $pauses[1].Matches[0].Groups[2].Value -cne '9 1=1') {
        throw 'Missing Set -> Delay step or incorrect variable'
    }
    $surfaceRuns=@(Get-ChildItem -LiteralPath "$projectDir/mfs_userdata/logs" -Filter 'xray_*.log' -File | Where-Object LastWriteTime -ge $start)
    if (!$surfaceRuns.Count -or !(Select-String -LiteralPath $surfaceRuns.FullName -SimpleMatch 'Gamma terrain: bound gloss 0.76 film 0.25 ripple 1.32' -Quiet)) {
        throw 'Blueprint did not change R4 surface constants'
    }
    foreach ($pom in 'Gamma shafts: mode 3 strength 0.53 length 0.85 radius 1.24','Gamma AO: strength 0.92 radius 0.39 range 21 contact 0.74','Gamma eye: gain 0.707 bloom 0.58 meter 0.61 bright 230 dark 840','Gamma LUT: strength 0.73 first 1 second 3 blend 0.42','Gamma POM: object steps 14 range 11 height 0.032 fourth 0.47','Gamma POM: terrain steps 17 range 23 height 0.038 fourth '){
        if (!(Select-String -LiteralPath $surfaceRuns.FullName -SimpleMatch $pom -Quiet)){throw "Blueprint did not bind $pom"}
    }
    if (!(Select-String -LiteralPath $surfaceRuns.FullName -SimpleMatch 'Gamma details: bound range 31 color 0.52 normal 0.78 gloss 0.44' -Quiet)) {
        throw 'Blueprint did not change R4 object detail constants'
    }
    if (!(Select-String -LiteralPath $surfaceRuns.FullName -SimpleMatch 'Gamma water: bound waves 0.68 refraction 0.55 turbidity 1.43 reflection 0.86' -Quiet)) {
        throw 'Blueprint did not change R4 water constants'
    }
    if (!(Select-String -LiteralPath $surfaceRuns.FullName -SimpleMatch 'Gamma SSR: strength 1.12 scale 0.50 blur 0.00 history 0.73' -Quiet)) {
        throw 'Blueprint did not change R4 reflection constants'
    }
    $pauses.Line
    $time.Line
}
if(!$log -or !(Select-String -LiteralPath $log.FullName -SimpleMatch "GRE documents: result=0 frame=$frames" -Quiet)){
    throw 'No completion record from the editor'
}
if(Select-String -LiteralPath $log.FullName -Pattern "FATAL ERROR|Can't find model file|Can't find texture|^\[error\]" -Quiet){
    throw "Editor asset or runtime error. See $log"
}
if(((Get-FileHash -LiteralPath $model.FullName).Hash -ne $hash) -ne [bool]$VerifySave){throw 'Unexpected model write state'}
if ($LoadStart -and (((Get-FileHash -LiteralPath $part.FullName).Hash -ne $before) -ne [bool]$VerifySave -or
    !(Select-String -LiteralPath $log.FullName -SimpleMatch "GRE level: static=$placements " -Quiet))) {throw 'Start level missing placements or source changed'}
if ($VerifyInspector) {
    if (!(Select-String -LiteralPath $log.FullName -SimpleMatch 'world, weather, mesh, selection verified' -Quiet)) {throw 'Inspector state check failed'}
    if ($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE inspector capture: 00000000' -Quiet)) {throw 'Cannot capture inspector'}
    return
}
if ($VerifyCommands) {
    if (!(Select-String -LiteralPath $log.FullName -SimpleMatch 'opened Game materials from search' -Quiet)) {throw 'Command execution failed'}
    if ($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE command capture: 00000000' -Quiet)) {throw 'Cannot capture command palette'}
    return
}
if ($InvalidGraph) {
    if (!(Select-String -LiteralPath $log.FullName -SimpleMatch 'event exceeds 4096 actions' -Quiet)) {throw 'Missing expanded call limit'}
    if (!(Select-String -LiteralPath $log.FullName -SimpleMatch 'rejected incompatible edge before publication' -Quiet)) {throw 'Invalid graph accepted'}
    return
}
if ($VerifyGraph) {
    if (!(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE graph: two documents' -Quiet)) { throw 'Missing Blueprint document check' }
    if ($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE graph capture: 00000000' -Quiet)) {throw 'Cannot capture Blueprint'}
    return
}
if ($VerifyText) {
    if ($Capture -and !(Test-Path -LiteralPath "$projectDir/screenshots/GRE-text.png")) {throw 'Cannot capture text editor'}
    return
}
if($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE capture result: 00000000' -Quiet)){ throw 'Cannot capture GRE frame' }
if(!(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE engine shaders: entries=' -Quiet)){throw 'Shader library missing'}
if($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE shader capture: 00000000' -Quiet)){throw 'Cannot capture shaders'}
if(!(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE game materials: entries=' -Quiet)){throw 'Game materials missing'}
if($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE game materials capture: 00000000' -Quiet)){throw 'Cannot capture game materials library'}
if(!(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE compiler materials: entries=' -Quiet)){throw 'Compiler materials missing'}
if($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE compiler capture: 00000000' -Quiet)){throw 'Cannot capture GRE materials library'}
if($Capture -and $LoadStart -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE level capture: 00000000' -Quiet)){throw 'Cannot capture GRE level frame'}
if($Capture -and $VerifyActor -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE actor capture: 00000000' -Quiet)){throw 'Cannot capture actor'}
[pscustomobject]@{Object=$VerifyTabs;Frames=$frames;InputSha256=$hash;Log=$log.FullName}
