// Keep AXR's ray march, material/fog response, sky lookup and two blur passes.
// The profile reprojects a static receiver into the main view's last depth
// buffer. No additional full-screen resources or motion-vector pass.
namespace GammaSsrR4 {
static const char* history=R"ssr(
float gammaHistoryWeight(float expected, float observed, float alpha, float lastAlpha,
                         float2 travel, float weight) {
    float tolerance = max(0.045f, expected * 0.018f);
    float surface = 1.0f - smoothstep(tolerance * 0.4f, tolerance, abs(expected - observed));
    float confidence = 1.0f - smoothstep(0.015f, 0.09f, abs(alpha - lastAlpha));
    return weight * surface * confidence * saturate(lastAlpha * 64.0f)
        * (1.0f - smoothstep(0.025f, 0.12f, length(travel)));
}
)ssr";
// At half resolution the active image occupies the top-left quarter.
// D3D's sampler clamp alone still reads the unused part of the RT.
static bool edges(const DWORD* bytes,UINT length,std::string& source,bool blur){
    source.assign(reinterpret_cast<const char*>(bytes),length);
    const char* token=blur?"I.tc0 + (offset * (r - 1.0f) * buffer_pixel_size)":"I.tc0 * (1.0 / ssr_setup.x)";
    auto at=source.find(token);
    if(at==std::string::npos || source.find("uniform float4 ssr_setup")==std::string::npos)return false;
    source.replace(at,strlen(token),std::string("clamp(")+token+
        ",0.5f / screen_res.xy,(floor(screen_res.xy / ssr_setup.x + 0.499f) - 0.5f) / screen_res.xy)");
    return true;
}
static bool adapt(const DWORD* bytes, UINT length, std::string& source){
    source.assign(reinterpret_cast<const char*>(bytes),length);
    const auto start=source.find("float3 prev = ssr_image.Sample(");
    if(start==std::string::npos || source.find("float4x4 m_previous;")==std::string::npos ||
       source.find("SSFX_ScreenSpaceReflections(I.tc0,")==std::string::npos ||
       source.find("s_prev_pos")!=std::string::npos)return false;
    source.insert(start,R"ssr(
    [branch] if (gammaSSR.x > 0.5f) {
        ssr_result.a = saturate(ssr_result.a * gammaSSR.y);
        if (!(ssr_result.a > 0.0f)) return 0;
        // No reliable previous pose for the weapon or a secondary viewport.
        if (!(ssr_setup.z > 0.0f) || P.z <= 1.3f) return ssr_result;
        float4 prior = mul(m_previous, float4(P,1.0f));
        if (!(prior.w > 0.0f)) return ssr_result;
        float2 uv = float2(0.5f,-0.5f) * prior.xy / prior.w + 0.5f;
        float2 inset = 0.5f * ssr_setup.x / screen_res.xy;
        if (!all(uv >= inset) || !all(uv <= 1.0f - inset)) return ssr_result;
#ifndef USE_MSAA
        float depth = s_prev_pos.SampleLevel(smp_nofilter,uv,0).z;
#else
        float depth = s_prev_pos.Load(int2(uv * screen_res.xy),0).z;
#endif
        if (!(depth > 1.3f)) return ssr_result;
        float4 old = ssr_image.SampleLevel(smp_rtlinear,uv / ssr_setup.x,0);
        float w = gammaHistoryWeight(prior.w,depth,ssr_result.a,old.a,uv-tc,ssr_setup.z);
        // Reject sudden changes of the reflected scene, even on a static receiver.
        float3 limit = 0.06f + ssr_result.rgb * 0.35f;
        ssr_result.rgb += clamp(old.rgb - ssr_result.rgb,-limit,limit) * w;
        return ssr_result;
    }
    )ssr");
    source.insert(0,std::string(R"ssr(
uniform float4 gammaSSR;
#ifndef USE_MSAA
Texture2D s_prev_pos;
#else
Texture2DMS<float4,MSAA_SAMPLES> s_prev_pos;
#endif
)ssr")+history);
    return true;
}
}
