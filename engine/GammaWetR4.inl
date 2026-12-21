// Extend the AXR SSS terrain pass before computing the shader cache CRC.
// Interpolate the full G-buffer to the actual SE_R2_NORMAL_LQ material.
// r_dtex_range changes with resolution, FOV and quality. R4 binds its
// reciprocal in parallax.z, so no separate CPU distance policy is needed.
namespace GammaWetR4 {
static const char* ground=R"wet(
uniform float4 gammaWetShape;    // enabled, scale, coverage, hardness
uniform float4 gammaWetResponse; // gloss, film, ripple amplitude, relief
float gammaFilm(float3 viewNormal, float exposure) {
    float up = mul((float3x3)m_inv_V, viewNormal).y;
    return gammaWetResponse.y * saturate(rain_params.y) * saturate(exposure) * saturate(up);
}
)wet";
static bool terrain(const DWORD* bytes,UINT length,std::string& source,bool distant){
    source.assign(reinterpret_cast<const char*>(bytes),length);
    auto replace=[&](const char* token,const char* value){
        const auto pos=source.find(token);
        if(pos==std::string::npos)return false;
        source.replace(pos,strlen(token),value);
        return true;
    };
    if(distant){
        // The LQ blender uses impl_flat, not the unused terrain_low shader.
        // Keep the stock texture declarations and add just one mask read.
        if(!replace("Texture2D s_puddles_mask;",(std::string("Texture2D s_puddles_mask;\n")+ground).c_str()))return false;
        return replace("// hemi, sun, material",R"wet(
#ifndef USE_TDETAIL
    [branch] if (gammaWetShape.x > 0.5f && gammaWetResponse.y > 0 && rain_params.y > 0) {
        float exposure = 1.0f - s_puddles_mask.Sample(smp_base, I.tcdh.xy).r;
        G = max(G, gammaFilm(normalize(N), exposure));
    }
#endif
    // hemi, sun, material)wet");
    }
    // With stock puddles off, keep their texture fetches behind a uniform
    // branch. With them on, retain stock shading until the profile takes over.
    if(!replace("#ifdef SSFX_PUDDLES",(std::string(ground)+R"wet(
Texture2D s_puddles_perlin;
#ifndef SSFX_PUDDLES
    #define GAMMA_PROFILE_PUDDLES
    #define SSFX_PUDDLES
#endif
#ifdef SSFX_PUDDLES)wet").c_str()))return false;
    return replace("float4 C = s_base.Sample(smp_base, I.tcdh.xy);",R"wet(
    float4 C = s_base.Sample(smp_base, I.tcdh.xy);
    float3 farBase = C.rgb;
    bool wetProfile = gammaWetShape.x > 0.5f;
    float fade = wetProfile ? smoothstep(0.68f, 0.96f, length(I.position.xyz) * parallax.z) : 0;
    float PuddlesMask = 0;
#ifdef GAMMA_PROFILE_PUDDLES
    [branch] if (wetProfile)
#endif
        PuddlesMask = 1.0f - s_puddles_mask.Sample(smp_base, I.tcdh.xy).r;
    float film = gammaFilm(Nw, PuddlesMask);
    float3 farPos = I.position.xyz + Nw * def_virtualh * 0.5f;
    // A large tile can still use HQ while most of its pixels are far away.
    [branch] if (fade >= 1.0f)
        return pack_gbuffer(float4(Nw,C.w), float4(farPos,0.95f), float4(farBase,max(0.001f,film)));
    )wet")
    && replace("mask /= dot(mask, 1.0);",R"wet(
    float weight = dot(mask, 1.0);
    mask = weight > 1e-5f ? mask / max(1e-5f,weight) : float4(1,0,0,0);)wet")
    && replace("if (p.position.z >= ssfx_terrain_pom.y)","if (p.position.z >= ssfx_terrain_pom.y || !any(tc_step))")
    && replace("rcp(lerp(ssfx_terrain_pom.x, TERRAIN_POM_STEPS_MIN, view_angle))",
               "rcp(max(1.0f, lerp(ssfx_terrain_pom.x, TERRAIN_POM_STEPS_MIN, view_angle)))")
    && replace("float PuddlesMask = 1.0f - s_puddles_mask.Sample(smp_base, I.tcdh).r;", "")
    && replace("float2 tc_step = _step * viewdir * ssfx_terrain_pom.z * dist_att;",R"wet(
    float relief = wetProfile ? gammaWetResponse.w : 1.0f;
    float2 tc_step = _step * viewdir * ssfx_terrain_pom.z * dist_att * relief;
    float puddles = 0;
    float3 ripplesNormal = float3(0,0,0);)wet")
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
    } else {
        puddles *= SlopeMask * PuddlesMask;
    })wet")
    && replace("float3 ripplesNormal = normalize(float3(WN0.xy + WN1.xy, WN0.z * WN1.z)) * 2.0f - 1.0f;",R"wet(
    float3 wave = float3(WN0.xy + WN1.xy, WN0.z * WN1.z);
    float waveEnergy = dot(wave,wave);
    ripplesNormal = waveEnergy > 1e-8f ? wave * rsqrt(max(1e-8f,waveEnergy)) * 2.0f - 1.0f : 0;
    )wet")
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
    && replace("eyeVec * (d1 / min(d2, -0.3f))","eyeVec * (relief * d1 / min(d2, -0.3f))")
    && replace("// Send Pack",R"wet(
    if (fade > 0) {
        Ne = normalize(lerp(Ne,Nw,fade));
        offset_pos = lerp(offset_pos,farPos,fade);
        C.rgb = lerp(C.rgb,farBase,fade);
        G = lerp(G,max(0.001f,film),fade);
    }
    // Send Pack)wet");
}
}
