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
