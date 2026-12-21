// Extend only verified AXR/SSS object material paths. Expand the wrapper and
// sload via R4's active VFS so the effective source participates in the CRC.
namespace GammaDetailR4 {
static const char* controls=R"DETAIL(
uniform float4 gammaDetailProfile;
float3 gammaDetailWeights(float3 viewPosition)
{
    // The HQ selector uses distance to the bounding sphere. Fade by pixel
    // distance, including on large meshes that straddle the HQ boundary.
    float t = length(viewPosition) * max(parallax.w, rcp(max(gammaDetailProfile.x,1.0)));
    return gammaDetailProfile.x < 0.0 ? float3(1,1,1) :
        gammaDetailProfile.yzw * (1.0 - smoothstep(0.65,1.0,t));
}
)DETAIL";
static const char* sample=R"DETAIL(
    float3 grWeight = gammaDetailWeights(I.position.xyz);
    float2 grDx = ddx(I.tcdbump.xy), grDy = ddy(I.tcdbump.xy);
)DETAIL";
static const char* bump=R"DETAIL(
#ifdef USE_TDETAIL
    [branch] if (any(grWeight > 0.0))
    {
        float4 detail = s_detail.SampleGrad(smp_base,I.tcdbump.xy,grDx,grDy);
        S.base.rgb *= lerp(1.0,detail.rgb * 2.0,grWeight.x);
#ifdef USE_TDETAIL_BUMP
        float4 NDetail = s_detailBump.SampleGrad(smp_base,I.tcdbump.xy,grDx,grDy);
        float4 NDetailX = s_detailBumpX.SampleGrad(smp_base,I.tcdbump.xy,grDx,grDy);
        float3 DetailNormal = unpack_normal(NDetail.wzy) + unpack_normal(NDetailX.xyz);
        S.normal = lerp(S.normal,NormalBlend(S.normal,DetailNormal),grWeight.y);
        S.gloss *= lerp(1.0,NDetail.x * 2.0,grWeight.z);
#else
        S.gloss *= lerp(1.0,detail.w * 2.0,grWeight.z);
#endif
    }
#endif
)DETAIL";
static const char* flat=R"DETAIL(
    [branch] if (grWeight.x > 0.0)
        D.rgb *= lerp(1.0,2.0*s_detail.SampleGrad(smp_base,I.tcdbump.xy,grDx,grDy).rgb,grWeight.x);
)DETAIL";
static std::string compact(const std::string& source){
    std::string result;
    for(char c:source)if(c!=' ' && c!='\t' && c!='\r' && c!='\n')result+=c;
    return result;
}
static bool expand(std::string& source,const char* prefix){
    const auto i=source.find(std::string("\"")+prefix);
    if(i==std::string::npos)return false;
    const auto first=source.rfind('#',i),end=source.find('"',i+1);
    if(first==std::string::npos||end==std::string::npos||compact(source.substr(first,i-first))!="#include")return false;
    const auto path=source.substr(i+1,end-i-1);
    if(path.find_first_of("/\\:")!=std::string::npos||path.find("..")!=std::string::npos)return false;
    includer loader;
    LPCVOID data=nullptr;
    UINT size=0;
    if(FAILED(loader.Open(D3D_INCLUDE_LOCAL,path.c_str(),nullptr,&data,&size)))return false;
    source.replace(first,end+1-first,static_cast<const char*>(data),size);
    loader.Close(data);
    return true;
}
static bool steepParallax(std::string& source){
    auto replace=[&](const char* token,const char* text){
        const auto at=source.find(token);
        if(at==std::string::npos)return false;
        source.replace(at,strlen(token),text);
        return true;
    };
    // R4 sets SSFX_POM_REFINE to 0 or 1 even when refinement is off.
    return replace("#ifdef SSFX_POM_REFINE","#if SSFX_POM_REFINE")
        && replace("float dist_att = 1.0f - smoothstep(ssfx_pom.y",
                   "if (ssfx_pom.z <= 0 || ssfx_pom.y <= 0) return;\n        float dist_att = 1.0f - smoothstep(ssfx_pom.y")
        && replace("rcp(lerp(ssfx_pom.x, 3, view_angle))","rcp(max(1.0,lerp(ssfx_pom.x, 3, view_angle)))")
        && replace("float ratio = currentDiff / (currentDiff - saturate(prev_Height - curr_step + _step));",
                   "float span = currentDiff - saturate(prev_Height - curr_step + _step);\n"
                   "        float ratio = abs(span)>1e-7 ? saturate(currentDiff/span) : 0.0;");
}
static bool adapt(const void* data,size_t length,std::string& result){
    std::string source(static_cast<const char*>(data),length);
    for(int depth=0;depth<8 && source.find("\"deffer_base_")!=std::string::npos;++depth)
        if(!expand(source,"deffer_base_"))return false;
    const auto header=source.find("#include \"sload.h\"");
    if(header==std::string::npos || source.find("gammaDetailProfile")!=std::string::npos)return false;
    const bool steep=source.find("USE_STEEPPARALLAX")<header;
    if(source.find("USE_TDETAIL")>header){
        if(!steep||!expand(source,"sload.h")||!steepParallax(source))return false;
        result.swap(source);
        return true;
    }
    const auto direct=source.find("s_detail.Sample(",header);
    if(direct!=std::string::npos){
        const auto start=source.rfind('\n',direct),end=source.find(';',direct);
        if(start==std::string::npos||end==std::string::npos||
           compact(source.substr(start,end-start+1))!="D.rgb=2*D.rgb*s_detail.Sample(smp_base,I.tcdbump).rgb;")return false;
        source.replace(start,end-start+1,std::string(sample)+flat);
    }else{
        if(!expand(source,"sload.h") || (steep&&!steepParallax(source)))return false;
        const auto func=source.find("surface_bumped sload_i(");
        const auto start=source.find("#ifdef USE_TDETAIL",func);
        const auto end=source.find("return S;",start);
        if(end==std::string::npos||compact(source.substr(start,end-start))!=
            "#ifdefUSE_TDETAIL#ifdefUSE_TDETAIL_BUMP"
            "float4NDetail=s_detailBump.Sample(smp_base,I.tcdbump);"
            "float4NDetailX=s_detailBumpX.Sample(smp_base,I.tcdbump);"
            "float3DetailNormal=unpack_normal(NDetail.wzy)+unpack_normal(NDetailX.xyz);"
            "S.normal=NormalBlend(S.normal,DetailNormal);S.gloss=S.gloss*NDetail.x*2;"
            "float4detail=s_detail.Sample(smp_base,I.tcdbump);S.base.rgb=S.base.rgb*detail.rgb*2;"
            "#elsefloat4detail=s_detail.Sample(smp_base,I.tcdbump);S.base.rgb=S.base.rgb*detail.rgb*2;"
            "S.gloss=S.gloss*detail.w*2;#endif#endif")return false;
        source.replace(start,end-start,std::string(sample)+bump);
    }
    source.insert(header,controls);
    result.swap(source);
    return true;
}
}
