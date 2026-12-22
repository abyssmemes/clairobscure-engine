#requires -Version 7.0
function Get-GreShaderReference([string]$ProfileRoot,[string[]]$inputFiles){
    $root=Split-Path $PSScriptRoot
    $dir=(Resolve-Path -LiteralPath "$ProfileRoot/Gamma").Path
    $list="$dir/profiles/G.A.M.M.A/modlist.txt"
    $audit=Import-Csv "$root/design/gamma-audit/r3.csv"
    $layers=Import-Csv "$root/design/gamma-audit/mods.csv"
    $active=@(Get-Content -LiteralPath $list | Where-Object { $_.StartsWith('+') } | ForEach-Object { $_.Substring(1) })
    foreach($name in $inputFiles){
        $rel="gamedata/shaders/r3/$name"
        $id=($audit | Where-Object Path -eq $rel).MO2_ID
        $expected=($layers | Where-Object ID -eq $id).Layer
        $winner=$active | Where-Object { [IO.File]::Exists("$dir/mods/$_/$rel") } | Select-Object -First 1
        if(!$winner -or $winner -ne $expected -or [IO.File]::Exists("$dir/overwrite/$rel")){
            throw "Changed MO2 shader provider for $name, refresh the audit"
        }
        "$dir/mods/$winner/$rel"
    }
}

# Reuse the original AXR ray code in the isolated check. Only the comparison
# draw writes packed measurements. Both passes use the same real G-buffer.
function New-GreTreeComparison([string]$scratch){
    $r3="$PSScriptRoot/../Advanced-X-Ray/Game/CallOfPripyat/gamedata/shaders/r3"
    $axr=[IO.File]::ReadAllText("$r3/ssfx_ssr.ps")
    $rays=[IO.File]::ReadAllText("$r3/screenspace_reflections.h")
    $start=$rays.IndexOf('float4 SSFX_ssr_fast_ray(')
    if($start -lt 0 -or !$axr.Contains('// Accumulation') -or !$axr.Contains('float4 main(p_screen I)')){
        throw 'Missing AXR reflection source'
    }
    $reference=$rays.Substring($start).Replace('SSFX_ssr_fast_ray','greReferenceRay').Replace('SSFX_ScreenSpaceReflections','greReferenceTrace')
    $measure=@"
    if(gammaSSR.z>.5f){
        bool road=ssr_setup.y<.01f;
        if(road){
            if(P.z<=1.3f || hitPoint.z<10 || !all(hitPoint.xy) || ssr_result.a<=.01f)return 0;
            float4 object=SSFX_get_position(hitPoint.xy,0);
            if(abs(gbuf_unpack_mtl(object.w)-MAT_FLORA)>.04f)return 0;
        }else if(abs(mtl-MAT_FLORA)>.04f || P.z<2 || P.z>250)return 0;
        float4 reference=0;
        greReferenceTrace(I.tc0,float4(P,mtl),N,gloss,reference,0);
        float3 w=float3(.2126,.7152,.0722);
        float scale=road?4:32;
        return float4(dot(ssr_result.rgb,w)*ssr_result.a*scale,
                      dot(reference.rgb,w)*reference.a*scale,P.z/250,1);
    }
"@
    $dir=[IO.Directory]::CreateDirectory("$scratch/gamedata/shaders/r3").FullName
    [IO.File]::WriteAllText("$dir/gre_reference_ray.h",$reference)
    [IO.File]::WriteAllText("$dir/gre_tree_measure.h",$measure)
    $axr=$axr.Replace('float4 main(p_screen I)','#include "gre_reference_ray.h"'+[Environment]::NewLine+'float4 main(p_screen I)')
    [IO.File]::WriteAllText("$dir/ssfx_ssr.ps",$axr.Replace('// Accumulation','#include "gre_tree_measure.h"'+[Environment]::NewLine+'// Accumulation'))
}

