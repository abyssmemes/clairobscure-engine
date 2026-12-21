// Extend the AXR SSS terrain pass before computing the shader cache CRC.
// The low-detail blender has no height or puddle textures.
namespace GammaWetR4 {
static bool terrain(const DWORD* bytes,UINT length,std::string& source){
    source.assign(reinterpret_cast<const char*>(bytes),length);
    auto replace=[&](const char* token,const char* value){
        const auto pos=source.find(token);
        if(pos==std::string::npos)return false;
        source.replace(pos,strlen(token),value);
        return true;
    };
    // With stock puddles off, keep their texture fetches behind a uniform
    // branch. With them on, retain stock shading until the profile takes over.
    return replace("#ifdef SSFX_PUDDLES",R"wet(
uniform float4 gammaWetShape;    // enabled, scale, coverage, hardness
uniform float4 gammaWetResponse; // gloss, film, ripple amplitude, relief
Texture2D s_puddles_perlin;
#ifndef SSFX_PUDDLES
    #define GAMMA_PROFILE_PUDDLES
    #define SSFX_PUDDLES
#endif
#ifdef SSFX_PUDDLES)wet")
    && replace("mask /= dot(mask, 1.0);","mask /= max(1e-5f, dot(mask, 1.0));")
    && replace("float2 tc_step = _step * viewdir * ssfx_terrain_pom.z * dist_att;",R"wet(
    bool wetProfile = gammaWetShape.x > 0.5f;
    float relief = wetProfile ? gammaWetResponse.w : 1.0f;
    float2 tc_step = _step * viewdir * ssfx_terrain_pom.z * dist_att * relief;
    float puddles = 0;
    float3 ripplesNormal = float3(0,0,0);
    float film = 0;)wet")
    && replace("float wetness_f = saturate(rain_params.y)",R"wet(
#ifdef GAMMA_PROFILE_PUDDLES
    [branch] if (wetProfile) {
#endif
    float wetness_f = saturate(rain_params.y))wet")
    && replace("float puddles = saturate(height_str","puddles = saturate(height_str")
    && replace("puddles *= SlopeMask * PuddlesMask;",R"wet(
    [branch] if (wetProfile) {
        float moisture = saturate(wetness_f) * saturate(PuddlesMask);
        float noise = s_puddles_perlin.Sample(smp_base, I.tcdh.xy * (15.0f / max(0.2f, gammaWetShape.y))).r;
        float coverage = gammaWetShape.z * moisture;
        float edge = max(0.003f, (1.0f - gammaWetShape.w) * 0.3f);
        float pool = smoothstep(0.0f, edge, coverage - noise);
        puddles = saturate(puddles * SlopeMask * pool * PuddlesMask);
        film = gammaWetResponse.y * moisture * saturate(N.y);
    } else {
        puddles *= SlopeMask * PuddlesMask;
    })wet")
    && replace("float3 ripplesNormal = normalize","ripplesNormal = normalize")
    && replace("float3 ripplesNormal = 0;", "ripplesNormal = 0;")
    && replace("N_refra = ripplesNormal.xy;",R"wet(
    if (wetProfile) ripplesNormal *= gammaWetResponse.z;
    N_refra = ripplesNormal.xy;)wet")
    && replace(" * G_PUDDLES_REFRACTION_INTENSITY;",R"wet( * G_PUDDLES_REFRACTION_INTENSITY;
#ifdef GAMMA_PROFILE_PUDDLES
    }
#endif
)wet")
    && replace("G = max(G, puddles * 0.4f);",R"wet(
    G = max(G, wetProfile ? max(film, puddles * gammaWetResponse.x) : puddles * 0.4f);)wet")
    && replace("eyeVec * (d1 / min(d2, -0.3f))","eyeVec * (relief * d1 / min(d2, -0.3f))");
}
}
