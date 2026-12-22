#requires -Version 7.0
# Start the GAMMA world on our Modded Exes build. The installation is read-only.
param([string]$GammaProfile='F:/Anomaly Gamma',[string]$Shots,[string]$Exe,[int]$Timeout=300)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath("$PSScriptRoot/..")
if(!$Exe){$Exe=(Get-ChildItem "$root/monolith/_build/_game/bin_dbg/*DX11.exe" -ErrorAction SilentlyContinue | Select-Object -First 1).FullName}
if(!$Exe){throw 'Build the engine first'}
. "$PSScriptRoot/gre-test-workspace.ps1"
. "$PSScriptRoot/gre-gamma-profile.ps1"
Invoke-GreTestWorkspace sdk {
    param($scratch,$logs)
    $data=Get-GreGammaProfile $GammaProfile
    New-GreGammaFileSystem $data $scratch | Where-Object {$_ -notmatch '^\$gre_(axr_settings|gamma)\$'} |
        ForEach-Object {$_ -replace '\|mfs_userdata\\$','|appdata\'} | Set-Content "$scratch/fsgame.ltx" -Encoding ascii
    Set-GreGammaCharacter $data $scratch ([ordered]@{
        new_game_difficulty=1;new_game_economy=1;new_game_economy_treasure=1;new_game_story_mode='true'
        new_game_faction='stalker';new_game_map='rookie_village';new_game_loadout='device_pda_1,bolt';new_game_money=1000})
    [void][IO.Directory]::CreateDirectory("$scratch/gamedata/scripts")
    Copy-Item "$PSScriptRoot/monolith-probe.script" "$scratch/gamedata/scripts/gre_probe.script"
    [void][IO.Directory]::CreateDirectory("$scratch/appdata/logs")
    # The player's own graphics settings, then the window and capture settings.
    $user=@("$($data.Root)\Gamma\overwrite")+@($data.Layers|ForEach-Object {"$($data.Root)\Gamma\mods\$_"})+"$($data.Root)\Anomaly" |
        ForEach-Object {"$_\appdata\user.ltx"} | Where-Object {[IO.File]::Exists($_)} | Select-Object -First 1
    $lines=@(if($user){Get-Content -LiteralPath $user | Where-Object {$_ -notmatch '^\s*(vid_mode|rs_fullscreen|rs_screenmode|rs_v_sync|keypress_on_start|cl_|sv_|mm_|r3_msaa|snd_volume|bind|unbind)'}})
    $lines+@('rs_screenmode borderless','vid_mode 1280x720','rs_v_sync off','keypress_on_start 0','r3_msaa st_opt_off','g_always_active on','snd_volume_eff 0','snd_volume_music 0') |
        Set-Content "$scratch/appdata/user.ltx" -Encoding ascii
    $bin=[IO.Directory]::CreateDirectory("$scratch/bin").FullName
    Copy-Item -LiteralPath $Exe $bin
    Get-ChildItem -LiteralPath "$($data.Root)\Anomaly\bin" -Filter *.dll | Copy-Item -Destination $bin
    $run=Start-Process "$bin/$(Split-Path $Exe -Leaf)" -WorkingDirectory $scratch -PassThru -ArgumentList '--gre-clean-frame','-nosplash','-nointro','-start','server(all/single/alife/new)','client(localhost)'
    $deadline=[datetime]::UtcNow.AddSeconds($Timeout)
    $reason=$null
    while(!$run.WaitForExit(1000)){
        $run.Refresh()
        if($run.MainWindowTitle -match '^(Fatal )?error$'){$reason='fatal error'}
        elseif([datetime]::UtcNow -ge $deadline){$reason='timeout'}
        if($reason){$run.Kill();$run.WaitForExit();break}
    }
    $trace=@(Get-ChildItem "$scratch/appdata/logs" -Filter *.log | Get-Content)
    $trace | Set-Content "$logs/monolith-world.log"
    if($Shots){
        [void][IO.Directory]::CreateDirectory($Shots)
        Get-ChildItem "$scratch/appdata/screenshots" -File -ErrorAction SilentlyContinue | Copy-Item -Destination $Shots -Force
    }
    $trace -match 'GRE probe' | Write-Host
    $done=[bool]($trace -match 'GRE probe done')
    if($reason -or !$done){
        $trace | Select-Object -Last 30 | Write-Host
        throw "World check failed: $($reason ?? "exit $($run.ExitCode)")"
    }
}
