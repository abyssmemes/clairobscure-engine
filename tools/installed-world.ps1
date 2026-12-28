#requires -Version 5.1
# The big seamless world for the editor. It lies in .build/gre-one: gamedata is the world, play is the folder the game is
# started from. An installed editor has the world beside itself, together with the game, and reaches it by a junction.
$windowed='rs_screenmode windowed','vid_mode 1600x900','rs_v_sync off','keypress_on_start 0','r3_msaa st_opt_off'

# The choice of the character screen for a game that the editor starts
function Set-GreFirstCharacter($Profile,[string]$Play){
    Set-GreGammaCharacter $Profile $Play ([ordered]@{
        new_game_difficulty=1;new_game_economy=1;new_game_economy_treasure=1;new_game_story_mode='true'
        new_game_faction='stalker';new_game_map='rookie_village';new_game_loadout='device_pda_1,bolt,wpn_toz34';new_game_money=1000})
    Move-Item -LiteralPath "$Play/gamedata/configs/axr_options.ltx" -Destination "$Play/axr_options.ltx" -Force
}

function Initialize-GreWorld($Profile){
    $one=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-one")
    $installed=[IO.Path]::GetFullPath("$PSScriptRoot/../../world")
    if([IO.Directory]::Exists("$installed\gamedata\levels\l01_escape")){
        $there=Get-Item -LiteralPath $one -Force -ErrorAction SilentlyContinue
        # A folder that was moved to another place leaves a junction to the old one
        if($there -and ($there.Attributes -band [IO.FileAttributes]::ReparsePoint) -and @($there.Target)[0] -ne $installed){[IO.Directory]::Delete($one);$there=$null}
        if(!$there){$null=New-Item -ItemType Junction -Path $one -Target $installed}
    }
    if(![IO.Directory]::Exists("$one\gamedata")){return}
    $play=[IO.Directory]::CreateDirectory("$one\play\appdata").Parent.FullName
    $fs="$play\fsgame.ltx"
    if(![IO.File]::Exists($fs) -or ![IO.File]::ReadAllText($fs).Contains("$($Profile.Root)\")){
        Write-GrePlain $fs (Get-GreMonolithFileSystem $Profile @(([IO.Path]::GetFullPath("$PSScriptRoot/../sdk/play/gamedata")+'\'),"$one\gamedata\"))
    }
    if(![IO.File]::Exists("$play\axr_options.ltx")){Set-GreFirstCharacter $Profile $play}
    if(![IO.File]::Exists("$play\appdata\user.ltx")){Write-GrePlain "$play\appdata\user.ltx" (@(Get-GreGammaUserSettings $Profile)+$windowed)}
    foreach($file in 'soft_oal.dll','alsoft.ini'){if(![IO.File]::Exists("$play\$file")){Copy-Item -LiteralPath "$($Profile.Root)\Anomaly\bin\$file" -Destination $play}}
}
