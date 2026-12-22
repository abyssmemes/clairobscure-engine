// AXR exposes its atlas on each combine_2 variant. Keep the SSS lookup and
// cell layout from the mounted VFS, using the clamped sampler bound there.
// GRE grades once after bloom, never in a second fullscreen pass.
namespace GammaGradeR4 {
// AXR's existing 1x1 luminance target is the only exposure history.
// The last SSS reduction already has both the measured scale and its prior.
static bool luminance(const DWORD* bytes,UINT length,std::string& s){
    s.assign(reinterpret_cast<const char*>(bytes),length);
    auto at=s.find("= lerp(scale_prev,scale,MiddleGray.w);");
    if(at==std::string::npos||s.find("gammaEyeProfile")!=std::string::npos)return false;
    at=s.rfind("float",at);
    if(at==std::string::npos||s.find("float4 main")==std::string::npos)return false;
    s.insert(at,R"eye(
    [branch] if (gammaEyeProfile.x > 0) {
        float target = clamp(gammaEyeProfile.x * MiddleGray.x /
            max(result*MiddleGray.y+MiddleGray.z,0.0001), 1.0/128.0, 20.0);
        float prior = clamp(scale_prev,1.0/128.0,20.0);
        float weight = target < prior ? gammaEyeProfile.y : gammaEyeProfile.z;
        return lerp(prior,target,weight);
    }
    )eye");
    s.insert(0,"uniform float4 gammaEyeProfile;\n");
    return true;
}
static bool adapt(const DWORD* bytes,UINT length,std::string& s){
    s.assign(reinterpret_cast<const char*>(bytes),length);
    if(s.find("gammaGradeProfile")!=std::string::npos)return false;
    for(auto file:{"combine_2_NAA.ps","combine_2_AA.ps"}){
        if(s.find(file)!=std::string::npos && !GammaScatterR4::includeOne(bytes,s,file))return false;
    }
    auto replace=[](std::string& body,const std::string& key,const std::string& value){
        const auto p=body.find(key);
        if(p==std::string::npos||body.find(key,p+key.size())!=std::string::npos)return false;
        body.replace(p,key.size(),value);
        return true;
    };
    std::string lut="#include \"screenspace_lut.h\"";
    if(!GammaScatterR4::includeOne(bytes,lut,"screenspace_lut.h") ||
        !GammaScatterR4::includeOne(bytes,lut,"settings_screenspace_LUT.h") ||
        !replace(lut,"float3 ssfx_lut_pp(float3 base_col)","float3 ssfx_lut_pp(float3 base_col, float4 grade)") ||
        !replace(lut,"//#define G_ADVANCE_TRANSITION","#define G_ADVANCE_TRANSITION"))return false;
    // Avoid mip selection from neighbouring cells at blue slice boundaries.
    auto all=[&](const char* from,const char* to){
        size_t p=0;
        while((p=lut.find(from,p))!=std::string::npos){
            lut.replace(p,strlen(from),to);
            p+=strlen(to);
        }
    };
    all("ssfx_lut.","grade.");
    all(".Sample(smp_linear,", ".SampleLevel(smp_rtlinear,");
    all("+ grp_offset).rgb", "+ grp_offset,0).rgb");
    if(!replace(lut,"float3 SecondLUT =", "[branch] if (grade.w > 0 && grade.y != grade.z) {\n    float3 SecondLUT =") ||
        !replace(lut,"SecondLUT, grade.w);","SecondLUT, grade.w);\n    }"))return false;
    lut+=R"lut(
uniform float4 gammaEyeProfile;
uniform float4 gammaGradeProfile;
float3 gammaGrade(float3 rgb) {
    float4 settings = gammaGradeProfile;
#ifdef SSFX_LUT_INUSE
    if (settings.x < 0) settings = ssfx_lut;
#endif
    [branch] if (settings.x <= 0) return rgb;
    settings = float4(saturate(settings.x), clamp(round(settings.yz),0,LUT_GROUPS-1), saturate(settings.w));
    return ssfx_lut_pp(saturate(rgb),settings);
}
)lut";
    if(s.find("img = img_corrections(img);")!=std::string::npos){
        const auto pos=s.find("#ifdef SSFX_LUT_INUSE");
        const auto end=s.find("#endif",pos);
        if(pos==std::string::npos||end==std::string::npos||s.find("screenspace_lut.h",pos)>=end)return false;
        s.replace(pos,end+6-pos,lut);
        const auto call=s.find("#ifdef SSFX_LUT_INUSE",pos+lut.size());
        const auto stop=s.find("#endif",call);
        if(call==std::string::npos||stop==std::string::npos||s.find("img = ssfx_lut_pp(img);",call)>=stop)return false;
        s.replace(call,stop+6-call,"img = gammaGrade(img);");
        if(!replace(s,"img = blend_soft(img, bloom.xyz*bloom.w);",
            "if(gammaEyeProfile.w>0) img = blend_soft(img, bloom.xyz*bloom.w*gammaEyeProfile.w);"))return false;
        return replace(s,"#ifndef SSFX_ENHANCED_SHADERS","#if !defined(ENCHANTED_SHADERS_ENABLED) && !defined(SSFX_ENHANCED_SHADERS)");
    }
    // The older edge-AA shader has no built-in colour correction.
    return replace(s,"#include \"mblur.h\"","#include \"mblur.h\"\n#include \"img_corrections.h\"\n"+lut) &&
        replace(s,"combine_bloom( final, s_bloom.Sample( smp_rtlinear, I.Tex0))",
            "gammaEyeProfile.w>0 ? combine_bloom(final,s_bloom.Sample(smp_rtlinear,I.Tex0)*float4(1,1,1,gammaEyeProfile.w)) : float4(final,1)") &&
        replace(s,"float oluma =",R"lut(
#ifdef SSFX_LUT_INUSE
    o.xyz = img_corrections(o.xyz);
#endif
    o.xyz = gammaGrade(o.xyz);
    float oluma =)lut");
}
}
