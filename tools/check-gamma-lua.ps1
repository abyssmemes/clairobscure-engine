#requires -Version 7.0
param([string]$GammaProfile,[switch]$GammaWorld,[string]$WorldShots,[string]$GammaVisuals,[scriptblock]$InspectGrass,[switch]$Cycles,[string]$CycleShots,[switch]$HorizonCycles,[switch]$Shafts,[switch]$HorizonShafts,[scriptblock]$InspectShafts,[switch]$Occlusion,[switch]$HorizonAo,[scriptblock]$InspectAo,[switch]$Eye,[switch]$HorizonEye,[scriptblock]$InspectEye,[switch]$Grade,[switch]$NativeLut,[scriptblock]$InspectGrade,[string]$RainReference,[switch]$Details,[switch]$Water,[switch]$HorizonWater,[scriptblock]$InspectWater,[string]$SsrReference,[scriptblock]$InspectSsr,[switch]$SsrTiming,[switch]$SsrTrees,[switch]$HorizonReflections,[switch]$Reflections,[switch]$Puddles,[switch]$Shelter,[scriptblock]$InspectShelter,[switch]$RainTiming,[switch]$Surfaces,[switch]$Hands,[switch]$Events,[switch]$State,[switch]$Disarm)
if($GammaWorld -and !$GammaProfile){throw 'Specify -GammaProfile for a GAMMA world launch'}
if($GammaProfile -and ($PSBoundParameters.Keys | Where-Object {$_ -notin 'GammaProfile','GammaWorld','WorldShots'})){throw 'Run the full GAMMA boot separately'}
if($WorldShots -and !$GammaWorld){throw 'Specify -GammaWorld for world frames'}
if($InspectGrass -and !$GammaVisuals){throw 'Specify -GammaVisuals for grass inspection'}
if($GammaVisuals -and !$CycleShots){throw 'Specify -CycleShots for the GAMMA profile'}
if($CycleShots -or $HorizonCycles){$Cycles=$true}
if($InspectShelter){$Shelter=$true}
if($HorizonWater){$Water=$true}
if($HorizonReflections){$Reflections=$true}
if($NativeLut -or $InspectGrade){$Grade=$true}
if($InspectEye -or $HorizonEye){$Eye=$true}
if($HorizonAo -or $InspectAo){$Occlusion=$true}
if($HorizonShafts -or $InspectShafts){$Shafts=$true}
if(([int]$Cycles.IsPresent+[int]$Shafts.IsPresent+[int]$Occlusion.IsPresent+[int]$Eye.IsPresent+[int]$Grade.IsPresent+[int][bool]$RainReference+[int]$Details.IsPresent+[int]$Water.IsPresent+[int][bool]$SsrReference+[int]$SsrTiming.IsPresent+[int]$SsrTrees.IsPresent+[int]$Reflections.IsPresent+[int]$Puddles.IsPresent+[int]$Shelter.IsPresent+[int]$RainTiming.IsPresent+[int]$Hands.IsPresent+[int]$Surfaces.IsPresent+[int]$Events.IsPresent+[int]$State.IsPresent+[int]$Disarm.IsPresent) -gt 1){throw 'Select one test path'}
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath("$PSScriptRoot/..")
$runtime="$root\.build\gre-source\bin\GammaXR"
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc="$vs\VC\Auxiliary\Build\vcvars64.bat"
. "$PSScriptRoot/gre-test-workspace.ps1"
Invoke-GreTestWorkspace sdk {
    param($scratch,$logs)
    $prior=$env:PATH
    Push-Location $scratch
    try{
        $env:PATH="$runtime;$prior"
        if($GammaProfile){
            $axr="$root\.build\axr"
            & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /std:c++17 /utf-8 /EHsc /MD /O2 /I""$axr\SourcesAXR\xrScripts\luajit"" ""$root\tools\check-gamma-modules.cpp"" /link /LIBPATH:""$axr\OutputDirectory\Binaries\Release"" xrScripts.lib"
            if($LASTEXITCODE){throw 'GRE Lua module check build failed'}
            $module=Start-Process -FilePath "$scratch/check-gamma-modules.exe" -WorkingDirectory $scratch -WindowStyle Hidden -PassThru -RedirectStandardOutput "$logs/lua-modules.log" -RedirectStandardError "$logs/lua-modules-errors.log"
            if(!$module.WaitForExit(10000)){
                $module.Kill()
                $module.WaitForExit()
                throw 'GRE Lua module test timeout'
            }
            Get-Content "$logs/lua-modules.log","$logs/lua-modules-errors.log"
            if($module.ExitCode){throw "GRE Lua modules exited $($module.ExitCode)"}
        }
        & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /std:c++17 /utf-8 /EHsc /MT /O2 /DNDEBUG ""$root\tools\check-gamma-lua.cpp"" ""$root\engine\GammaR4Session.cpp"" /link ole32.lib"
        if($LASTEXITCODE){throw 'GRE Lua check build failed'}
        if($GammaProfile){
            . "$PSScriptRoot/gre-gamma-profile.ps1"
            $profileData=Get-GreGammaProfile $GammaProfile
            New-GreGammaFileSystem $profileData $scratch |
                Set-Content -LiteralPath "$scratch/gre.play.ltx" -Encoding ascii
            if($env:TT_OVR){Copy-Item "$env:TT_OVR/*" $scratch -Recurse -Force}
            if($GammaWorld){
                Set-GreGammaCharacter $profileData $scratch ([ordered]@{
                    new_game_difficulty=1;new_game_economy=1;new_game_economy_treasure=1;new_game_story_mode='true'
                    new_game_faction='stalker';new_game_map='rookie_village';new_game_loadout='device_pda_1,bolt';new_game_money=1000})
            }
        }else{
            $playFile="$root/.build/gre-sdk/gre.play.ltx"
            if((Get-Content -LiteralPath $playFile -TotalCount 1) -match '^;GRE GAMMA '){
                throw 'The configured SDK project uses GAMMA. Run -GammaProfile for a full profile boot.'
            }
            Copy-Item -LiteralPath $playFile -Destination $scratch
        }
        [void][IO.Directory]::CreateDirectory("$scratch/mfs_userdata")
        $mode=if($GammaVisuals -or $RainTiming -or $SsrTiming){'2560x1440'}else{'1280x720'}
        @('renderer renderer_r4','rs_fullscreen off',"vid_mode $mode",'rs_v_sync off','keypress_on_start 0','default_controls') |
            Set-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx" -Encoding ascii
        if($GammaProfile){
            Get-GreGammaViewCommands $profileData | Add-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx" -Encoding ascii
        }
        # Only the capture workspace owns these settings. Do not use
        # level.hide_indicators(), which also changes the actor's damage flags.
        $cleanFrame=$WorldShots -or $CycleShots -or $InspectShafts -or $InspectAo -or $InspectEye -or $InspectGrade -or $InspectWater -or $InspectSsr -or $InspectShelter
        if($cleanFrame){
            @('hud_draw off','hud_info off','hud_crosshair off','hud_weapon on','cam_fov 90','hud_fov 0.65','r2_raindrops off','r2_hud_mask off','r2_hud_dyn_effects off') |
                Add-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx" -Encoding ascii
        }
        $log=if($GammaWorld){"$logs/gamma-world-steps.log"}elseif($GammaProfile){"$logs/gamma-menu-steps.log"}else{"$logs/lua-compat.log"}
        $bootLog=if($GammaWorld){"$logs/gamma-world.log"}else{"$logs/gamma-boot.log"}
        $options=@("$runtime\GammaXR.dll",'--gre-basic-r4')
        if($GammaProfile){
            $options+='--gre-gamma-boot'
            if($GammaWorld){$options+='--gre-gamma-world'}
        }else{
            $config=[IO.Directory]::CreateDirectory("$scratch/gamedata/configs").FullName
            Set-Content -LiteralPath "$config/compat.ltx" -Value "[base]`nstatus=old`n[child]:base" -Encoding ascii
            Set-Content -LiteralPath "$config/mod_compat_test.ltx" -Value "![base]`nstatus=active" -Encoding ascii
            Set-Content -LiteralPath "$config/mod_system_gre_test.ltx" -Value "![actor]`ngre_check=applied" -Encoding ascii
            if($Disarm){
                Add-Content -LiteralPath "$config/mod_system_gre_test.ltx" -Value "![burer_normal]`nweapon_drop_stamina_k=20" -Encoding ascii
            }
            if($Reflections){
                # Exercise AXR's real zoom state machine with the Zaton starting weapon.
                Add-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx" -Value 'g_3d_scopes on' -Encoding ascii
                Set-Content -LiteralPath "$config/mod_system_gre_scope.ltx" -Encoding ascii -Value @(
                    '![wpn_pm_actor]','scope_status=1','3d_fov=0.4','3d_zoom_factor=75','scope_texture=none')
            }
            if($Events){
                Add-Content -LiteralPath "$config/mod_system_gre_test.ltx" -Value "![wpn_pm_actor]`nenable_alternative_aim=true" -Encoding ascii
            }
            if($Events -or $State){
                $name=if($Events){'events'}else{'state'}
                $scripts=[IO.Directory]::CreateDirectory("$scratch/gamedata/scripts").FullName
                Copy-Item -LiteralPath "$root/tools/check-gamma-$name.script" -Destination "$scripts/gre_test_$name.script"
                Set-Content -LiteralPath "$config/mod_script_gre_test.ltx" -Value "![common]`n>script=gre_test_$name" -Encoding ascii
            }
        }
        if($Cycles){
            if($HorizonCycles){$options[1]='--gre-horizon-r4'}
            $options+='--gre-cycles'
            if($CycleShots){$options+='--cycle-shots'}
            if($GammaVisuals){
                . "$PSScriptRoot/gre-gamma-visuals.ps1"
                Mount-GreGammaVisuals $GammaVisuals $scratch
                $options+='--gamma-visuals'
                if($InspectGrass){$options+='--inspect-grass'}
            }
        }
        if($Shafts){
            if($HorizonShafts){$options[1]='--gre-horizon-r4'}
            $options+='--gre-shafts'
            if($InspectShafts){$options+='--inspect-shafts'}
        }
        if($Occlusion){
            if($HorizonAo){$options[1]='--gre-horizon-r4'}
            $options+='--gre-ao'
            if($InspectAo){$options+='--inspect-ao'}
        }
        if($Eye){
            if($HorizonEye){$options[1]='--gre-horizon-r4'}
            $options+='--gre-eye'
            if($InspectEye){$options+='--inspect-eye'}
        }
        if($Grade){
            $options+='--gre-grade'
            if($InspectGrade){$options+='--inspect-grade'}
            if($NativeLut){
                $options+='--native-lut'
                @('r4_screen_space_shaders on','r4_ss_lut on','ssfx_lut (1,3,0,0)') |
                    Add-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx" -Encoding ascii
            }
        }
        if($Details){$options+='--gre-details'}
        if($Water){
            if($HorizonWater){$options[1]='--gre-horizon-r4'}
            $options+='--gre-water'
            if($InspectWater){$options+='--inspect-water'}
        }
        if($RainReference){
            . "$PSScriptRoot/gre-shader-reference.ps1"
            New-GreRainComparison $RainReference $scratch
            $options+='--gre-rain-compare'
        }
        if($SsrReference){
            . "$PSScriptRoot/gre-shader-reference.ps1"
            New-GreSsrComparison $SsrReference $scratch
            $options+='--gre-ssr-compare'
            if($InspectSsr){$options+='--inspect-ssr'}
        }
        if($SsrTrees){
            . "$PSScriptRoot/gre-shader-reference.ps1"
            New-GreTreeComparison $scratch
            $options+=@('--gre-ssr-compare','--gre-ssr-trees')
        }
        if($SsrTiming){$options+='--gre-ssr-timing'}
        if($Reflections){
            if($HorizonReflections){$options[1]='--gre-horizon-r4'}
            $options+='--gre-ssr-pairs'
        }
        if($Puddles){$options+='--gre-puddles'}
        if($Shelter){
            $options+='--gre-wet-shelter'
            if($InspectShelter){$options+='--inspect-shelter'}
        }
        if($RainTiming){$options+='--gre-rain-timing'}
        if($Surfaces){$options+='--surfaces'}
        if($Hands){$options+='--hands'}
        if($Events){$options+='--events'}
        if($State){$options+='--state'}
        if($Disarm){$options+='--disarm'}
        if($cleanFrame){$options+='--gre-clean-frame'}
        if($WorldShots){$options+='--world-shots'}
        $probe=Start-Process -FilePath "$scratch/check-gamma-lua.exe" -WorkingDirectory $scratch -WindowStyle Hidden -PassThru -ArgumentList $options -RedirectStandardError $log
        $deadline=[datetime]::UtcNow.AddSeconds($(if($GammaWorld){300}else{150}))
        while(!$probe.WaitForExit(1000)){
            $probe.Refresh()
            if($probe.MainWindowTitle -in 'Fatal error','Error' -or [datetime]::UtcNow -ge $deadline){
                $reason=if($probe.MainWindowTitle -in 'Fatal error','Error'){'fatal error'}else{'timeout'}
                if(!$probe.HasExited){$probe.Kill();$probe.WaitForExit()}
                Get-Content $log -Tail 8
                if($GammaProfile){
                    Get-ChildItem "$scratch/mfs_userdata/logs" -Filter '*.log' | Get-Content |
                        Set-Content $bootLog
                }
                Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' -ErrorAction SilentlyContinue | ForEach-Object {Get-Content $_.FullName -Tail 48}
                throw "GRE Lua $reason"
            }
        }
        if($GammaProfile){
            Get-ChildItem "$scratch/mfs_userdata/logs" -Filter '*.log' | Get-Content |
                Set-Content $bootLog
            if($probe.ExitCode -or !(Select-String -LiteralPath $log -SimpleMatch 'GRE gamma menu ready' -Quiet)){
                Get-Content $log -Tail 6
                Get-Content $bootLog -Tail 18 -ErrorAction SilentlyContinue
                throw "GAMMA boot exited $($probe.ExitCode)"
            }
            if($GammaWorld -and !(Select-String -LiteralPath $log -SimpleMatch 'GRE gamma world ready' -Quiet)){
                throw 'GAMMA did not initialize gameplay'
            }
            $trace=Get-Content $bootLog
            $saved=Get-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx"
            if(($trace -match 'Unknown command:\s+fov\s*$') -or ($saved -match '^fov\s')){
                throw 'Unresolved or duplicate GAMMA camera command'
            }
            if($WorldShots){
                Add-Type -AssemblyName System.Drawing
                [void][IO.Directory]::CreateDirectory($WorldShots)
                foreach($shot in Get-ChildItem $scratch -Filter 'world-*.bmp'){
                    $image=[Drawing.Bitmap]::FromFile($shot.FullName)
                    try{$image.Save("$WorldShots/$($shot.BaseName).png",[Drawing.Imaging.ImageFormat]::Png)}finally{$image.Dispose()}
                }
            }
            # World frames are taken at a fixed 90 degree view, not the profile's.
            if(!$WorldShots){foreach($entry in $profileData.View.GetEnumerator()){
                $key=if($entry.Key -eq 'fov'){'cam_fov'}else{$entry.Key}
                $setting=@($saved -match "^$key\s+")
                if($setting.Count -ne 1 -or $setting[0] -notmatch '^\S+\s+([\d.]+)\s*$' -or
                   [math]::Abs([double]$Matches[1]-$entry.Value) -gt .001){
                    throw "GAMMA camera mismatch $key expected $($entry.Value) got $setting"
                }
                $setting[0]
            }}
            if(@($saved -match '^g_language\s+[\w-]+\s*$').Count -ne 1){
                throw 'GAMMA shutdown did not serialize the active language'
            }
            if(!($trace -match 'GRE GAMMA Lua _G loaded=1') -or ($trace -match 'GRE GAMMA Lua _G loaded=0')){
                throw 'GAMMA global script did not initialize'
            }
            if($GammaWorld){
                # The installed GAMMA fails to load these five scripts with these
                # errors (design/gamma-audit/script-loads.csv and its game log).
                # Accept only the same script with the same error.
                $reference=@{
                    a_faction_prices="attempt to index global 'faction_stocks'"
                    mags_patches="attempt to index global 'magazine_binder'"
                    zz_ui_inventory_better_stats_bars="attempt to index global 'better_stats_bars_mcm'"
                    options_modded_exes_sound_delay='attempt to compare two nil values'
                    zzz_mspizza_godis_zoomcalc="unexpected symbol near '/'"
                }
                $failedModules=@($trace -match 'GRE GAMMA Lua .+ loaded=0$' | Sort-Object -Unique | Where-Object {
                    $name=[regex]::Match($_,'GRE GAMMA Lua (\S+) loaded=0').Groups[1].Value
                    $expected=$reference[$name]
                    $errors=@($trace -match "^! GRE GAMMA Lua .*\\$([regex]::Escape($name))\.script \(")
                    !$expected -or !$errors.Count -or @($errors | Where-Object {!$_.Contains($expected)}).Count
                })
                if($failedModules.Count){
                    $failedModules | Write-Output
                    throw "GAMMA world has $($failedModules.Count) failed Lua modules"
                }
            }
            if(!($trace -match "files cached $($profileData.Archives.Count) archives") -or
               !($trace -match 'GRE GAMMA sun: 24 hourly positions loaded') -or
               ($trace -match 'FATAL ERROR|stack trace:|GRE shader failed:')){
                throw 'GAMMA did not complete cleanly with the configured archives and sun table'
            }
            Get-Content $log
            $trace | Select-String 'files cached|GRE GAMMA sun|Config-file.*saved' | ForEach-Object Line
            return
        }
        if($GammaVisuals){
            $trace=Get-ChildItem "$scratch/mfs_userdata/logs" -Filter '*.log' | Get-Content
            $trace | Select-String 'GRE visual |error X|not found|missing texture|HUD RAINDROPS|incompatible|Gamma SSR:' |
                ForEach-Object Line | Sort-Object -Unique | Set-Content "$logs/gamma-visuals.log"
            if($probe.ExitCode){$trace|Select-Object -Last 24;Get-Content $log -Tail 12}
            else {
                $reads=Get-Content "$logs/gamma-visuals.log"
                foreach($binding in 'terrain_zaton.dds via .*level_zaton\.db0','level.details via .*level_zaton\.db0','build_details.dds via .*289- ',
                    'terrain_zaton_puddles_mask.dds via .*388- ','\\sky\\.+\.dds via .*290- ',
                    'wpn_spas12_hud.ogf via .*316- ','wpn_spas_body.dds via .*317- ','wpn_spas12_new_hud_animation.omf via .*316- ',
                    'wpn_hand_spas12_hud_animation.omf via project'){
                    if(!($reads -match $binding)){throw "Missing GAMMA resource in R4 log: $binding"}
                }
                if($reads -match 'motion .+not found in section \[wpn_spas12_hud\]|error X\d+|Gamma shader incompatible|Gamma SSR: unsupported shader'){
                    throw 'Check GAMMA animation and shader diagnostics'
                }
                if($InspectGrass){
                    foreach($pass in 'raw','filtered','ssr','ao','shadow','film','smaa','fxaa'){
                        & $InspectGrass "$scratch/$pass.bmp"
                    }
                    return
                }
                $results=Get-Content $log
                foreach($expected in 'rain.+gre_atmo_w_rain1','clearing.+gre_atmo_w_partly1','overlook.+gre_atmo_w_partly1',
                    'sunset.+gre_atmo_w_clear1','mist.+gre_atmo_w_foggy1','river.+gre_atmo_w_partly1','river_mist.+gre_atmo_w_foggy1'){
                    if(!($results -match "^$expected ")){throw "Campaign changed weather before capture: $expected"}
                }
            }
        }
        if($Cycles -and !$probe.ExitCode){
            Get-Content $log
            if($CycleShots){
                Add-Type -AssemblyName System.Drawing
                $folder=[IO.Directory]::CreateDirectory($CycleShots).FullName
                $phases=if($GammaVisuals){'rain','clearing','overlook','river','sunset','mist','river_mist'}else{'rain','scaled','deferred','transition','clear','authored','night','bright','reset'}
                foreach($phase in $phases){
                    $img=[Drawing.Bitmap]::FromFile("$scratch/$phase.bmp")
                    try{$img.Save("$folder/$phase.png",[Drawing.Imaging.ImageFormat]::Png)}
                    finally{$img.Dispose()}
                }
            }
        }
        if($Shafts){
            Get-Content $log | Select-String 'R4 shafts' | ForEach-Object {$_.Line}
            $rays=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'GRE shaft frame=|Gamma shafts:|error X|Gamma shader incompatible' | ForEach-Object {$_.Line})
            $rays | Where-Object {$_ -notmatch 'GRE shaft frame='}
            if(!$probe.ExitCode){
                if($rays -match 'error X|incompatible|invalid=[1-9]|sum=[^0-9]'){throw 'Invalid shaft pass'}
                $draws=@{}
                foreach($line in $rays){
                    if($line -notmatch 'GRE shaft frame=(\d+) mode=(\d+) pass=(\w+)'){continue}
                    $frame=$Matches[1]
                    $mode=$Matches[2]
                    $pass=$Matches[3]
                    if(!$draws.ContainsKey($frame)){$draws[$frame]=@{mode=$mode}}
                    $draw=$draws[$frame]
                    if($draw.mode -ne $mode -or $draw[$pass]){throw "Duplicate or inconsistent shaft pass at $frame"}
                    $draw[$pass]=$true
                }
                $counts=@{ '1'=0; '2'=0; '3'=0 }
                foreach($draw in $draws.Values){
                    if(!$counts.ContainsKey($draw.mode) -or
                        [bool]$draw.screen -ne ($draw.mode -ne '2') -or
                        [bool]$draw.volume -ne ($draw.mode -ne '1')){throw 'Shaft mode does not match GPU passes'}
                    $counts[$draw.mode]++
                }
                # 5 normal + 5 short, 5 volumetric, 5 hybrid + 10 settling + 32 turning + 4 readback.
                # Neither the disabled sweeps nor the view facing away should submit screen rays.
                if($counts['1'] -ne 10 -or $counts['2'] -ne 5 -or $counts['3'] -ne 51){
                    throw "Unexpected shaft draws: screen=$($counts['1']) volume=$($counts['2']) hybrid=$($counts['3'])"
                }
            }
            if($InspectShafts -and !$probe.ExitCode){foreach($shot in 'base','screen','volume','both','short','reset','turn'){& $InspectShafts "$scratch/$shot.bmp"}}
        }
        if($Occlusion){
            Get-Content $log | Select-String 'R4 AO' | ForEach-Object {$_.Line}
            $bindings=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'GRE sun frame=|Gamma AO:|error X|Gamma shader incompatible' | ForEach-Object {$_.Line})
            $sun=@($bindings -match 'GRE sun frame=')
            $sun | Select-Object -Last 1
            if(!$probe.ExitCode -and ($sun.Count -lt 3 -or ($sun -match 'nan|inf') -or
                @($sun -match 'pixels=[1-9][0-9]{4} ').Count -lt 2)){throw 'Missing direct sunlight on the open road'}
            if($InspectAo -and !$probe.ExitCode){foreach($shot in 'base','occlusion','neutral','sun','reset'){& $InspectAo "$scratch/$shot.bmp"}}
            if(!$probe.ExitCode -and (!($bindings -match 'Gamma AO: strength 1.00') -or ($bindings -match 'error X|incompatible'))){throw 'Failed AO binding'}
        }
        if($Eye){
            Get-Content $log | Select-String 'R4 eye' | ForEach-Object {$_.Line}
            $eyeLog=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'GRE eye frame|Gamma eye:|error X|unsupported shader' | ForEach-Object {$_.Line})
            if($InspectEye -and !$probe.ExitCode){foreach($shot in 'base','glow','reset','sky','ground'){& $InspectEye "$scratch/$shot.bmp"}}
            if(!$probe.ExitCode){
                $samples=@($eyeLog -match 'GRE eye frame')
                if($samples.Count -ne 608 -or ($eyeLog -match 'error X|unsupported shader')){throw "Bad exposure run ($($samples.Count) samples)"}
                $worst=0.
                $scale=0.
                $i=0
                # One second at +1 EV then one at -1 EV per frame interval.
                foreach($hz in 30,60,120){
                    foreach($target in 2.,0.5){
                        for($frame=0;$frame -lt $hz;$frame++){
                            if($samples[$i] -notmatch 'gain=([\d.]+) meter=0.000 dt=([\d.]+) scale=([\d.]+) bloom=0.000' -or
                               [double]$Matches[1] -ne $target -or [math]::Abs([double]$Matches[2]-1./$hz) -gt .000001){throw $samples[$i]}
                            $prior=$scale
                            $scale=[double]$Matches[3]
                            if($i -gt 0){
                                $tau=if($target -lt $prior){.2}else{.45}
                                $expected=$target+($prior-$target)*[math]::Exp(-1./($hz*$tau))
                                $worst=[math]::Max($worst,[math]::Abs($scale-$expected))
                            }
                            ++$i
                        }
                    }
                }
                if($worst -gt .0001){throw "Exposure step error $worst"}
                $values=foreach($j in 479,483,487,547,607){
                    if($samples[$j] -notmatch 'meter=([\d.]+) dt=[\d.]+ scale=([\d.]+) bloom=([\d.]+)'){throw $samples[$j]}
                    $meter=if($j -gt 487){.7}else{0.}
                    $bloom=if($j -eq 483){1.5}else{0.}
                    if([double]$Matches[1] -ne $meter -or [double]$Matches[3] -ne $bloom){throw $samples[$j]}
                    [double]$Matches[2]
                }
                if(($values[0..2] | Where-Object {[math]::Abs($_-1.) -gt .001}) -or $values[4]-$values[3] -lt .02){throw "Bad metering $values"}
                "R4 eye max error $worst, manual / glow / reset / sky / ground $values"
            }
        }
        if($Grade -and (Test-Path "$scratch/mfs_userdata/logs")){
            if($InspectGrade -and !$probe.ExitCode){foreach($shot in 'off','neutral','first','second','blend'){& $InspectGrade "$scratch/$shot.bmp"}}
            Get-Content $log | Select-String 'R4 LUT' | ForEach-Object {$_.Line}
            $bindings=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'Gamma LUT:|error X' | ForEach-Object {$_.Line})
            $bindings
            if(!$probe.ExitCode -and (!($bindings -match 'Gamma LUT: strength') -or ($bindings -match 'error X|unsupported shader'))){throw 'R4 color binding failed'}
        }
        if($Details){
            Get-Content $log | Select-String 'Details eye|reversible' | ForEach-Object {$_.Line}
            $bindings=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'Gamma POM:|Gamma details:|error X|Gamma shader incompatible' | ForEach-Object {$_.Line})
            $bindings
            if(!$probe.ExitCode -and (!($bindings -match 'Gamma POM: object steps 16 range 12 height 0\.035 fourth 0\.50') -or
               !($bindings -match 'Gamma POM: terrain steps 12 range 20 height 0\.040 fourth 1\.00') -or
               !($bindings -match 'Gamma details: bound range 24 color 1\.00 normal 1\.00 gloss 1\.00') -or
               ($bindings -match 'error X|Gamma shader incompatible|unsupported shader'))){throw 'Detail binding or shader compilation failure'}
        }
        if($Water){
            Get-Content $log | Select-String 'Water eye|reversible|shore luma'|ForEach-Object {$_.Line}
            $waterLog=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'Gamma water:|error X|Gamma shader incompatible'|ForEach-Object {$_.Line})
            $waterLog
            if(!$probe.ExitCode -and (!($waterLog -match 'Gamma water: bound waves 1\.00 refraction 1\.00 turbidity 0\.20 reflection 1\.00') -or
               !($waterLog -match 'skipped duplicate waterd distortion') -or ($waterLog -match 'error X|Gamma shader incompatible'))){
                throw 'Water integration or shader compilation failure'
            }
            if($InspectWater){foreach($pic in Get-ChildItem $scratch -Filter '*.bmp'){& $InspectWater $pic.FullName}}
        }elseif(!$Cycles -or $probe.ExitCode){Get-Content $log -Tail 12}
        if($Events -or $State -or $Disarm){
            $fails=Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String -SimpleMatch '! Gamma callback'
            if($fails){$fails.Line;throw 'Callback execution failed'}
        }
        if($probe.ExitCode -or !(Select-String -LiteralPath $log -SimpleMatch 'direct=1 status=0 zaton:')){
            Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' -ErrorAction SilentlyContinue |ForEach-Object {Get-Content $_.FullName -Tail 14}
            if($SsrReference){
                Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String 'SSR compare|Gamma SSR:|error X' | Select-Object -Last 4 | ForEach-Object { $_.Line }
            }
            throw "GRE Lua exited $($probe.ExitCode)"
        }
        if($RainReference){ Test-GreRainComparison "$scratch/mfs_userdata/logs" }
        if($SsrReference){
            $rows=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String 'GRE SSR compare' | ForEach-Object {
                if($_.Line -notmatch 'covered=(\d+) moved=(\d+) r4=(\d+) axr=(\d+) gamma=(\d+) peak=(\d+) stable=(\d+)'){throw $_.Line}
                [pscustomobject]@{Covered=[int]$Matches[1];Moved=[int]$Matches[2];R4=[int]$Matches[3];AXR=[int]$Matches[4];Gamma=[int]$Matches[5];Peak=[int]$Matches[6];Stable=[int]$Matches[7]}
            })
            if($rows.Count -lt 350){throw "Only $($rows.Count) SSR samples"}
            # Four 32-tick wetness brackets, 12 ticks to spawn, 180 to cross,
            # then 30 after removal. Ignore the transitions on both sides.
            $windows=[ordered]@{Dry=324;Wet=292;DryAgain=260;WetAgain=228;Crossing=30;After=4}
            foreach($phase in $windows.Keys){
                $end=$windows[$phase]
                $length=if($end -eq 30){180}else{20}
                $block=$rows[(-$end-$length)..(-$end-1)]
                $stats=foreach($name in 'Covered','Moved','R4','AXR','Gamma','Stable'){
                    ($block.$name|Measure-Object -Sum).Sum
                }
                $peak=($block.Peak | Measure-Object -Maximum).Maximum
                "SSR $phase frames $length covered/moved/R4/AXR/GAMMA/stable $stats peak $peak"
                if($phase -like 'Dry*'){
                    if($stats[0] -gt 100){throw "Unexpected dry road coverage ($phase)"}
                }elseif($phase -eq 'Crossing'){
                    if($stats[1] -lt 1000 -or $stats[5] -lt 1000){throw 'Insufficient moving and stable reflections'}
                    if($stats[3] -lt $stats[1] -or $stats[4] -lt $stats[1]){throw 'No measurable reference history'}
                    if($stats[2] -gt .1*$stats[1] -or $peak -gt 16){throw 'Stale reflection at moving depth boundary'}
                }elseif($stats[0] -lt 500 -or $stats[5] -lt 50 -or $stats[1] -gt .05*$stats[0]){
                    throw "Expected stationary wet asphalt with active history ($phase)"
                }
            }
            if($InspectSsr){
                foreach($shot in 'dry','wet','entry','center','exit'){& $InspectSsr "$scratch/$shot.bmp"}
            }
        }
        if($SsrTrees){
            $rows=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String 'GRE SSR trees' |
                ForEach-Object {
                    if($_.Line -notmatch 'leaves=(\d+) lit=(\d+) pairs=(\d+) change=(\d+)/(\d+) power=(\d+)/(\d+)'){throw $_.Line}
                    ,@([long]$Matches[1],[long]$Matches[2],[long]$Matches[3],[long]$Matches[4],[long]$Matches[5],[long]$Matches[6],[long]$Matches[7])
                })
            # Each site settles for 90 frames. Sample the last 24 frames at each
            # heading, excluding turns, pitch changes and the first few readbacks.
            $headings=6
            $settle=90
            $hold=32
            $pitch=8
            $first=$rows.Count - (3*$settle+$headings*(3*$hold+$pitch))
            if($first -lt 0){throw "Missing SSR foliage samples ($($rows.Count))"}
            foreach($kind in 'receiver','reflected'){
                $total=[long[]]::new(7)
                $sites=if($kind -eq 'receiver'){2}else{1}
                $step=if($kind -eq 'receiver'){$hold}else{$hold+$pitch}
                for($site=0;$site -lt $sites;$site++){
                    $first+=$settle
                    for($angle=0;$angle -lt $headings;$angle++){
                        $first+=$step
                        foreach($row in $rows[($first-24)..($first-1)]){
                            for($k=0;$k -lt 7;$k++){$total[$k]+=$row[$k]}
                        }
                    }
                }
                "SSR $kind samples lit pairs change R4/AXR power R4/AXR $total"
                # A black signal is perfectly stable. Require retained light as well.
                $floor=if($kind -eq 'receiver'){.40}else{.90}
                if($total[1] -lt 1000 -or $total[2] -lt 10000 -or $total[4] -le 0 -or
                   $total[3] -ge $total[4] -or $total[5] -lt $floor*$total[6] -or $total[5] -gt 1.15*$total[6]){
                    throw "Insufficient vegetation or unstable $kind reflection ($total)"
                }
            }
        }
        if($Reflections){
            $passes=Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String 'Gamma SSR:'
            $passes.Line
            $pairs=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String 'GRE SSR pair' | ForEach-Object {
                if($_.Line -notmatch 'frame=(\d+) scale=([\d.]+) weight=([\d.]+) covered=(\d+) changed=(\d+) invalid=(\d+)'){throw $_.Line}
                if([int]$Matches[6] -or ($Matches[3] -eq '0.00' -and [int]$Matches[5])){throw "Unexpected SSR history: $($_.Line)"}
                [pscustomobject]@{Frame=[int]$Matches[1];Scale=$Matches[2];Weight=$Matches[3];Covered=[int]$Matches[4];Changed=[int]$Matches[5]}
            })
            $pairs | Group-Object Scale,Weight | ForEach-Object {
                $count=($_.Group.Changed | Measure-Object -Sum).Sum
                $total=($_.Group.Covered | Measure-Object -Sum).Sum
                "SSR pair $($_.Name) frames $($_.Count) changed $count/$total"
            }
            foreach($scale in '1.00','0.50'){
                $run=@($pairs | Where-Object Scale -eq $scale)
                if(!$run.Count -or $run[0].Weight -ne '0.00' -or
                   @($run | Where-Object { $_.Weight -eq '0.60' -and $_.Changed -gt 0 }).Count -lt 3){
                    throw "Missing history reset or accumulation at SSR scale $scale"
                }
            }
            if(@($run | Where-Object Weight -eq '0.00').Count -lt 5 -or $run[-1].Weight -ne '0.00'){throw 'Expected SSR history off during return'}
            $scopes=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String 'GRE SSR scope' | ForEach-Object {
                    if($_.Line -notmatch 'frame=(\d+) size=(\d+x\d+) weight=0.00 save=0 read=1 covered=(\d+)'){throw $_.Line}
                    [pscustomobject]@{Frame=[int]$Matches[1];Size=$Matches[2];Covered=[int]$Matches[3]}
                })
            if($scopes.Count -lt 3 -or @($scopes | Where-Object Covered -gt 0).Count -lt 3){throw 'Expected live secondary SSR during zoom'}
            foreach($scope in $scopes){
                $main=@($pairs | Where-Object Frame -eq $scope.Frame)
                if($main.Count -ne 1 -or $main[0].Weight -ne '0.60'){throw "Lost primary SSR history at frame $($scope.Frame)"}
            }
            if($pairs[-1].Frame -le $scopes[-1].Frame -or $pairs[-1].Weight -ne '0.60'){throw 'Missing primary SSR after zoom release'}
            "SSR scope $($scopes[0].Size) frames $($scopes.Count) peak coverage $(($scopes.Covered|Measure-Object -Maximum).Maximum)"
            foreach($preset in '1.00 scale 1.00 blur 0.25 history 0.60','1.00 scale 0.50 blur 0.00 history 0.60','1.00 scale 0.50 blur 0.00 history 0.00'){
                if(!($passes.Line | Select-String -SimpleMatch "Gamma SSR: strength $preset" -Quiet)){throw "Expected SSR $preset"}
            }
        }
        if($Puddles){
            $phases=@('0.00/0.00','1.00/0.00','1.00/1.00','1.00/2.00','1.00/0.00','0.00/0.00')
            $samples=@()
            $key=''
            $phase=-1
            Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | ForEach-Object {
                foreach($line in [IO.File]::ReadLines($_.FullName)){
                    if($line -notmatch 'GRE pools size=([\d.]+) ripple=([\d.]+) count=(\d+) changed=(\d+) invalid=(\d+)'){continue}
                    $current=$Matches[1]+'/'+$Matches[2]
                    if($current -ne $key){
                        $phase++
                        if($phases[$phase] -ne $current){throw "Unexpected pool controls $current at $phase"}
                        $key=$current
                    }
                    if([int]$Matches[5]){throw "Invalid pool normal in $line"}
                    $samples+=[pscustomobject]@{phase=$phase;wet=[int]$Matches[3];changed=[int]$Matches[4]}
                }
            }
            for($i=0;$i -lt $phases.Length;$i++){
                # Exclude the first two frames after changing a control. Actor
                # sway can move the sample by a fraction of a pixel, use medians.
                $part=@($samples | Where-Object phase -eq $i | Select-Object -Skip 2)
                if($part.Count -lt 5){throw "Missing pool samples at $i"}
                $mid=[int][Math]::Floor($part.Count/2)
                $wet=($part.wet | Sort-Object)[$mid]
                $changed=($part.changed | Sort-Object)[$mid]
                Write-Host "R4 puddle size/ripple $($phases[$i]) wet=$wet moving=$changed invalid=0"
                if($i -in 0,5){
                    if($wet){throw 'Puddles remained after disabling coverage'}
                }elseif($wet -lt 100){throw 'No measurable pool on Zaton asphalt'}
                elseif($i -in 2,3){
                    if($changed -lt .5*$wet){throw 'Ripple normals static in rain'}
                }elseif($changed -gt .1*$wet){throw 'Ripple normals moving at zero strength'}
            }
        }
        if($Shelter){
            if($InspectShelter){
                foreach($pic in Get-ChildItem $scratch -Filter '*.bmp' | Sort-Object Name){& $InspectShelter $pic.FullName}
            }
            $wet=@(Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' |
                Select-String -Pattern 'GRE wet buffer film=([\d.]+) object=([\d.]+) gloss=([\d.]+)' |
                ForEach-Object {
                    $values=$_.Matches[0].Groups
                    [pscustomobject]@{film=[double]$values[1].Value;object=[double]$values[2].Value;gloss=[double]$values[3].Value}
                })
            # Each preset reset is followed by an off / on / off bracket.
            if($wet.Count -ne 24){throw "Expected six G-buffer brackets, got $($wet.Count) samples"}
            $index=0
            foreach($site in 'asphalt','deck','shelter'){
                $key=if($site -eq 'asphalt'){'film'}else{'object'}
                foreach($mode in 'drying','rain'){
                    $before,$during,$after=$wet[($index+1)..($index+3)]
                    $index+=4
                    if($before.$key -ne 0 -or $during.$key -ne 1 -or $after.$key -ne 0){throw "Bad $site $mode controls"}
                    $delta=$during.gloss-($before.gloss+$after.gloss)/2
                    Write-Host "R4 $site $mode gloss $($before.gloss) -> $($during.gloss) -> $($after.gloss)"
                    if([math]::Abs($before.gloss-$after.gloss) -gt 1){throw "$site baseline changed"}
                    if($site -eq 'shelter'){
                        if([math]::Abs($delta) -gt 1){throw "Rain leaks through the roof ($mode)"}
                    }elseif($delta -lt 10){throw "$site has no wet response ($mode)"}
                }
            }
        }
        if($SsrTiming){
            $samples=@{}
            Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String 'GRE SSR frame=' | ForEach-Object {
                if($_.Line -notmatch 'scale=([\d.]+) blur=([\d.]+) history=([\d.]+) depth=(\d) shared=(\d) ms=([\d.]+)'){throw $_.Line}
                $key="$($Matches[1])/$($Matches[2])/$($Matches[3])"
                if([int]$Matches[4]){
                    if($Matches[3] -eq '0.00'){throw 'Unexpected depth request'}
                    $key="depth $($Matches[5])"
                }
                if(!$samples.ContainsKey($key)){$samples[$key]=[Collections.Generic.List[double]]::new()}
                $samples[$key].Add([double]$Matches[6])
            }
            $required='1.00/0.25/0.00','1.00/0.25/0.60','0.75/0.25/0.60','0.50/0.25/0.60','0.50/0.00/0.60','0.50/0.00/0.00'
            $depth=@($samples.Keys | Where-Object { $_ -like 'depth *' })
            if(!$depth.Count){throw 'Missing SSR depth timestamps'}
            foreach($key in $required+$depth){
                if($key -notlike 'depth *' -and $samples[$key].Count -gt 96){throw "SSR timestamps outside test window for $key"}
                $ms=@($samples[$key] | Select-Object -Skip 24 | Sort-Object)
                $count=$ms.Count
                if($count -lt 32){throw "Not enough GPU timestamps for SSR $key ($count)"}
                $median=($ms[[math]::Floor(.5*($count-1))]+$ms[[math]::Floor(.5*$count)])/2
                "R4 SSR $key $count GPU samples median $median ms p95 $($ms[[math]::Ceiling(.95*$count)-1]) ms"
            }
        }
        if($RainTiming){
            $groups=@{dry=@();rain=@();filmOnly=@();drying=@();walk=@();lod=@()}
            $crossings=0
            Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | ForEach-Object {
                foreach($line in [IO.File]::ReadLines($_.FullName)){
                    if($line -match 'GRE wet LOD '){
                        if(!$crossings){Write-Host $line}
                        $crossings++
                    }
                    if($line -match 'GRE rain frame=\d+ rain=([\d.]+) wet=([\d.]+) ms=([\d.]+) normals=(-?\d+)'){
                        $phase=if([double]$Matches[1] -gt 0){
                            if([double]$Matches[2] -lt .4){'filmOnly'}else{'rain'}
                        }elseif([double]$Matches[2] -gt .78){'walk'}elseif([double]$Matches[2] -gt .5){'drying'}elseif([double]$Matches[2] -gt .1){'lod'}else{'dry'}
                        $expected=if($phase -eq 'rain'){1}elseif($phase -eq 'dry'){-1}else{0}
                        if([int]$Matches[4] -ne $expected){throw "Unexpected normal pass in $line"}
                        $groups[$phase]+=[double]$Matches[3]
                    }
                }
            }
            if(!$crossings){throw "No wet terrain LOD change during walking"}
            Write-Host "R4 wet terrain LOD transitions $crossings"
            foreach($name in 'dry','rain','filmOnly','drying','walk','lod'){
                $ms=@($groups[$name] | Select-Object -Skip 24 | Sort-Object)
                $count=$ms.Count
                if($count -lt 32){throw "Not enough GPU timestamps for $name ($count)"}
                $median=($ms[[math]::Floor(.5*($count-1))]+$ms[[math]::Floor(.5*$count)])/2
                Write-Host "R4 $name $count GPU samples median $median ms p95 $($ms[[math]::Ceiling(.95*$count)-1]) ms"
            }
        }
        if($Surfaces){
            # Fresh session cache. A failed source match must not leave an untested stock permutation.
            $cache="$scratch/mfs_userdata/shaders_cache/r4"
            foreach($pass in 'deffer_impl_flat.ps','deffer_terrain_high_flat_d.ps'){
                $shaders=@(Get-ChildItem -LiteralPath "$cache/$pass" -File)
                if(!$shaders.Count){throw "Missing compiled $pass"}
                foreach($shader in $shaders){
                    $code=[Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($shader.FullName))
                    foreach($binding in 'gammaWetShape','gammaWetResponse','s_puddles_mask'){
                        if(!$code.Contains($binding)){throw "$pass missing $binding"}
                    }
                    $hq=$pass -eq 'deffer_terrain_high_flat_d.ps'
                    if($code.Contains('s_puddles_perlin') -ne $hq){throw "Incorrect noise binding in $pass"}
                }
            }
            Write-Host 'R4 compiled both wet terrain passes with the level mask'
        }
        if($Hands){
            $logsOnDisk=Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log'
            foreach($line in 'bone=27 scale=0.65','bone=6 scale=0.50'){
                if(!$logsOnDisk -or !(Select-String -LiteralPath $logsOnDisk.FullName -SimpleMatch "Gamma hand: attached gre_pickup $line" -Quiet)){
                    throw "No render submission for $line"
                }
            }
        }
    }finally{
        $env:PATH=$prior
        Pop-Location
    }
}
