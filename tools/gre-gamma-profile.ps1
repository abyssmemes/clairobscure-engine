#requires -Version 7.0
# Emit native VFS mount instructions in the calling project's filesystem
# descriptor. Never merge or copy the installation into the project.
function Get-GreGammaProfile([string]$ProfileRoot){
    $source=(Resolve-Path -LiteralPath $ProfileRoot -ErrorAction Stop).Path
    $list="$source/Gamma/profiles/G.A.M.M.A/modlist.txt"
    $layers=@(Get-Content -LiteralPath $list -Encoding utf8 -ErrorAction Stop |
        Where-Object { $_.StartsWith('+') -and $_ -notlike '*_separator' } |
        ForEach-Object { $_.Substring(1) })
    $names=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    if(!$layers.Count){throw "No active layers in $list"}
    $roots=@("$source\Gamma\overwrite")
    foreach($name in $layers){
        if(!$names.Add($name) -or !$name -or $name -in '.','..' -or $name -match '[\\/:=;|]|[^\x20-\x7e]'){
            throw "Invalid, duplicate or unsupported MO2 layer [$name]"
        }
        $dir="$source\Gamma\mods\$name"
        if(![IO.Directory]::Exists($dir)){throw "Absent MO2 layer $dir"}
        $roots+=$dir
    }
    $roots+="$source\Anomaly"
    # Highest priority wins for each virtual archive. Process the surviving
    # packs in Anomaly's fsgame order, then loose files from low to high.
    $packs=@{}
    $loose=[Collections.Generic.List[string]]::new()
    foreach($root in $roots){
        if([IO.Directory]::Exists("$root\gamedata")){$loose.Add("$root\gamedata\")}
        foreach($tree in 'db','gamedata\db'){
            $folder="$root\$tree"
            if(![IO.Directory]::Exists($folder)){continue}
            foreach($path in [IO.Directory]::EnumerateFiles($folder,'*',[IO.SearchOption]::AllDirectories)){
                if($path -notmatch '\.x?db\d*$'){continue}
                $key=$path.Substring($root.Length+1).ToLowerInvariant()
                if(!$packs.ContainsKey($key)){$packs[$key]=$path}
            }
        }
    }
    $order=@('db')
    $descriptor=Get-Content -LiteralPath "$source\Anomaly\fsgame.ltx" -Encoding ascii
    foreach($line in $descriptor){
        if($line -match '^\s*\$arch_dir_\w+\$\s*=[^|]+\|[^|]+\|\s*\$arch_dir\$\s*\|\s*([^\\|\s]+)\\'){
            $order+="db\$($Matches[1])"
        }
    }
    $order+='gamedata\db'
    $archives=foreach($dir in $order){
        $paths=[string[]]@($packs.Keys|Where-Object {
            if($dir -eq 'gamedata\db'){$_.StartsWith('gamedata\db\')}
            else{[IO.Path]::GetDirectoryName($_) -eq $dir}
        })
        [Array]::Sort($paths,[StringComparer]::Ordinal)
        foreach($path in $paths){$packs[$path]}
    }
    if(!$packs.Count -or $archives.Count -ne $packs.Count){throw 'Check Anomaly archive search paths'}
    $loose.Reverse()
    foreach($path in @($archives)+$loose.ToArray()){
        if($path -match '[^\x20-\x7e]|[;=|]' -or $path.Length -ge 256){throw "Unsupported AXR mount path $path"}
    }
    $view=[ordered]@{}
    foreach($root in $roots){
        $userFile="$root\appdata\user.ltx"
        if(![IO.File]::Exists($userFile)){continue}
        # Import only camera values, never execute commands from the player's config.
        foreach($line in [IO.File]::ReadLines($userFile)){
            if($line -notmatch '^\s*(fov|hud_fov)\s+([0-9]+(?:\.[0-9]*)?|\.[0-9]+)\s*$'){continue}
            $key=$Matches[1].ToLowerInvariant()
            $value=[double]::Parse($Matches[2],[Globalization.CultureInfo]::InvariantCulture)
            if(($key -eq 'fov' -and ($value -lt 5 -or $value -gt 180)) -or
               ($key -eq 'hud_fov' -and ($value -lt .25 -or $value -gt .9))){
                throw "Invalid camera setting $key in $userFile"
            }
            $view[$key]=$value
        }
        break
    }
    [pscustomobject]@{Root=$source;Layers=$layers;Archives=$archives;Loose=$loose.ToArray();Descriptor=$descriptor;View=$view}
}

function Get-GreGammaViewCommands($Profile){
    foreach($entry in $Profile.View.GetEnumerator()){
        $entry.Key+' '+$entry.Value.ToString([Globalization.CultureInfo]::InvariantCulture)
    }
}

# Anomaly's character screen stores the choice in axr_options.ltx. The scripts
# read it on fake_start and move the player to the chosen location. Write the
# same choice to the workspace copy, never to the installation.
function Set-GreGammaCharacter($Profile,[string]$Workspace,[Collections.IDictionary]$Choice){
    $source=@($Profile.Loose | ForEach-Object {$_+'configs\axr_options.ltx'} | Where-Object {[IO.File]::Exists($_)})
    if(!$source.Count){throw 'Missing Anomaly axr_options.ltx'}
    $latin=[Text.Encoding]::Latin1
    $lines=[Collections.Generic.List[string]]::new([IO.File]::ReadAllLines($source[-1],$latin))
    $from=$lines.FindIndex({param($line) $line.Trim() -eq '[character_creation]'})
    if($from -lt 0){$lines.Add('[character_creation]');$from=$lines.Count-1}
    $left=[ordered]@{}
    foreach($entry in $Choice.GetEnumerator()){$left[$entry.Key]=$entry.Value}
    for($i=$from+1;$i -lt $lines.Count -and !$lines[$i].TrimStart().StartsWith('[');$i++){
        $key=$lines[$i].Split('=')[0].Trim()
        if($key -and $left.Contains($key)){$lines[$i]="        $key = $($left[$key])";$left.Remove($key)}
    }
    foreach($entry in $left.GetEnumerator()){$lines.Insert($from+1,"        $($entry.Key) = $($entry.Value)")}
    # nobody sees how much health an enemy has, unless the player asks for it in the settings
    for($i=0;$i -lt $lines.Count;$i++){if($lines[$i] -match '^\s*video/hud/show_enemy_health\s*='){$lines[$i]='        video/hud/show_enemy_health      = false'}}
    $configs=[IO.Directory]::CreateDirectory("$Workspace/gamedata/configs").FullName
    [IO.File]::WriteAllLines("$configs/axr_options.ltx",$lines,$latin)
}

# Read-only mounts for the editor, the level importer and the engine. $Above adds
# folders over GAMMA, the last one wins.
# With -Library a game of its own takes only pictures, models, sounds and shaders from GAMMA, $Above stands whole.
function Get-GreGammaMounts($Profile,[string[]]$Above=@(),[switch]$Library){
    $i=0
    if($Library){'$gre_library$ = true|false|on|'}
    foreach($path in $Profile.Archives){'$gre_pack_'+($i++)+'$ = false|false|'+$path+'|'}
    $loose=@($Profile.Loose).Count
    foreach($path in @($Profile.Loose)+$Above){
        if($Library -and $i -eq $loose+@($Profile.Archives).Count){'$gre_library_end$ = false|false|off|'}
        if($path -match '[^\x20-\x7e]|[;=|]'){throw "Unsupported mount path $path"}
        '$gre_layer_'+($i++)+'$ = true|false|'+$path+'|'
    }
}

# fsgame.ltx for our Monolith engine. It writes to its working folder only.
function Get-GreMonolithFileSystem($Profile,[string[]]$Above=@(),[switch]$Library){
    foreach($line in $Profile.Descriptor){
        if($line -match '^\s*\$app_data_root\$'){'$app_data_root$ = true|false|$fs_root$|appdata\';continue}
        if($line -match '^\s*\$game_data\$\s*='){Get-GreGammaMounts $Profile $Above -Library:$Library}
        if($line -match '^\s*\$' -and $line -notmatch '^\s*\$arch_dir'){$line}
    }
}

# The player's own graphics settings without window, network and key binds.
function Get-GreGammaUserSettings($Profile){
    $file=@("$($Profile.Root)\Gamma\overwrite")+@($Profile.Layers|ForEach-Object {"$($Profile.Root)\Gamma\mods\$_"})+"$($Profile.Root)\Anomaly" |
        ForEach-Object {"$_\appdata\user.ltx"} | Where-Object {[IO.File]::Exists($_)} | Select-Object -First 1
    if($file){Get-Content -LiteralPath $file | Where-Object {$_ -notmatch '^\s*(vid_mode|rs_fullscreen|rs_screenmode|rs_v_sync|keypress_on_start|cl_|sv_|mm_|r3_msaa|snd_volume|bind|unbind)'}}
}

function New-GreGammaFileSystem($Profile,[string]$Workspace){
    $workspaceRoot=(Resolve-Path -LiteralPath $Workspace -ErrorAction Stop).Path
    if($workspaceRoot.StartsWith($Profile.Root+'\',[StringComparison]::OrdinalIgnoreCase) -or
       $workspaceRoot -eq $Profile.Root){throw 'Use a separate GRE workspace'}
    $i=0
    $engineData=[IO.Path]::GetFullPath("$PSScriptRoot/../Advanced-X-Ray/Game/CallOfPripyat/gamedata")
    if(![IO.File]::Exists("$engineData/configs/AdvancedXRay.ltx")){throw 'Missing AXR configuration'}
    $mounts=@(
        '$gre_axr_settings$ = true|false|'+$engineData+'\|'
        foreach($path in $Profile.Archives){'$gre_pack_'+($i++)+'$ = false|false|'+$path+'|'}
        foreach($path in $Profile.Loose){'$gre_layer_'+($i++)+'$ = true|false|'+$path+'|'}
        '$gre_gamma$ = false|false|$fs_root$|gamedata\'
    )
    $descriptor=foreach($line in $Profile.Descriptor){
        if($line -match '^\s*\$app_data_root\$'){'$app_data_root$ = true|false|$fs_root$|mfs_userdata\';continue}
        if($line -match '^\s*\$game_data\$\s*='){$mounts}
        if($line -match '^\s*\$' -and $line -notmatch '^\s*\$arch_dir'){$line}
    }
    if(!($descriptor -match '^\$gre_gamma\$')){throw 'Missing Anomaly game_data alias'}
    ";GRE GAMMA $($Profile.Root)"
    $descriptor
}
