#requires -Version 7.0
[CmdletBinding()]
param([string]$Project="$PSScriptRoot/../.build/gre-gamma",
      [string]$GammaProfile, # the asset library or a GAMMA installation, remembered after the first time
      [switch]$World,
      [switch]$Empty,
      [ValidateSet('collect')][string]$Example,
      [ValidatePattern('^[a-z][a-z0-9_-]{0,62}$')][string]$Location, # how the place of an empty game is called
      [ValidatePattern('^[a-z0-9_-]{1,63}$')][string]$Initialize,
      [ValidatePattern('^[a-z][a-z0-9_-]{0,62}$')][string]$Import,
      [switch]$Open,[switch]$LoadStart,[switch]$VerifyActor,[switch]$VerifyBuild,[switch]$VerifySave,[switch]$VerifyHierarchy,[switch]$VerifyText,[switch]$VerifyCommands,[switch]$VerifyInspector,
      [ValidateSet('create','update','reopen')][string]$VerifyPrefab,
      [ValidatePattern('^[\w.-]+(?:[\\/][\w.-]+)*\.object$')][string]$VerifyTabs, [switch]$Capture)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/library-root.ps1"
$GammaProfile=Get-ClairLibrary $GammaProfile
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false) # the editor reads it
# A world project has no level of its own: it changes the big seamless world.
if ($World) {
    if ($Initialize -or $Import) {throw '-World has no start level'}
    foreach($folder in 'rawdata/objects','rawdata/levels','gamedata/scripts','gamedata/configs') {$null=New-Item -ItemType Directory -Force -Path "$Project/$folder"}
}
# An empty project is a game of its own: flat ground, a player and nothing of GAMMA but its library.
if ($Empty) {
    if ($World -or $Initialize -or $Import) {throw '-Empty stands alone'}
    if ((Test-Path -LiteralPath $Project) -and (Get-ChildItem -LiteralPath $Project -Force | Select-Object -First 1)) {throw 'An empty project requires an empty directory'}
    $null=New-Item -ItemType Directory -Force -Path $Project
    Copy-Item -Path "$PSScriptRoot/../sdk/templates/empty/*" -Destination $Project -Recurse
    # An example is an empty game with something over it
    if ($Example) {Copy-Item -Path "$PSScriptRoot/../sdk/templates/$Example/*" -Destination $Project -Recurse -Force}
    $Initialize='main'
    if ($Location -and $Location -cne 'main') {
        foreach($path in 'rawdata/levels/main','rawdata/objects/levels/main','gamedata/levels/main') {Rename-Item -LiteralPath "$Project/$path" -NewName $Location}
        Rename-Item -LiteralPath "$Project/rawdata/levels/main.level" -NewName "$Location.level"
        $plain=[Text.Encoding]::GetEncoding(1251)
        foreach($file in @("$Project/rawdata/levels/$Location.level","$Project/gamedata/configs/game_levels.ltx")+@(Get-ChildItem -LiteralPath "$Project/rawdata/levels/$Location" -Filter '*.part' -Exclude 'ai_map.part').FullName) {
            $text=[IO.File]::ReadAllText($file,$plain) -creplace '(?m)^(\s*(?:level_path|level_prefix|name|caption)\s*=\s*"?)main(?="?\s*$)',('${1}'+$Location) -creplace 'levels\\main\\',"levels\$Location\"
            if($file -like '*game_levels.ltx') {$text=$text -creplace 'level01',$Location}
            [IO.File]::WriteAllText($file,$text,$plain)
        }
        $Initialize=$Location
    }
    # The game is called as its folder until the author names it
    $words="$Project/gamedata/configs/text/eng/game.xml"; $latin=[Text.Encoding]::GetEncoding(1251)
    $title=[Security.SecurityElement]::Escape((Split-Path -Leaf ([IO.Path]::GetFullPath($Project))))
    [IO.File]::WriteAllText($words,[IO.File]::ReadAllText($words,$latin).Replace('>New game<','>'+$title+'<'),$latin)
}
if ($Import) {
    if ($Initialize -or $VerifyTabs) {throw '-Import initializes a new project and cannot verify an existing one'}
    if (!(Test-Path -LiteralPath $Project)) { $null=New-Item -ItemType Directory -Path $Project }
}
$projectDir=(Get-Item -LiteralPath $Project).FullName
. "$PSScriptRoot/gre-gamma-profile.ps1"
$profileData=Get-GreGammaProfile $GammaProfile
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
if ($VerifyInspector -and (!$VerifyTabs -or !$LoadStart -or $VerifySave -or $VerifyHierarchy -or $VerifyActor -or $VerifyBuild)) {throw 'Inspector check requires a standalone level test'}
if ($VerifyCommands -and (!$VerifyTabs -or $VerifyText -or $LoadStart -or $VerifyActor -or $VerifySave)) {throw 'Command check requires a standalone tab test'}
if ($VerifyText -and (!$VerifyTabs -or $LoadStart -or $VerifyActor -or $VerifySave -or
    [IO.Path]::GetFileName($projectDir) -cne 'project' -or !(Test-GreSdkRun ([IO.Path]::GetDirectoryName($projectDir))) -or
    $projectDir -cne $env:GRE_SAVE_CHECK)) {throw 'Text check requires a private project'}
