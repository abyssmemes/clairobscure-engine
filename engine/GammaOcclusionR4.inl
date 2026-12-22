// Adapt the mounted AXR SSS shaders before hashing. No second AO atlas.
namespace GammaOcclusionR4 {
static bool replace(std::string& s,const std::string& from,const std::string& to){
    const auto at=s.find(from);
    if(at==std::string::npos||s.find(from,at+from.size())!=std::string::npos)return false;
    s.replace(at,from.size(),to);
    return true;
}
static bool combine(std::string& s){
    if(s.find("gammaOcclusion")!=std::string::npos)return false;
    const auto first=s.find("#ifdef USE_HDAO",s.find("float3 occ ="));
    const auto end=s.find("//occ.rgb",first);
    if(first==std::string::npos||end==std::string::npos)return false;
    s.insert(end,"}\n");
    s.insert(first,R"ao(
    [branch] if(gammaOcclusion.x>=0){
        if(gammaOcclusion.x>0)occ=ssfx_ao.SampleLevel(smp_rtlinear,I.tc0,0).www;
    }else {
)ao");
    s.insert(0,"uniform float4 gammaOcclusion;\nTexture2D ssfx_ao;\n");
    return replace(s,"#include \"ssao.ps\"",R"ao(#include "ssao.ps"
#ifdef USE_R2_STATIC_SUN
#include "screenspace_shadows.h"
#endif
)ao") && replace(s,"float sun_occ = P.w*2;",R"ao(
    float sun_occ=P.w*2;
    [branch] if(gammaOcclusion.x>=0 && gammaOcclusion.w>0 && sun_occ>0 && P.z>0 && P.z<40)
        sun_occ*=lerp(1.,SSFX_ScreenSpaceShadows(P,I.pos2d,ISAMPLE),
            gammaOcclusion.w*(1-smoothstep(28,40,P.z)));
)ao");
}
static bool sun(std::string& s){
    const bool distant=s.find("SSFX_ScreenSpaceShadows_Far(")!=std::string::npos;
    const auto header=s.find("#ifdef SSFX_SSS");
    const auto end=s.find("#endif",header);
    const auto call=s.find("#ifdef SSFX_SSS",end);
    const auto stop=s.find("#endif",call);
    if(stop==std::string::npos||s.find("screenspace_shadows.h",header)>end||
        s.find("s *= SSFX_ScreenSpaceShadows",call)>stop)return false;
    std::string code=R"ao(
    float gammaSun=gammaSunContact.w;
#ifndef SSFX_SSS
    if(gammaSunContact.x<0)gammaSun=0;
#else
    if(gammaSunContact.x<0)gammaSun=1;
#endif
    [branch] if(gammaSun>0 && s>0){
        float visibility=SSFX_ScreenSpaceShadows)ao";
    if(distant)code+="_Far";
    code+="(_P, I.hpos, ISAMPLE);\n        s*=lerp(1.0,visibility,gammaSun);\n    }\n";
    s.replace(call,stop+6-call,code);
    s.replace(header,end+6-header,"uniform float4 gammaSunContact;\n#include \"screenspace_shadows.h\"");
    return true;
}
static bool adapt(const DWORD* input,UINT length,std::string& s,bool blur){
    s.assign(reinterpret_cast<const char*>(input),length);
    if(blur){
        // Half-size input in the top-left of the existing scratch buffer.
        return replace(s,"float2 tc = I.tc0 / blur_setup.x;",R"ao(
    float2 limit=blur_setup.xy;
    float2 edge=0.5/blur_setup.zw;
    float2 tc=clamp(I.tc0*limit,edge,limit-edge);)ao") &&
            replace(s,"float radius = 1.0;", "float2 radius=limit-edge;") &&
            replace(s,"float2(radius, radius)", "float2(1,1)") &&
            replace(s,"* blur_setup.y;", "* 0.55;") &&
            replace(s,"tc2D + blur_offset", "tc2D + blur_offset/limit") &&
            replace(s,"Pos2D + blur_offset", "Pos2D + blur_offset*blur_setup.zw/limit") &&
            replace(s,"any(blur_tc < 0)", "any(blur_tc < edge)") &&
            replace(s,"blur.w /= G_SSDO_AO_BLUR_SAMPLES;", "blur.w=(blur.w+base_image.w)/(G_SSDO_AO_BLUR_SAMPLES+1);");
    }
    // Both AXR and the audited SSS increment i inside the j loop.
    if(!replace(s,"j <= 2; i++","j <= 2; j++") ||
       !replace(s,"float WeaponFactor = 1.0;", "float WeaponFactor = 1.0-smoothstep(0.65,1.2,P.z);") ||
       !replace(s,"float radius = 0.1f;", "float radius=0.5*ao_setup.w;") ||
       !replace(s,"ao_noise * ao_setup.w","ao_noise*rsqrt(max(dot(ao_noise,ao_noise),1e-6))") ||
       !replace(s,"sample_pos.z * ( Pos2D *","sample_pos.z * ( occ_pos_uv * screen_res.xy *") ||
       !replace(s,"float AO = max(0.0, dot(gbuf_unpack_normal( sample_pos.xy ), normalize(diff)) - 0.1f) * ( 1.0 / ( 1.0 + Dist * 3.0 ));",R"ao(
                float3 sampleN=gbuf_unpack_normal(sample_pos.xy);
                float AO=saturate(dot(sampleN,diff)+.1)*(1-saturate(dot(sampleN,N)));
                AO*=1-saturate(Dist/(ao_setup.w*1.5));
                )ao") ||
       !replace(s,"AO *= !is_sky(sample_pos.z);","AO *= !is_sky(sample_pos.z) && ((P.z<.8)==(sample_pos.z<.8));") ||
       !replace(s,"Texture2D s_prev_pos;",R"ao(
#ifndef USE_MSAA
Texture2D s_prev_pos;
#else
Texture2DMS<float4,MSAA_SAMPLES> s_prev_pos;
#endif
uniform float4 gammaAoRect;
)ao") ||
       !replace(s,"tc = I.tc0.xy * ao_setup.x;", "tc = I.tc0.xy;") ||
       !replace(s,"Pos2D = I.hpos.xy * ao_setup.x;", "Pos2D = tc * screen_res.xy;"))return false;
    const auto at=s.find("float2 previous =");
    const auto end=s.find("// Limit AO",at);
    if(end==std::string::npos)return false;
    s.replace(at,end-at,R"ao(
    float2 previous=p_previous.xy/max(p_previous.w,.001);
    float2 uv=previous*float2(.5,-.5)+.5;
    float vel=length(current-previous);
    float docc=1;
    [branch] if(gammaAoRect.z>0 && p_previous.w>.001 && all(uv>0) && all(uv<1)){
#ifndef USE_MSAA
        float oldDepth=s_prev_pos.SampleLevel(smp_nofilter,uv,0).z;
#else
        float oldDepth=s_prev_pos.Load(int2(uv*screen_res.xy),0).z;
#endif
        // Compare against the projected previous view depth, including translation.
        float error=abs(oldDepth-p_previous.w)/max(.1,p_previous.w);
        float2 edge=.5/screen_res.xy;
        float old=ssfx_ao.SampleLevel(smp_linear,clamp(uv*gammaAoRect.xy,edge,gammaAoRect.xy-edge),0).w;
        docc=saturate(20*error+vel*4);
        float weight=.89*(1-smoothstep(.005,.045,error))*(1-smoothstep(0,.20,vel))*(1-WeaponFactor);
        occ=lerp(occ,clamp(old,occ-.32,occ+.32),weight);
    }
    )ao");
    const auto mask=s.find("// Disocclusion mask");
    const auto output=s.find("return saturate(float4(docc",mask);
    if(output==std::string::npos)return false;
    s.erase(mask,output-mask);
    return true;
}
}
