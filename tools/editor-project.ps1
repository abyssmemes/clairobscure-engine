#requires -Version 7.0
[CmdletBinding()]
param([string]$Project="$PSScriptRoot/../.build/gre-sdk",
      [string]$Resources="$PSScriptRoot/../.build/gre-cop/resources",
      [ValidatePattern('^[\w.-]+(?:[\\/][\w.-]+)*\.object$')][string]$VerifyTabs, [switch]$Capture)
$ErrorActionPreference='Stop'
$projectDir=(Get-Item -LiteralPath $Project).FullName
$ix=(Get-Item -LiteralPath "$PSScriptRoot/../.build/ix").FullName
$game=Join-Path $projectDir 'gamedata'
$archives=(Get-Item -LiteralPath $Resources).FullName
foreach($required in "$ix/gamedata/configs/system.ltx","$ix/gamedata/shaders/editor","$ix/gamedata/textures/ed","$projectDir/rawdata","$archives/resources.db0","$archives/configs.db"){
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
    game_anims="$ix\gamedata\anims"
    game_sounds="$game\sounds"
    server_data_root="$projectDir\rawdata"
}
$lines=foreach($line in Get-Content -LiteralPath "$ix/fs.ltx"){
    if($line -match '^(\$([a-z_]+)\$\s*=\s*[^|]+\|[^|]+\|)\s*([^|]+)(\|[^|]*)?(.*)$' -and $paths.ContainsKey($Matches[2])){
        $path=$paths[$Matches[2]]
        if($path.IndexOfAny([char[]]"|;") -ge 0 -or $path -match '[^\x20-\x7e]'){throw "Unsupported IX mount path $path"}
        if($Matches[2] -eq 'game_data'){
            if($archives -match '[^\x20-\x7e]|[|;]'){throw "Unsupported archive mount path $archives"}
            '$gre_editor_textures$ = true| false| '+$ix+'\gamedata\textures\'
            '$gre_archives$ = true| false| '+$archives+'\'
        }
        "$($Matches[1]) $path\|$($Matches[5])"
    }else{$line}
}
$dest=Join-Path $projectDir 'gre.generated.ltx'
$lines | Set-Content -LiteralPath $dest -Encoding ascii
if(!$VerifyTabs){return Get-Item -LiteralPath $dest}
$exe=Get-Item -LiteralPath "$PSScriptRoot/../.build/ix-out/bin/RelWithDebInfo/GammaRayEditor.exe"
$objects=Join-Path $projectDir 'rawdata/objects'
$model=Get-Item -LiteralPath "$objects/$VerifyTabs"
if(!$model.FullName.StartsWith("$objects\",[StringComparison]::OrdinalIgnoreCase)){throw 'Object must be in the project'}
$hash=(Get-FileHash -LiteralPath $model.FullName).Hash
$captureFlag=''
if($Capture){
    $null=New-Item -ItemType Directory -Force -Path "$projectDir/screenshots"
    $captureFlag='-gamma-capture-tabs '
}
$start=Get-Date
$p=Start-Process -FilePath $exe.FullName -WorkingDirectory $projectDir -ArgumentList "-fsltx gre.generated.ltx ${captureFlag}-gamma-verify-tabs $VerifyTabs" -WindowStyle Hidden -PassThru
try {
    if(!$p.WaitForExit(30000)){
        $p.Kill()
        throw "Timeout during editor check. See $projectDir/logs"
    }
    if($p.ExitCode -ne 0){throw "Workspace check failed ($($p.ExitCode)). See GammaWorkspace.h"}
}finally{$p.Dispose()}
$log=Get-ChildItem -LiteralPath "$projectDir/logs" -Filter '*.log' -File |
    Where-Object LastWriteTime -ge $start | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if(!$log -or !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE documents: result=0 frame=31' -Quiet)){
    throw 'No completion record from the editor'
}
if(Select-String -LiteralPath $log.FullName -Pattern "FATAL ERROR|Can't find texture|^\[error\]" -Quiet){
    throw "Editor asset or runtime error. See $log"
}
if((Get-FileHash -LiteralPath $model.FullName).Hash -ne $hash){throw 'Source object changed during validation'}
if($Capture -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'GRE capture result: 00000000' -Quiet)){ throw 'Cannot capture GRE frame' }
[pscustomobject]@{Object=$VerifyTabs;Frames=31;InputSha256=$hash;Log=$log.FullName}