if ($VerifySave -and (!$VerifyTabs -or !$LoadStart -or $VerifyBuild -or
    [IO.Path]::GetFileName($projectDir) -cne 'project' -or !(Test-GreSdkRun ([IO.Path]::GetDirectoryName($projectDir))) -or
    $projectDir -cne $env:GRE_SAVE_CHECK)) {throw 'Save check requires an isolated, newly imported level'}
if ($VerifyHierarchy -and (!$VerifyTabs -or !$LoadStart -or $VerifySave)) {throw 'Hierarchy check requires a read-only level test'}
if ($Open -and $VerifyTabs) {throw 'Choose either -Open or -VerifyTabs'}
if ($VerifyActor -and !$VerifyTabs) {throw '-VerifyActor requires -VerifyTabs'}
if ($Capture -and !$VerifyTabs) {throw '-Capture requires -VerifyTabs'}
if ($VerifyBuild -and (!$VerifyTabs -or !$LoadStart)) {throw 'Build check requires -VerifyTabs and -LoadStart'}
$runtime=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-cook")
$forge=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/xrf-tools/target/release")
$marker=Join-Path $projectDir 'project.gamma.json'
$mountFile=Join-Path $projectDir 'gre.mounts.ltx'
if ($Import) {
    if (Get-ChildItem -LiteralPath $projectDir -Force | Select-Object -First 1) {throw 'Import requires an empty project directory'}
    if ($projectDir -match '[\x00-\x1f]|[|;]') {throw 'Unsupported IX project path'}
    Get-GreGammaMounts $profileData | Set-Content -LiteralPath $mountFile -Encoding utf8NoBOM
    Push-Location -LiteralPath $projectDir
    try {
        & "$runtime/GammaCook.exe" import $Import "$forge/xrf-cli.exe" gre.mounts.ltx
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
    if ($Empty) {$metadata.own=$true}
}
if ($World -and !(Test-Path -LiteralPath $marker)) {
    $metadata=[ordered]@{
        version=2
        id="p_$([Guid]::NewGuid().ToString('N'))"
        name=(Split-Path $projectDir -Leaf)
        tags=@()
        libraries=[ordered]@{objects='rawdata/objects';levels='rawdata/levels';game='gamedata'}
        regions=@()
        start=''
        world=$true
    }
}
$game=Join-Path $projectDir 'gamedata'
# A game of its own: our files of the game, no settings and scripts of GAMMA
$about=if($metadata){$metadata}else{Get-Content -LiteralPath $marker -Raw | ConvertFrom-Json}
$own=[bool]$about.own
$engine=[IO.Path]::GetFullPath("$PSScriptRoot/../monolith/_build/_game/bin_dbg")
foreach($required in "$ix/gamedata/configs/system.ltx","$ix/gamedata/shaders/editor","$ix/gamedata/textures/ed","$projectDir/rawdata/objects","$projectDir/rawdata/levels",$game){
    if(!(Test-Path -LiteralPath $required)){throw "Missing editor input $required"}
}
# Two settings of the editor program itself. Everything else comes from GAMMA.
$editorOwn=[IO.Directory]::CreateDirectory("$ix/../ix-out/configs").FullName
Copy-Item -Path "$PSScriptRoot/../sdk/editor/configs/*" -Destination $editorOwn
Copy-Item -LiteralPath "$ix/gamedata/configs/engine_external.ltx","$ix/gamedata/configs/script.ltx","$ix/gamedata/configs/ixray_settings" -Destination $editorOwn -Recurse -Force
# Interface layouts that only the editor has. GAMMA files replace the rest.
$base=[IO.Path]::GetFullPath("$ix/../ix-out/configs-base")
if(!(Test-Path -LiteralPath $base)){
    $null=[IO.Directory]::CreateDirectory($base)
    Copy-Item -Path "$ix/gamedata/configs/*" -Destination $base -Recurse -Exclude 'mod_*'
}
# The editor runs its own server classes. GAMMA scripts need the game engine, only
# its smart covers are plain data that the spawn tool reads.
$lua=[IO.Path]::GetFullPath("$ix/../ix-out/scripts")
$pack=$profileData.Archives | Where-Object {$_ -like '*\scripts.db0'} | Select-Object -Last 1
$covers=@($profileData.Loose | Where-Object {[IO.Directory]::Exists("$_\scripts")} | ForEach-Object {[IO.Directory]::EnumerateFiles("$_\scripts",'smart_covers*.script')})
$stamp=@($pack)+$covers | ForEach-Object {"$_ $((Get-Item -LiteralPath $_).LastWriteTimeUtc.Ticks)"}
$stampFile="$lua/../scripts.txt"
if(!(Test-Path -LiteralPath $stampFile) -or (Compare-Object $stamp @(Get-Content -LiteralPath $stampFile))){
    if(Test-Path -LiteralPath $lua){Remove-Item -LiteralPath $lua -Recurse -Force}
    $null=[IO.Directory]::CreateDirectory($lua)
    Copy-Item -Path "$ix/gamedata/scripts/*" -Destination $lua -Recurse
    # The weather menu of the donor needs its own weather graphs.
    Remove-Item -Path "$lua/smart_covers*.script","$lua/ixr_weather_options.script"
    $temp="$lua/../scripts-gamma"
    & "$forge/xrf-cli.exe" --silent archive extract $pack --directory scripts --dest $temp --force
    if($LASTEXITCODE){throw 'Cannot read GAMMA scripts'}
    Copy-Item -Path "$temp/smart_covers*.script" -Destination $lua
    Remove-Item -LiteralPath $temp -Recurse -Force
    foreach($file in $covers){Copy-Item -LiteralPath $file -Destination $lua -Force}
    $stamp | Set-Content -LiteralPath $stampFile
}
Copy-Item -Path "$PSScriptRoot/../sdk/editor/scripts/*" -Destination $lua
# Derive IX filesystem aliases from the pinned SDK. All project outputs stay
# in the project, never under the runtime or the editor source tree.
$paths=@{
    game_data=$game
    game_levels="$projectDir\gamedata\levels"
    game_textures="$game\textures"
    game_config="$game\configs"
    game_scripts=$lua
    game_fonts="$ix\gamedata\fonts"
    game_shaders="$ix\gamedata\shaders"
    game_anims="$game\anims"
    game_sounds="$game\sounds"
    server_data_root="$projectDir\rawdata"
}
$lines=foreach($line in Get-Content -LiteralPath "$ix/fs.ltx"){
    if($line -match '^(\$([a-z_]+)\$\s*=\s*[^|]+\|[^|]+\|)\s*([^|]+)(\|[^|]*)?(.*)$' -and $paths.ContainsKey($Matches[2])){
        $path=$paths[$Matches[2]]
        if($path.IndexOfAny([char[]]"|;") -ge 0 -or $path -match '[\x00-\x1f]'){throw "Unsupported IX mount path $path"}
        if($Matches[2] -eq 'game_data'){
            '$gre_presets$ = false| false| '+$projectDir+'\import\||grw|Weather presets'
            '$gre_forge$ = false| false| '+$forge+'\|'
            '$gre_nodes$ = false| false| '+[IO.Path]::GetFullPath("$PSScriptRoot/../sdk/nodes")+'\'
            '$gre_runtime$ = false| false| '+$runtime+'\'
            if([IO.Directory]::Exists($engine)){'$gre_engine$ = false| false| '+$engine+'\'}
            $wholeWorld=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-one/play")
            if([IO.Directory]::Exists($wholeWorld)){'$gre_world$ = false| false| '+$wholeWorld+'\'}
            '$gre_libraries$ = false| false| '+$profileData.Root+'\Anomaly\bin\'
            '$gre_editor_textures$ = true| false| '+$ix+'\gamedata\textures\'
            if(Test-Path -LiteralPath "$projectDir/source/gamedata/textures" -PathType Container){
                '$gre_source_textures$ = true| false| '+$projectDir+'\source\gamedata\textures\'
            }
            if($own){'$gre_layer_base$ = true| false| '+$base+'\ui\| configs\ui\'}
            else{'$gre_layer_base$ = true| false| '+$base+'\| configs\'}
            Get-GreGammaMounts $profileData -Library:$own
            if($own){'$gre_library_end$ = false|false|off|'}
            # The land between the locations has pictures of its own
            if($World -and [IO.Directory]::Exists("$wholeWorld/../gamedata/textures")){'$gre_layer_world$ = true| false| '+[IO.Path]::GetFullPath("$wholeWorld/../gamedata/textures")+'\| textures\'}
            '$gre_layer_editor$ = true| false| '+$editorOwn+'\| configs\'
        }
        "$($Matches[1]) $path\|$($Matches[5])"
    }else{$line}
}
if ($metadata) {
    $json=$metadata | ConvertTo-Json -Depth 5
    $output=[IO.File]::Open($marker,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write)
    try {
        $bytes=[Text.Encoding]::UTF8.GetBytes($json)
        $output.Write($bytes,0,$bytes.Length)
    } finally { $output.Dispose() }
}
if(!(Test-Path -LiteralPath $marker -PathType Leaf)){throw 'Missing project.gamma.json. For an existing rawdata tree use -Initialize <start-level> once.'}
$dest=Join-Path $projectDir 'gre.generated.ltx'
$lines | Set-Content -LiteralPath $dest -Encoding utf8NoBOM
Get-GreGammaMounts $profileData | Set-Content -LiteralPath $mountFile -Encoding utf8NoBOM
# Play reads GAMMA, our start script and the compiled project, in this order.
$play=[IO.Directory]::CreateDirectory("$projectDir/play/appdata").Parent.FullName
$starter=[IO.Path]::GetFullPath("$PSScriptRoot/../sdk/play/gamedata")
# Our menu, loading screen, settings, texts and weather data. The rest of the world files is only for the seamless world.
$whole=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-one/gamedata")
$look=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/coe-look/gamedata")
$above=@("$starter\")
if(!$own -and [IO.Directory]::Exists("$whole\textures\ui")){
    if([IO.Directory]::Exists($look)){[IO.Directory]::Delete($look,$true)}
    $files=@(Get-Item -Path "$whole\scripts\clair_*.script","$whole\scripts\gre_graphics_mcm.script","$whole\configs\mod_system_*clair*.ltx")+
        @(Get-ChildItem -LiteralPath "$whole\configs\clair","$whole\configs\gamma_ray","$whole\configs\environment","$whole\configs\text","$whole\configs\ui","$whole\textures\ui","$whole\textures\clair" -File -Recurse)
    foreach($file in $files){
        $to=$look+$file.FullName.Substring($whole.Length)
        $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($to))
        $null=New-Item -ItemType HardLink -Path $to -Target $file.FullName
    }
    $above+="$look\"
}
Get-GreMonolithFileSystem $profileData ($above+"$game\") -Library:$own | Set-Content -LiteralPath "$play/fsgame.ltx" -Encoding utf8NoBOM
# Settings that the user changes in the game are kept.
if(!(Test-Path -LiteralPath "$play/appdata/user.ltx")){
    @(Get-GreGammaUserSettings $profileData)+@('rs_screenmode windowed','vid_mode 1600x900','rs_v_sync off','keypress_on_start 0','r3_msaa st_opt_off') |
        Set-Content -LiteralPath "$play/appdata/user.ltx" -Encoding utf8NoBOM
}
if($own){Set-Content -LiteralPath "$play/axr_options.ltx" -Value '[options]' -Encoding utf8NoBOM}
else{Set-GreGammaCharacter $profileData $play ([ordered]@{
    new_game_difficulty=1;new_game_economy=1;new_game_economy_treasure=1;new_game_story_mode='true'
    new_game_faction='stalker';new_game_map='rookie_village';new_game_loadout='device_pda_1,bolt,wpn_toz34';new_game_money=1000})
Move-Item -LiteralPath "$play/gamedata/configs/axr_options.ltx" -Destination "$play/axr_options.ltx" -Force}
# OpenAL looks for its driver only beside the game and in its working folder.
Copy-Item -LiteralPath "$GammaProfile/Anomaly/bin/soft_oal.dll","$GammaProfile/Anomaly/bin/alsoft.ini" -Destination "$play" -Force
if(!$Open -and !$VerifyTabs){return Get-Item -LiteralPath $dest}
$exe=Get-Item -LiteralPath "$PSScriptRoot/../.build/ix-out/bin/RelWithDebInfo/GammaRayEditor.exe"
if($Open){
    $started=Start-Process -FilePath $exe.FullName -WorkingDirectory $projectDir -ArgumentList '-fsltx gre.generated.ltx -gamma-load-start' -PassThru
    Write-Host "GRE process $($started.Id)"
    return $started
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
if ($VerifyText) { $captureFlag+='-gamma-verify-text '; $frames=10 }
if ($VerifySave) { $captureFlag+='-gamma-verify-save ' }
if ($VerifyPrefab) { $captureFlag+="-gamma-$VerifyPrefab-group " }
if ($VerifyHierarchy) { $captureFlag+='-gamma-verify-hierarchy ' }
if ($VerifyActor) {
    $captureFlag+='-gamma-verify-actor '
    $frames=40
}
if ($VerifyBuild) { $captureFlag+='-gamma-verify-build ' }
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
$p=Start-Process -FilePath $exe.FullName -WorkingDirectory $projectDir -ArgumentList "-fsltx gre.generated.ltx ${captureFlag}-gamma-verify-tabs $VerifyTabs" -WindowStyle Hidden -PassThru
try {
    $limit=if($LoadStart){90000}else{30000}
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
