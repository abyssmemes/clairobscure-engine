#requires -Version 7.0
param([string]$GammaMods,[string]$ProfileRoot)
$ErrorActionPreference='Stop'
if($ProfileRoot){
    $ProfileRoot=(Resolve-Path -LiteralPath $ProfileRoot).Path
    $layers=Import-Csv "$PSScriptRoot/../design/gamma-audit/mods.csv"
    . "$PSScriptRoot/gre-gamma-profile.ps1"
    $profileData=Get-GreGammaProfile $ProfileRoot
    $active=$profileData.Layers
    if(Compare-Object -ReferenceObject $active -DifferenceObject @($layers.Layer | Where-Object {$_ -ne 'Anomaly base'}) -SyncWindow 0){
        throw 'The active MO2 layers or their priority changed since the audit'
    }
}
. "$PSScriptRoot/gre-test-workspace.ps1"
$root=[IO.Path]::GetFullPath("$PSScriptRoot/..")
$axr="$root\.build\axr"
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc="$vs\VC\Auxiliary\Build\vcvars64.bat"
$atl=Get-ChildItem "$root/.build/atl-Headers.base" -File -Filter atlstr.h -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
$extra=if($atl){'/I"'+$atl.DirectoryName+'"'}else{''}
$lib=Get-ChildItem "$root/.build/atl-X64.base" -File -Filter atls.lib -Recurse -ErrorAction SilentlyContinue |Where-Object DirectoryName -like '*\lib\x64'|Select-Object -First 1
$extraLib=if($lib){'/LIBPATH:"'+$lib.DirectoryName+'"'}else{''}
$runtime="$root\.build\gre-source\bin\GammaXR"
Invoke-GreTestWorkspace xray {
    param($scratch,$logs)
    $prior=$env:PATH
    Push-Location $scratch
    try {
        $env:PATH="$runtime;$prior"
        $cfg="$scratch\gamedata\configs"
        [void][IO.Directory]::CreateDirectory($cfg)
        Copy-Item -LiteralPath "$root/Advanced-X-Ray/Game/CallOfPripyat/fsgame.ltx" -Destination .
        $fixtures=@{
            'plain.ltx'="[normal]`npath=test"
            'root.ltx'="#include `"part_*.ltx`"`n[parent]`ncolor=black`n[child]:parent`nitems=a,b,b`nvanish=1`n[removed]"
            'part_a.ltx'='[addon]'
            'root_other.ltx'='[other]'
            'mod_root_other_test.ltx'='[extra]'
            'mod_root_a.ltx'="![parent]`ncolor=red`n![child]`n>items=c,d`n!vanish"
            'mod_root_z.ltx'="![parent]`ncolor=green`n![child]`n<items=b`n!![removed]"
        }
        foreach($file in $fixtures.Keys){Set-Content -LiteralPath "$cfg\$file" -Value $fixtures[$file] -Encoding ascii}
        $checkArgs=@()
        if($GammaMods){
            $target=[IO.Directory]::CreateDirectory("$cfg\items\items").FullName
            foreach($layer in (Import-Csv "$root/design/gamma-audit/mods.csv")){
                $source=Join-Path $GammaMods "$($layer.Layer)\gamedata\configs\items\items"
                if(!(Test-Path -LiteralPath $source -PathType Container)){continue}
                foreach($file in (Get-ChildItem -LiteralPath $source -File -Filter '*.ltx')){
                    if($file.Name -notmatch '^(animations_settings|items_anm_harvest|anims_list|anims_skip|ea_addon_.+|mod_animations_settings_.+)\.ltx$'){continue}
                    if(!(Test-Path -LiteralPath "$target\$($file.Name)")){Copy-Item -LiteralPath $file.FullName -Destination $target}
                }
            }
            $checkArgs+='fdda'
            Write-Host "Selected $(@(Get-ChildItem -LiteralPath $target -File).Count) FDDA files"
        }
        & $env:ComSpec /d /c "call ""$vc"" >nul && cl /nologo /std:c++17 /EHsc /MD /O2 /c ""$root\tools\check-dltx-profile.cpp"" && cl /nologo /std:c++17 /MD /O2 /DNDEBUG /DWIN32 /wd4995 /D_WINDOWS $extra /I""$axr\SourcesAXR\xrCore"" /I""$axr\SourcesAXR\3rd party"" /I""$axr\SourcesAXR\3rd party\tracy\public"" /I""$axr\sdk\include"" /I""$axr\sdk\include\directx"" ""$root\tools\check-dltx.cpp"" check-dltx-profile.obj /link $extraLib /LIBPATH:""$axr\OutputDirectory\Binaries\Release"" /LIBPATH:""$axr\OutputDirectory\Libraries\Release"" xrCore.lib"
        if($LASTEXITCODE){throw 'DLTX test build failed'}
        & "$scratch\check-dltx.exe" @checkArgs
        if($LASTEXITCODE){throw "DLTX test exited $LASTEXITCODE"}
        if($ProfileRoot){
            $reference="$scratch/expected.txt"
            @(
                $ProfileRoot
                $layers | ForEach-Object {"$($_.ID)|$($_.Layer)"}
                '--shaders'
                Import-Csv "$root/design/gamma-audit/r3.csv" | ForEach-Object {"$($_.MO2_ID)|$($_.Path.Substring(9))"}
                Import-Csv "$root/design/gamma-audit/script-loads.csv" | ForEach-Object {"$($_.MO2_ID)|scripts/$($_.Script).script"}
            ) | Set-Content -LiteralPath $reference -Encoding utf8NoBOM
            $lab=[IO.Directory]::CreateDirectory("$scratch/profile").FullName
            [void][IO.Directory]::CreateDirectory("$lab/mfs_userdata/logs")
            New-GreGammaFileSystem $profileData $lab | Set-Content -LiteralPath "$lab/gre.play.ltx" -Encoding ascii
            "Active layers $($active.Count) loose mounts $($profileData.Loose.Count) archives $($profileData.Archives.Count)"
            $out="$logs/dltx-profile.log"
            $err="$logs/dltx-profile-errors.log"
            $proc=Start-Process -FilePath "$scratch/check-dltx.exe" -WorkingDirectory $lab -WindowStyle Hidden -PassThru -ArgumentList 'profile' -RedirectStandardInput $reference -RedirectStandardOutput $out -RedirectStandardError $err
            $deadline=[datetime]::UtcNow.AddSeconds(90)
            while(!$proc.WaitForExit(1000)){
                $proc.Refresh()
                if($proc.MainWindowTitle -in 'Fatal error','Error' -or [datetime]::UtcNow -ge $deadline){
                    if(!$proc.HasExited){$proc.Kill();$proc.WaitForExit()}
                    Get-Content $out,$err -Tail 10
                    Get-ChildItem "$lab/mfs_userdata/logs" -File -Filter '*.log' |
                        ForEach-Object {Get-Content $_.FullName -Tail 18}
                    throw 'Native profile stopped on error or timeout'
                }
            }
            Get-Content $out,$err
            if($proc.ExitCode){throw "Native profile exited $($proc.ExitCode)"}
        }
    }finally{
        $env:PATH=$prior
        Pop-Location
    }
}
