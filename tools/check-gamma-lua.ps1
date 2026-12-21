#requires -Version 7.0
param([switch]$Surfaces,[switch]$Hands,[switch]$Events,[switch]$State,[switch]$Disarm)
if(([int]$Hands.IsPresent+[int]$Surfaces.IsPresent+[int]$Events.IsPresent+[int]$State.IsPresent+[int]$Disarm.IsPresent) -gt 1){throw 'Select one test path'}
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
        & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /std:c++17 /utf-8 /EHsc /MT /O2 /DNDEBUG ""$root\tools\check-gamma-lua.cpp"" ""$root\engine\GammaR4Session.cpp"" /link ole32.lib"
        if($LASTEXITCODE){throw 'GRE Lua check build failed'}
        Copy-Item -LiteralPath "$root/.build/gre-sdk/gre.play.ltx" -Destination $scratch
        [void][IO.Directory]::CreateDirectory("$scratch/mfs_userdata")
        @('renderer renderer_r4','rs_fullscreen off','vid_mode 1280x720','rs_v_sync off','keypress_on_start 0','default_controls') |
            Set-Content -LiteralPath "$scratch/mfs_userdata/gamma-gre.ltx" -Encoding ascii
        $config=[IO.Directory]::CreateDirectory("$scratch/gamedata/configs").FullName
        Set-Content -LiteralPath "$config/compat.ltx" -Value "[base]`nstatus=old`n[child]:base" -Encoding ascii
        Set-Content -LiteralPath "$config/mod_compat_test.ltx" -Value "![base]`nstatus=active" -Encoding ascii
        Set-Content -LiteralPath "$config/mod_system_gre_test.ltx" -Value "![actor]`ngre_check=applied" -Encoding ascii
        if($Disarm){
            Add-Content -LiteralPath "$config/mod_system_gre_test.ltx" -Value "![burer_normal]`nweapon_drop_stamina_k=20" -Encoding ascii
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
        $log="$logs/lua-compat.log"
        $options=@("$runtime\GammaXR.dll",'--gre-basic-r4')
        if($Surfaces){$options+='--surfaces'}
        if($Hands){$options+='--hands'}
        if($Events){$options+='--events'}
        if($State){$options+='--state'}
        if($Disarm){$options+='--disarm'}
        $probe=Start-Process -FilePath "$scratch/check-gamma-lua.exe" -WorkingDirectory $scratch -WindowStyle Hidden -PassThru -ArgumentList $options -RedirectStandardError $log
        if(!$probe.WaitForExit(150000)){$probe.Kill();$probe.WaitForExit();throw 'GRE Lua timed out'}
        Get-Content $log -Tail 12
        if($Events -or $State -or $Disarm){
            $fails=Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' | Select-String -SimpleMatch '! Gamma callback'
            if($fails){$fails.Line;throw 'Callback execution failed'}
        }
        if($probe.ExitCode -or !(Select-String -LiteralPath $log -SimpleMatch 'direct=1 status=0 zaton:')){
            Get-ChildItem "$scratch/mfs_userdata/logs" -File -Filter '*.log' -ErrorAction SilentlyContinue |ForEach-Object {Get-Content $_.FullName -Tail 14}
            throw "GRE Lua exited $($probe.ExitCode)"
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
