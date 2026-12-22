#requires -Version 7.0
# Visual-only layer for an isolated GRE test. No MO2 injection or writes to its profile.
function Mount-GreGammaVisuals([string]$ProfileRoot,[string]$Scratch){
    $source=(Resolve-Path -LiteralPath $ProfileRoot).Path
    $list="$source/Gamma/profiles/G.A.M.M.A/modlist.txt"
    $active=@(Get-Content -LiteralPath $list | Where-Object { $_.StartsWith('+') } | ForEach-Object { $_.Substring(1) })
    $layers=Import-Csv "$PSScriptRoot/../design/gamma-audit/mods.csv"
    $db="$source\Anomaly\db"
    foreach($pack in Import-Csv "$PSScriptRoot/../design/gamma-audit/archives.csv"){
        if($pack.MO2_ID -eq 550 -and $pack.Archive -match '^db/(textures/|levels/level_zaton\.)' -and
            !(Test-Path -LiteralPath "$source/Anomaly/$($pack.Archive)" -PathType Leaf)){throw "Missing $($pack.Archive)"}
    }
    $mounts=@('$gre_visual_db$ = false|false|'+$db+'\|')
    $paths=@{}
    $previous=$active.Count
    foreach($id in 322,321,35,31,30){
        $layer=($layers | Where-Object ID -eq $id).Layer
        $index=[Array]::IndexOf($active,$layer)
        if($index -lt 0 -or $index -ge $previous){throw "Refresh GAMMA audit for layer $id"}
        $previous=$index
        $path="$source\Gamma\mods\$layer\gamedata"
        if(!(Test-Path -LiteralPath $path -PathType Container)){throw "Missing $path"}
        $mounts+='$gre_visual_'+$id+'$ = true|false|'+$path+'\|'
        $paths[$id]=$path
    }
    $fs="$Scratch/gre.play.ltx"
    $lines=foreach($line in Get-Content -LiteralPath $fs){
        if($line.StartsWith('$gre_base$')){$mounts[0]}
        $line
        if($line.StartsWith('$gre_base$')){$mounts[1..($mounts.Count-1)]}
    }
    if($mounts -match '[^\x20-\x7e]|[;]'){throw 'GRE requires ASCII mount paths'}
    Set-Content -LiteralPath $fs -Value $lines -Encoding ascii
    # The stock hands OGF binds the SPAS slot by path, not by section.
    # Point only that OMF slot at Firebreath's clips, inside this workspace.
    $hand=[IO.Directory]::CreateDirectory("$Scratch/gamedata/meshes/dynamics/weapons/wpn_spas12")
    $motion="$($paths[322])/meshes/anomaly_weapons/hud_hands_animation/wpn_spas12_hand_hud_animation.omf"
    $null=New-Item -ItemType HardLink -Path "$($hand.FullName)/wpn_hand_spas12_hud_animation.omf" -Target $motion
    $bindings=foreach($line in Get-Content -LiteralPath "$($paths[322])/configs/items/weapons/w_spas12.ltx"){
        if($line -match '^\s*\[(.+?)\]'){$inHud=$Matches[1] -eq 'wpn_spas12_hud'}
        if($inHud -and $line -match '^\s*(item_(visual|position|orientation)|hands_(position|orientation)(_16x9)?|aim_hud_offset_(rot|pos)(_16x9)?|fire_(bone|point)|anm_(show|hide|bore|idle|idle_aim|idle_moving|shots|open|add_cartridge|close))\s*='){
            $line.Trim()
        }
    }
    @('![wpn_spas12_hud]')+$bindings+@('anm_idle_sprint = wpn_spas12_new_sprint, idle','anm_reload = wpn_spas12_new_load, idle') |
        Set-Content -LiteralPath "$Scratch/gamedata/configs/mod_system_gre_visual.ltx" -Encoding ascii
    $atmo="$($paths[31])/configs/environment"
    $target=[IO.Directory]::CreateDirectory("$Scratch/gamedata/configs/environment/weathers").FullName
    Set-Content -LiteralPath "$Scratch/gamedata/configs/mod_advancedxray_visual.ltx" -Value @('![environment]','sun_dir_mode = 1') -Encoding ascii
    $angles=@{}
    foreach($line in Get-Content -LiteralPath "$atmo/sun_positions.ltx"){
        if($line -match '^\[(\d\d):'){$hour=[int]$Matches[1];$angles[$hour]=@{}}
        if($line -match '^\s*sun_(longitude|altitude)\s*=\s*([-\d.]+)'){$angles[$hour][$Matches[1]]=[double]$Matches[2]}
    }
    # Native CEnvDescriptor requires two angles in every time key. Anomaly
    # takes them from a separate table. Keep AXR's sky hemisphere convention.
    foreach($cycle in 'w_rain1','w_partly1','w_clear1','w_foggy1'){
        $out=foreach($line in Get-Content -LiteralPath "$atmo/weathers/$cycle.ltx"){
            if($line -match '^\[(\d\d):(\d\d):(\d\d)\]'){
                $hour=[int]$Matches[1]
                $fraction=([int]$Matches[2]*60+[int]$Matches[3])/3600.0
                $angle=$angles[$hour]
                $next=$angles[(1+$hour)%24]
                if($angle.Count -ne 2 -or $next.Count -ne 2){throw "Missing solar position at $line"}
                $delta=(($next.altitude-$angle.altitude+540)%360)-180
                $line
                "sun_altitude = $($angle.altitude+$fraction*$delta)"
                "sun_longitude = $(-[math]::Max(.01,[math]::Abs($angle.longitude+($next.longitude-$angle.longitude)*$fraction)))"
            }elseif($line -match '^\s*sun\s*=\s*(\w+)'){
                if($Matches[1] -eq 'none'){'sun ='}else{"sun = gre_atmo_$($Matches[1])"}
            }elseif($line -match '^\s*wind_velocity\s*=\s*([\d.]+)'){
                "wind_velocity = $([double]$Matches[1]/100)"
            }elseif($line -notmatch '^\s*(ambient|sun_altitude|sun_longitude)\s*='){
                $line
            }
        }
        Set-Content -LiteralPath "$target/gre_atmo_$cycle.ltx" -Value $out -Encoding ascii
    }
    # Use the existing DLTX reader to add named flare definitions. Keep
    # original level weather and sounds available to the scripted campaign.
    $suns=(Get-Content -LiteralPath "$atmo/suns.ltx") -replace '^\s*\[','[gre_atmo_'
    Set-Content -LiteralPath "$target/../mod_suns_gre.ltx" -Value $suns -Encoding ascii
    # Same two-layer height function as the installed SSFX. The AXR version
    # takes these three settings as macros instead of a uniform.
    $fog=@(Get-Content -LiteralPath "$source/Anomaly/appdata/user.ltx" | Where-Object {$_ -match '^ssfx_fog\s+'})
    if($fog.Count -ne 1 -or $fog[0] -notmatch '^ssfx_fog\s+\(([\d.]+),\s*([\d.]+),\s*([\d.]+),\s*[\d.]+\)\s*$'){
        throw 'Missing GAMMA ssfx_fog settings'
    }
    $height,$density,$sun=[double]$Matches[1],[double]$Matches[2],[double]$Matches[3]
    if($height -lt 1 -or $height -gt 20 -or $density -gt 5 -or $sun -gt 1){throw 'Invalid GAMMA fog settings'}
    $shaders=[IO.Directory]::CreateDirectory("$Scratch/gamedata/shaders/r3").FullName
    @("#define G_FOG_HEIGHT $height","#define G_FOG_HEIGHT_DENSITY $density",
        "#define G_FOG_SUNCOLOR_INTENSITY $sun",'#define G_FOG_HEIGHT_INTENSITY 1.0f',
        '#define G_FOG_USE_SCATTERING') | Set-Content -LiteralPath "$shaders/settings_screenspace_FOG.h" -Encoding ascii
    @('r2_aa_mode opt_smaa','r2_smaa_quality st_aa_ultra','r3_lowland_fog_type st_screen_space_shaders','r4_screen_space_shaders on','r4_ss_flora_fix on','r4_ss_sky_debanding on',
        'r4_ss_puddles on','ssfx_terrain_pom (12,20,0.04,1)','r4_ss_fog on','r4_ss_shadows on','r4_ss_new_gloss on','r2_detail_bump on',
        'r__detail_density 0.30','r__detail_radius 110','r__tf_aniso 16','r2_sun_details on',
        'r2_sun_lumscale 2.2','r2_sun_lumscale_amb 0.7','r2_sun_lumscale_hemi 0.8') |
        Add-Content -LiteralPath "$Scratch/mfs_userdata/gamma-gre.ltx" -Encoding ascii
}