# Compare temporal stages on the same opaque world pixels, using exactly the
# same current ray, depth, previous colour and matrices. No HUD or sky samples.
function New-GreSsrComparison([string]$ProfileRoot,[string]$scratch){
    $file=Get-GreShaderReference $ProfileRoot 'ssfx_ssr.ps'
    $gamma=[IO.File]::ReadAllText($file)
    $axr=[IO.File]::ReadAllText("$PSScriptRoot/../Advanced-X-Ray/Game/CallOfPripyat/gamedata/shaders/r3/ssfx_ssr.ps")
    function Get-TemporalBlock([string]$src,[string]$first,[string]$last){
        $a=$src.IndexOf($first)
        $b=$src.IndexOf($last)
        if($a -lt 0 -or $b -le $a){throw "Unrecognised reflection shader at $first"}
        $src.Substring($a,$b-$a)
    }
    $legacy=Get-TemporalBlock $axr 'float3 prev = ssr_image.Sample(' 'return float4(ssr_result);'
    $modern=Get-TemporalBlock $gamma 'float3 Hit_Pv =' 'return float4(lerp(ssr_result.rgb, prev.rgb, weight ), 1.0f);'
    $result=@"
    if(gammaSSR.z>0.5f){
        float2 hitUV=hitPoint.xy;
        if(ssr_setup.z<=0 || P.z<=1.3f || gloss<0.1f || ssr_result.a<.02f ||
           !all(hitUV>0) || !all(hitUV<1))return 0;
        float HitDepth=s_position.SampleLevel(smp_nofilter,hitUV,0).z;
        if(!(HitDepth>1.3f))return 0;
        float3 original=ssr_result.rgb;
        float3 filtered=gammaTemporal(ssr_result,P,tc,hitPoint).rgb;
        float3 legacy,modern;
        {
            $legacy
            legacy=ssr_result.rgb;
        }
        ssr_result.rgb=original;
        {
            float HUD_mask=1.0f;
            float3 Motion_Vectors=0;
            float4 GlossData=float4(0,0,0,gloss);
            $modern
            modern=lerp(ssr_result.rgb,prev.rgb,weight);
        }
        // Stationary camera. Compare at the same texel to avoid using R4's
        // own rejection decision as the reference for a moving edge.
        float thenZ=gammaOldDepth(hitUV);
        bool moved=abs(P.z-gammaOldDepth(tc))<0.02f && abs(HitDepth-thenZ)>.5f &&
                   thenZ>1.3f && min(thenZ,HitDepth)<9.0f;
        float3 avg=float3(.3333333f,.3333333f,.3333333f);
        return float4(dot(abs(filtered-original),avg),dot(abs(legacy-original),avg),
                      dot(abs(modern-original),avg),moved?1.f:.5f);
    }
"@
    $dir=[IO.Directory]::CreateDirectory("$scratch/gamedata/shaders/r3").FullName
    if(!$axr.Contains('// Accumulation')){throw 'Missing AXR SSR stage'}
    [IO.File]::WriteAllText("$dir/gre_ssr_compare.h",$result)
    [IO.File]::WriteAllText("$dir/ssfx_ssr.ps",$axr.Replace('// Accumulation','#include "gre_ssr_compare.h"'+[Environment]::NewLine+'// Accumulation'))
}

# Compare the actual material film before rain_apply_gloss, using a shared
# G-buffer, light, wetness accumulator and rain depth map. No first person
# pixels are admissible. The isolated run disables splash and runoff, leaving
# the RGB normal output unused by R4. Alpha is still drawn as usual.
function New-GreRainComparison([string]$ProfileRoot,[string]$scratch){
    $paths=@(Get-GreShaderReference $ProfileRoot @('rain_patch_normal.ps','shadow.h'))
    $r3="$PSScriptRoot/../Advanced-X-Ray/Game/CallOfPripyat/gamedata/shaders/r3"
    $axr=[IO.File]::ReadAllText("$r3/rain_patch_normal.ps")
    $gamma=[IO.File]::ReadAllText($paths[0])
    function Get-RainCode([string]$body,[string]$pattern){
        $hits=[regex]::Matches($body,$pattern)
        if($hits.Count -ne 1){throw "Unrecognised rain code $pattern"}
        $hits[0].Value
    }
    # The two reference shaders share a four tap lookup. Do not assume
    # that remains true if the profile or the base renderer is updated.
    foreach($pattern in 'float4\s+test\s*\(float4 tc, float2 offset\)[^}]+}','float shadow_rain\([^}]+}'){
        $a=Get-RainCode ([IO.File]::ReadAllText("$r3/shadow.h")) $pattern
        $b=Get-RainCode ([IO.File]::ReadAllText($paths[1])) $pattern
        if(($a -replace '\s','') -cne ($b -replace '\s','')){throw 'Rain projection changed'}
    }
    function Get-FilmCode([string]$source,[string]$output){
        $hud=Get-RainCode $source 'float HUD_Attenuation\s*=[^;]+;'
        $hud=$hud.Replace('s_hud_mask.Sample(smp_nofilter, tc).b','0.0f')
        $body=Get-RainCode $source 'float Gloss = [\s\S]+?(?=return float4\( _N.xyz, Gloss \);)'
        $sample=Get-RainCode $source 'float Cover = shadow_rain\([^;]+;'
        $state=Get-RainCode $source 'float Wetness\s*=[^;]+;[\s\S]*?float RainInt\s*=[^;]+;'
        # Keep the R4 injection point unique even if source formatting changes.
        $state=$state -creplace '\bRainInt\b','referenceRain'
        $body=$body -creplace '\bRainInt\b','referenceRain'
        $weights=Get-RainCode $source 'float3 weights = WorldN.xyz[^;]+;'
        @"
        {
            $sample
            $state
            $weights
            $hud
            $body
            $output = Gloss;
        }
"@
    }
    $compare=@"
    if (gammaProfile && !any(gammaWetObjects.yz)) {
        float legacy, modern;
        $(Get-FilmCode $axr 'legacy')
        $(Get-FilmCode $gamma 'modern')
        _N = float3(legacy,modern,(!is_terrain && !is_flora && p_len>=1.3f && p_len<3.0f)?2.0f:0.0f);
    }
"@
    $dir=[IO.Directory]::CreateDirectory("$scratch/gamedata/shaders/r3").FullName
    $anchor=Get-RainCode $axr 'float RainInt = clamp\([^;]+;'
    [IO.File]::WriteAllText("$dir/rain_patch_normal.ps",$axr.Replace($anchor,$compare+[Environment]::NewLine+$anchor))
}

