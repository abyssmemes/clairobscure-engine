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
// The AXR rain pass adds 0.8 * alpha to gloss. A shiny object must
// still obey the rain shadow. Terrain owns its own film and ripple normals.
static const char* rainResponse=R"wet(
float gammaRainFilm(float wet, float rain, float visibility, float up, float distanceM,
                    float rangeM, float gloss, bool terrain, bool foliage, float strength) {
    if (terrain || foliage) return 0;
    float visible = saturate(visibility) * smoothstep(1.0f,1.3f,distanceM);
    float reach = max(1.0f,rangeM);
    float attenuation = 1.0f - smoothstep(reach * 0.8f, reach, distanceM);
    float film = saturate(strength) * saturate(wet) * visible * attenuation * saturate(up * 1.5f);
    return min(film * (0.15f + 0.05f * saturate(rain)), (1.0f - saturate(gloss)) * 1.25f);
}
)wet";
static bool rain(const DWORD* bytes,UINT length,std::string& source){
    source.assign(reinterpret_cast<const char*>(bytes),length);
    if(!GammaScatterR4::includeOne(bytes,source,"rain_patch_normal.ps"))return false;
    // The stock four jittered taps can span several metres at the default
    // rain-map resolution. Use one hardware PCF lookup at the receiver instead.
    // Remove the legacy half-texel translation in m_shadow for this path only.
    auto at=source.find("float Cover = shadow_rain(");
    if(at==std::string::npos)return false;
    source.replace(at,strlen("float Cover = "),R"wet(
    bool gammaProfile = gammaWetShape.x > 0.5f;
    float Cover;
    [branch] if (gammaProfile)
        Cover = test(PS, -0.5f / float(SMAP_size)).x;
    else Cover = )wet");
    at=source.find("float RainInt = clamp(rain_params.x * ssfx_wetsurfaces_1.y");
    if(at==std::string::npos || source.find("bool is_terrain =")==std::string::npos)return false;
    at=source.find(';',at);
    if(at==std::string::npos)return false;
    source.insert(at+1,R"wet(
    float objectFilm = gammaRainFilm(rain_params.y, gammaWetObjects.w, Cover, WorldN.y, p_len,
        RainFallof.z, gbd.gloss, is_terrain, is_flora, gammaWetObjects.x);
    [branch] if (gammaProfile && (is_terrain || is_flora || RainInt <= 0 ||
        !any(gammaWetObjects.yz) || Cover <= 0 || p_len >= RainFallof.z))
        return float4(_N.xyz, objectFilm);
)wet");
    // Keep the original SSS projections and sampling. Scale the two
    // contributions separately before they share shadow and HUD attenuation.
    at=source.find("water += waterFallX.yxz * weights.x;");
    if(at==std::string::npos)return false;
    source.insert(at,R"wet(
    if (gammaProfile) {
        water *= gammaWetObjects.y;
        weights.xz *= gammaWetObjects.z;
    }
    )wet");
    const char* output="return float4( _N.xyz, Gloss );";
    at=source.find(output);
    if(at==std::string::npos)return false;
    source.replace(at,strlen(output),"return float4(_N.xyz, gammaProfile ? objectFilm : Gloss);");
    source.insert(0,std::string("uniform float4 gammaWetShape;\nuniform float4 gammaWetObjects;\n")+rainResponse);
    return true;
}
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
    && replace("#ifdef SSFX_TERRA_POM_REFINE","#if SSFX_TERRA_POM_REFINE")
    && replace("TERRAIN_POM_RANGE * 0.8f, TERRAIN_POM_RANGE", "max(0.001f,ssfx_terrain_pom.y) * 0.8f, max(0.001f,ssfx_terrain_pom.y)")
    && replace("if (p.position.z >= ssfx_terrain_pom.y)","if (p.position.z >= ssfx_terrain_pom.y || !any(tc_step))")
    && replace("rcp(lerp(ssfx_terrain_pom.x, TERRAIN_POM_STEPS_MIN, view_angle))",
               "rcp(max(1.0f, lerp(ssfx_terrain_pom.x, TERRAIN_POM_STEPS_MIN, view_angle)))")
    && replace("float ratio = currentDiff / (currentDiff - saturate(prev_Height - curr_step + _step));",R"wet(
    float span = currentDiff - saturate(prev_Height - curr_step + _step);
    float ratio = abs(span) > 1e-7f ? saturate(currentDiff / span) : 0.0f;)wet")
    && replace("float PuddlesMask = 1.0f - s_puddles_mask.Sample(smp_base, I.tcdh).r;", "")
    && replace("float2 tc_step = _step * viewdir * ssfx_terrain_pom.z * dist_att;",R"wet(
    float relief = wetProfile ? gammaWetResponse.w : 1.0f;
    float2 tc_step = _step * viewdir * ssfx_terrain_pom.z * dist_att * relief;
    float puddles = 0;
    float3 ripplesNormal = float3(0,0,0);)wet")
    && replace("float wetness_f = saturate(rain_params.y)",R"wet(
    bool gammaPools = gammaWetShape.z > 0 && rain_params.y > 0 && ssfx_terrain_pom.w > 0;
#ifdef GAMMA_PROFILE_PUDDLES
    [branch] if (wetProfile && gammaPools) {
#else
    [branch] if (!wetProfile || gammaPools) {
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
    && replace("float rain_int = saturate(rain_params.x * 1.5f);",R"wet(
    // Uniform branch: don't access either ripple map at zero strength.
    [branch] if (!wetProfile || gammaWetResponse.z > 0) {
        float rain_int = saturate(rain_params.x * 1.5f);)wet")
    && replace("float2 rainRipples = ssfx_rain_ripples(",R"wet(
        float2 rainRipples = 0;
        [branch] if (!wetProfile || rain_params.x > 0)
            rainRipples = ssfx_rain_ripples()wet")
    && replace("float3 ripplesNormal = normalize(float3(WN0.xy + WN1.xy, WN0.z * WN1.z)) * 2.0f - 1.0f;",R"wet(
    float3 wave = float3(WN0.xy + WN1.xy, WN0.z * WN1.z);
    float waveEnergy = dot(wave,wave);
    ripplesNormal = waveEnergy > 1e-8f ? wave * rsqrt(max(1e-8f,waveEnergy)) * 2.0f - 1.0f : 0;
    )wet")
    && replace("float3(rainRipples * 0.333f, 0);","float3(rainRipples * 0.333f, 0);\n    }")
    && replace("float3 ripplesNormal = 0;", "ripplesNormal = 0;")
    && replace("N_refra = ripplesNormal.xy;",R"wet(
    if (wetProfile) ripplesNormal *= gammaWetResponse.z;
    N_refra = ripplesNormal.xy;)wet")
    && replace(" * G_PUDDLES_REFRACTION_INTENSITY;",R"wet( * G_PUDDLES_REFRACTION_INTENSITY;
    }
)wet")
    && replace("G = max(G, puddles * 0.4f);",R"wet(
    G = max(G, wetProfile ? max(film, puddles * gammaWetResponse.x) : puddles * 0.4f);)wet")
    && replace("eyeVec * (d1 / min(d2, -0.3f))","eyeVec * (relief * d1 / min(d2, -0.3f))")
    && replace("// Send Pack",R"wet(
    if (fade > 0) {
        Ne = lerp(Ne,Nw,fade);
        offset_pos = lerp(offset_pos,farPos,fade);
        C.rgb = lerp(C.rgb,farBase,fade);
        G = lerp(G,max(0.001f,film),fade);
    }
    // gbuf_unpack_normal uses sqrt(1 - z*z). The ripple offset can put
    // a near-vertical view outside the unit sphere, even in half precision.
    if (wetProfile && (puddles > 0 || fade > 0)) {
        float norm2 = dot(Ne,Ne);
        Ne = norm2 > 1e-8f ? Ne * rsqrt(max(1e-8f,norm2)) : Nw;
        Ne.z = clamp(Ne.z,-1.0f,1.0f);
    }
    // Send Pack)wet");
}
}
