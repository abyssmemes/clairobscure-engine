#requires -Version 7.0
# Lays out what a release is packed from:
#   <Out>/assets  the asset library: only the files that win in the active GAMMA profile. It has the shape of a GAMMA
#                 installation, so the editor and every script take it as -GammaProfile
#   <Out>/game    the engine, the seamless world and the settings of a new player
param([Parameter(Mandatory)][string]$GammaProfile,[Parameter(Mandatory)][string[]]$World,[Parameter(Mandatory)][string]$Out,
      [string]$Engine="$PSScriptRoot/../../monolith/_build/_game/bin_dbg/AnomalyDX11.exe",[string]$Name='ClairObscure',
      [string[]]$Without=@(),[switch]$SkipAssets)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../gre-gamma-profile.ps1"
$from=Get-GreGammaProfile $GammaProfile
$assets="$Out/assets"; $game="$Out/game"; $layer='assets\Gamma\mods\clair-library'
$null=New-Item -ItemType Directory -Force -Path $assets,$game
$plan=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
if(!$SkipAssets){
    foreach($root in $from.Loose){
        $base=(Resolve-Path -LiteralPath $root).Path.TrimEnd('\')+'\'
        foreach($f in [IO.Directory]::EnumerateFiles($base,'*',[IO.SearchOption]::AllDirectories)){
            $inner=$f.Substring($base.Length)
            if($inner -match '^db\\.*\.x?db\d*$'){continue}
            $plan["Gamma\mods\clair-library\gamedata\$inner"]=$f
        }
    }
    foreach($p in $from.Archives){
        $null=$p -match '\\((gamedata\\)?db\\.*)$'
        # the first folder "db" of the layer, not one deeper
        $root=@("$($from.Root)\Gamma\overwrite")+@($from.Layers|ForEach-Object{"$($from.Root)\Gamma\mods\$_"})+"$($from.Root)\Anomaly"|Where-Object{$p.StartsWith("$_\",[StringComparison]::OrdinalIgnoreCase)}|Select-Object -First 1
        $plan["Anomaly\"+$p.Substring($root.Length+1)]=$p
    }
    foreach($d in Get-ChildItem -LiteralPath "$($from.Root)/Anomaly/bin" -Filter *.dll){$plan["Anomaly\bin\$($d.Name)"]=$d.FullName}
    $plan['Anomaly\bin\alsoft.ini']="$($from.Root)\Anomaly\bin\alsoft.ini"
    $plan['Anomaly\fsgame.ltx']="$($from.Root)\Anomaly\fsgame.ltx"
    $bytes=0L; $n=0
    $todo=foreach($e in $plan.GetEnumerator()){
        $to="$assets\$($e.Key)"; $n++
        $s=[IO.FileInfo]::new($e.Value); $bytes+=$s.Length
        $t=[IO.FileInfo]::new($to)
        if(!$t.Exists -or $t.Length -ne $s.Length -or $t.LastWriteTimeUtc -ne $s.LastWriteTimeUtc){[pscustomobject]@{From=$e.Value;To=$to}}
    }
    "library: $n files, $([math]::Round($bytes/1GB,1)) GB, to copy $(@($todo).Count)"
    foreach($d in $todo|ForEach-Object{[IO.Path]::GetDirectoryName($_.To)}|Sort-Object -Unique){$null=[IO.Directory]::CreateDirectory($d)}
    $todo|ForEach-Object -ThrottleLimit 4 -Parallel {[IO.File]::Copy($_.From,$_.To,$true)}
    $null=New-Item -ItemType Directory -Force -Path "$assets/Gamma/profiles/G.A.M.M.A","$assets/Anomaly/appdata"
    [IO.File]::WriteAllText("$assets/Gamma/profiles/G.A.M.M.A/modlist.txt","+clair-library`n")
    [IO.File]::WriteAllLines("$assets/Anomaly/appdata/user.ltx",[string[]]@(Get-GreGammaViewCommands $from))
    # Every pack whose work is inside, by the names its authors gave
    [IO.File]::WriteAllLines("$assets/CREDITS.txt",[string[]](@('S.T.A.L.K.E.R. Anomaly and the G.A.M.M.A. modpack. The library is made of the work of these mods and their authors:','')+@($from.Layers|Sort-Object)))
}
# --- the game
foreach($one in @("$PSScriptRoot/../../sdk/play/gamedata")+$World){ # the scripts of the engine first, the world over them
$source=(Resolve-Path -LiteralPath $one).Path.TrimEnd("\")+"\"
foreach($f in [IO.Directory]::EnumerateFiles($source,'*',[IO.SearchOption]::AllDirectories)){
    $inner=$f.Substring($source.Length)
    if($Without|Where-Object{$inner -like $_}){continue}
    $to="$game\world\gamedata\$inner"
    $s=[IO.FileInfo]::new($f);$t=[IO.FileInfo]::new($to)
    if($t.Exists -and $t.Length -eq $s.Length -and $t.LastWriteTimeUtc -eq $s.LastWriteTimeUtc){continue}
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($to))
    [IO.File]::Copy($f,$to,$true)
}}
Copy-Item -LiteralPath $Engine "$game/$Name.exe" -Force
foreach($d in Get-ChildItem -LiteralPath "$($from.Root)/Anomaly/bin" -Filter *.dll){Copy-Item -LiteralPath $d.FullName $game -Force}
Copy-Item -LiteralPath "$($from.Root)/Anomaly/bin/alsoft.ini" $game -Force
# The runtime of the compiler and DirectX, so that nothing has to be installed before the game
$vs=& "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe" -products '*' -latest -property installationPath
$crt=Get-ChildItem "$vs/VC/Redist/MSVC/*/x64/Microsoft.VC143.CRT" -Directory|Sort-Object FullName|Select-Object -Last 1
if(!$crt){throw 'The runtime of Visual C++ is not found'}
Copy-Item "$($crt.FullName)/*.dll" $game -Force
foreach($d in 'd3dx9_43.dll','d3dx11_43.dll'){Copy-Item -LiteralPath "$env:SystemRoot/System32/$d" $game -Force}
# Mounts by their places inside of the installed game
$mounts=[pscustomobject]@{Descriptor=$from.Descriptor;Archives=@($from.Archives);Loose=@($from.Loose)}
$lines=@(Get-GreMonolithFileSystem $mounts @())
$done=$false;$i=0
$fs=foreach($l in $lines){
    if($l -match '^\$gre_pack_\d+\$'){
        $p=$l.Split('|')[2]
        $root=@("$($from.Root)\Gamma\overwrite")+@($from.Layers|ForEach-Object{"$($from.Root)\Gamma\mods\$_"})+"$($from.Root)\Anomaly"|Where-Object{$p.StartsWith("$_\",[StringComparison]::OrdinalIgnoreCase)}|Select-Object -First 1
        '$gre_pack_'+($i++)+'$ = false|false|assets\Anomaly\'+$p.Substring($root.Length+1)+'|'
    }elseif($l -match '^\$gre_layer_\d+\$'){
        if(!$done){$done=$true
            '$gre_layer_'+($i++)+'$ = true|false|$fs_root$|'+$layer+'\gamedata\|'
            '$gre_layer_'+($i++)+'$ = true|false|$fs_root$|world\gamedata\|'}
    }else{$l}
}
[IO.File]::WriteAllLines("$game/fsgame.ltx",[string[]]$fs)
$null=New-Item -ItemType Directory -Force -Path "$game/appdata"
[IO.File]::WriteAllLines("$game/appdata/user.ltx",[string[]](@(Get-GreGammaUserSettings $from|Where-Object{$_ -notmatch '^\s*(load_last_save|g_god|g_unlimitedammo|time_factor|name|dsr_test\d?|discord_status)\b'})+'keypress_on_start off','rs_screenmode borderless'))
# Nobody sees the health of an enemy unless the player asks for it. The player's own choice lies over this file
$options=@($from.Loose|ForEach-Object{$_+'configs\axr_options.ltx'}|Where-Object{[IO.File]::Exists($_)})[-1]
$latin=[Text.Encoding]::Latin1
$text=[IO.File]::ReadAllText($options,$latin) -replace '(?m)^(\s*video/hud/show_enemy_health\s*=).*?(\r?)$','$1 false$2'
[IO.File]::WriteAllText("$game/world/gamedata/configs/axr_options.ltx",$text,$latin)
# The game speaks the language that was chosen in the installer
$null=New-Item -ItemType Directory -Force -Path "$game/@ru/gamedata/configs"
[IO.File]::WriteAllText("$game/@ru/gamedata/configs/localization.ltx","[string_table]`r`n        font_prefix                      =`r`n        language                         = rus`r`n        no_native_input                  = true`r`n",$latin)
if(Select-String -LiteralPath "$game/fsgame.ltx" -SimpleMatch $from.Root -Quiet){throw 'A path of this machine is left in fsgame.ltx'}
"game: $([math]::Round((Get-ChildItem $game -Recurse -File|Measure-Object Length -Sum).Sum/1GB,2)) GB"