function Test-GreRainComparison([string]$dir){
    $rows=@(Get-ChildItem $dir -File -Filter '*.log' | Select-String 'GRE rain comparison' | ForEach-Object {
        if($_.Line -notmatch 'y=([-\d.]+) rain=([\d.]+) wet=([\d.]+) strength=([\d.]+) count=(\d+) invalid=(\d+) axr=([\d.]+) gamma=([\d.]+) r4=([\d.]+)'){throw $_.Line}
        if([int]$Matches[6]){throw $_.Line}
        if([int]$Matches[5] -gt 36000){
            [pscustomobject]@{Y=[double]$Matches[1];Rain=[double]$Matches[2];Wet=[double]$Matches[3];Strength=[double]$Matches[4];AXR=[double]$Matches[7];Gamma=[double]$Matches[8];R4=[double]$Matches[9]}
        }
    })
    foreach($side in 'deck','shelter'){
        $site=@($rows | Where-Object { [math]::Abs($_.Y-$(if($side -eq 'deck'){3.61}else{.31})) -lt .15 })
        $disabled=@($site | Where-Object { $_.Strength -eq 0 -and $_.Wet -lt .51 })
        $half=@($site | Where-Object Strength -eq .5)
        if($disabled.Count -lt 10 -or $half.Count -lt 10){throw "Missing $side samples ($($rows.Count) valid frames, $($site.Count) here)"}
        if(($disabled.R4|Measure-Object -Maximum).Maximum -gt .0001){throw 'Disabled gloss still active'}
        foreach($wet in .25,.75){
            foreach($rain in 1,0){
                $series=@($site|Where-Object {$_.Rain -eq $rain -and $_.Strength -eq 1 -and $_.Wet -ge $wet-.005 -and $_.Wet -lt $wet+.06})
                if($series.Count -lt 55){throw "Incomplete $side $wet $rain series $($series.Count)"}
                $first=$series[0];$last=$series[-1]
                Write-Host "$side rain=$rain wet=$($first.Wet) -> $($last.Wet) AXR=$($first.AXR) -> $($last.AXR) GAMMA=$($first.Gamma) -> $($last.Gamma) R4=$($first.R4) -> $($last.R4)"
                if($rain){$peak=$last}
                else{
                    if([math]::Abs($peak.Wet-$first.Wet-.000425) -gt .00001){throw 'Rain stop reset the wetness accumulator'}
                    if($side -eq 'deck'){
                        $jump=1-$first.R4/$peak.R4
                        $stock=1-$first.AXR/$peak.AXR
                        Write-Host ('Rain stop, AXR {0:P2}, R4 {1:P2}' -f $stock,$jump)
                        if($jump -lt 0 -or $jump -gt .025 -or $stock -lt .20){throw 'Discontinuous rain film or invalid reference'}
                    }
                }
                $step=if($rain){.000775}else{-.000425}
                if([math]::Abs($last.Wet-$first.Wet-$step*($series.Count-1)) -gt .001){throw 'Unexpected rain accumulation rate'}
                foreach($frame in $series){
                    if([math]::Abs($frame.AXR-$frame.Gamma) -gt .0002){throw 'Unexpected difference between stock and GAMMA film'}
                    if($side -eq 'shelter' -and $frame.R4 -gt .001){throw 'Roof leaks'}
                }
                if($side -eq 'deck'){
                    if($first.R4 -lt .02 -or ($last.R4-$first.R4)*[math]::Sign($step) -lt .001){throw 'Open deck response missing'}
                    if($first.Gamma -lt .02){throw 'Missing reference film'}
                }
            }
        }
        foreach($sample in $half){
            $scaled=$sample.R4/$sample.Wet
            if($side -eq 'deck' -and ($scaled -lt .070 -or $scaled -gt .085)){throw 'Wrong half strength on deck'}
            if($side -eq 'shelter' -and $sample.R4 -gt .001){throw 'Roof leaks at half strength'}
        }
    }
}
