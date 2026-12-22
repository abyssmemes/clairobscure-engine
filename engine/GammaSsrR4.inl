// Keep AXR's ray march, material/fog response, sky lookup and two blur passes.
// Test both the receiving surface and the reflected object against the
// previous main view. No extra render target or motion-vector pass.
namespace GammaSsrR4 {
static const char* geometry=R"ssr(
// Do not mirror a reflected object when the ray leaves the camera frustum.
// Express the border in pixels so its apparent width matches on all sides.
float gammaEdgeWeight(float2 uv,float2 size) {
    float2 border=min(uv,1.0f-uv)*size;
    return smoothstep(.5f,max(2.f,.045f*min(size.x,size.y)),min(border.x,border.y));
}
// Projected width of one SSR texel at the receiver. Leaves smaller than
// the footprint keep a soft environment response without tracing subpixel rays.
float gammaFoliageDetail(float z,float pixelSlope,float divisor) {
    return 1.0f-smoothstep(.012f,.065f,z*abs(pixelSlope)*divisor);
}
// The first sample past a silhouette can be metres in front of the
// receiver. No forward-going ray from that surface could reach it.
bool gammaReachableHit(float startZ,float directionZ,float hitZ) {
    float tolerance=max(0.04f,startZ*0.005f);
    return directionZ>=0.0f ? hitZ+tolerance>=startZ : hitZ<=startZ+tolerance;
}
)ssr";
static const char* history=R"ssr(
float gammaDepthConfidence(float expected,float observed) {
    float tolerance = max(0.045f,expected * 0.018f);
    return 1.0f - smoothstep(tolerance * 0.4f,tolerance,abs(expected-observed));
}
float gammaColorConfidence(float3 current,float3 old) {
    // Limit the lifetime of newly revealed sky and bright specular trails.
    float3 delta=abs(current-old);
    float peak=max(delta.r,max(delta.g,delta.b));
    return 1.0f-smoothstep(0.06f,0.24f,peak);
}
float gammaHistoryWeight(float expected, float observed, float alpha, float lastAlpha,
                         float2 travel, float weight) {
    float surface = gammaDepthConfidence(expected,observed);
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
    if(blur){
        auto pos=source.find("float4 blur = 0;");
        if(pos==std::string::npos)return false;
        // The stock random-radius kernel scatters sky samples into grass.
        // Keep both existing passes and filter only the reflecting surface.
        source.insert(pos,R"ssr(
    [branch] if(any(blur_params.xy < 0.f)){
        if(base_image.a<=0.f)return 0;
        float2 px=1.f/screen_res.xy;
        float2 hi=(floor(screen_res.xy/ssr_setup.x+.499f)-.5f)*px;
        float2 axis=-blur_params.xy*px;
        float z=SSFX_get_depth(I.tc0*ssr_setup.x,0);
        float depthScale=1.f/max(.04f,z*.025f);
        float sigma=(.55f+3.2f*ssr_setup.y)/ssr_setup.x;
        float falloff=.72134752f/(sigma*sigma);
        float3 sum=base_image.rgb;
        float weights=1.f;
        [unroll] for(int k=-4;k<=4;++k){
            if(k==0)continue;
            float2 uv=clamp(I.tc0+axis*k,px*.5f,hi);
            float4 tap=ssr_image.SampleLevel(smp_nofilter,uv,0);
            float d=(SSFX_get_depth(uv*ssr_setup.x,0)-z)*depthScale;
            float w=exp2(-k*k*falloff-d*d)*saturate(tap.a/max(base_image.a,.001f));
            sum+=tap.rgb*w;
            weights+=w;
        }
        return float4(lerp(base_image.rgb,sum/weights,saturate(ssr_setup.y*8.f)),base_image.a);
    }
    )ssr");
    }
    return true;
}
static bool adapt(const DWORD* bytes,UINT length,std::string& source,std::string rays){
    source.assign(reinterpret_cast<const char*>(bytes),length);
    auto replace=[](std::string& text,const char* token,const std::string& value){
        const auto pos=text.find(token);
        if(pos==std::string::npos || text.find(token,pos+1)!=std::string::npos)return false;
        text.replace(pos,strlen(token),value);
        return true;
    };
    // Keep the depth of behind_hit as well as its UV. The last step can
    // point at a different object. All changes are gated by gammaSSR.x.
    if(source.find("s_prev_pos")!=std::string::npos ||
       source.find("float4x4 m_previous;")==std::string::npos ||
       !replace(rays,"ssr_ray.r_pos -= ssr_ray.r_step;",R"ssr(
            if(gammaSSR.x>.5f)return 0;
            ssr_ray.r_pos -= ssr_ray.r_step;)ssr") ||
       !replace(rays,"if (refl_power > 0.02f)",R"ssr(
        float detail=gammaSSR.x>.5f && m_flora ? gammaFoliageDetail(P.z,pos_decompression_params.w,ssr_setup.x) : 1.f;
        if (refl_power > 0.02f && detail>0.f))ssr") ||
       !replace(rays,"refl_ray = SSFX_get_image(hit_uv.xy, iSample);",R"ssr(
        // Avoid snapping a fine branch to one of two adjacent screen texels.
#ifndef USE_MSAA
        if(gammaSSR.x>.5f)refl_ray=s_rimage.SampleLevel(smp_rtlinear,hit_uv.xy,0).rgb;
        else
#endif
        refl_ray=SSFX_get_image(hit_uv.xy,iSample);)ssr") ||
       !replace(rays,"reflection = lerp(reflection, refl_ray, HitFade);",R"ssr(
        if(gammaSSR.x>.5f){
            if(m_terrain)HitFade*=gammaEdgeWeight(hit_uv.xy,screen_res.xy/ssr_setup.x);
            HitFade*=detail;
        }
        reflection = lerp(reflection, refl_ray, HitFade);)ssr") ||
       !replace(rays,"refl_power *= ray_fade;",R"ssr(
        if(gammaSSR.x>.5f && !m_terrain)
            ray_fade=lerp(.35f,ray_fade*(all(hit_uv.xy)?gammaEdgeWeight(hit_uv.xy,screen_res.xy/ssr_setup.x):1.f),detail);
        refl_power *= ray_fade;)ssr") ||
       !replace(rays,"float2 behind_hit = 0;","float2 behind_hit=0; float behindZ=0;") ||
       !replace(rays,"behind_hit = ssr_ray.r_pos;","behind_hit=ssr_ray.r_pos; behindZ=ray_check.y;") ||
       !replace(rays,"return float4(behind_hit, ray_check.y, sky_tc.y);",
                     "return float4(behind_hit, gammaSSR.x>.5f ? behindZ : ray_check.y, sky_tc.y);") ||
       !replace(rays,"inout float4 color, uint iSample","inout float4 color, out float3 hitPoint, uint iSample") ||
       !replace(rays,"float3 refl_ray;",R"ssr(
        if(gammaSSR.x>.5f && (any(hit_uv.xy<0) || any(hit_uv.xy>=1) ||
            (all(hit_uv.xy) && !gammaReachableHit(P.z,reVec.z,hit_uv.z))))
            hit_uv=0;
        hitPoint=hit_uv.xyz;
        float3 refl_ray;)ssr") ||
       !replace(source,"#include \"screenspace_reflections.h\"",rays) ||
       !replace(source,"SSFX_ScreenSpaceReflections(I.tc0, float4(P, mtl), N, gloss, ssr_result, 0);",
                       "float3 hitPoint;\n\tSSFX_ScreenSpaceReflections(I.tc0, float4(P, mtl), N, gloss, ssr_result, hitPoint, 0);"))
        return false;
    const auto start=source.find("float3 prev = ssr_image.Sample(");
    const auto main=source.find("float4 main(p_screen I)");
    if(start==std::string::npos || main==std::string::npos || main>=start)return false;
    source.insert(start,R"ssr(
    [branch] if (gammaSSR.x > 0.5f)
        return gammaTemporal(ssr_result,P,tc,hitPoint);
    )ssr");
    source.insert(main,std::string(history)+R"ssr(
#ifndef USE_MSAA
Texture2D s_prev_pos;
float gammaOldDepth(float2 uv){return s_prev_pos.SampleLevel(smp_nofilter,uv,0).z;}
#else
Texture2DMS<float4,MSAA_SAMPLES> s_prev_pos;
float gammaOldDepth(float2 uv){return s_prev_pos.Load(int2(uv * screen_res.xy),0).z;}
#endif
float3 gammaProjectPrior(float3 position){
    float4 clip=mul(m_previous,float4(position,1.0f));
    return float3(float2(0.5f,-0.5f)*clip.xy/max(clip.w,0.0001f)+0.5f,clip.w);
}
float4 gammaTemporal(float4 value,float3 P,float2 tc,float3 hitPoint){
    float2 hitUV=hitPoint.xy;
    value.a=saturate(value.a*gammaSSR.y);
    if(!(value.a>0.0f))return 0;
    if(!(ssr_setup.z>0.0f) || P.z<=1.3f)return value;
    float3 prior=gammaProjectPrior(P);
    float2 inset=0.5f*ssr_setup.x/screen_res.xy;
    if(!(prior.z>1.3f) || !all(prior.xy>=inset) || !all(prior.xy<=1.0f-inset))return value;
    float depth=gammaOldDepth(prior.xy);
    if(!(depth>1.3f))return value;
    float4 old=ssr_image.SampleLevel(smp_rtlinear,prior.xy/ssr_setup.x,0);
    float w=gammaHistoryWeight(prior.z,depth,value.a,old.a,prior.xy-tc,ssr_setup.z);
    w*=gammaColorConfidence(value.rgb,old.rgb);
    // The road can stay still while a character walks across its reflection.
    [branch] if(w>0.0f && all(hitUV>0.0f)){
        if(any(hitUV>=1.0f))return value;
        float z=hitPoint.z;
        if(!(z>1.3f))return value;
        float3 hit=gammaProjectPrior(float3(z*(hitUV*screen_res.xy*pos_decompression_params.zw-pos_decompression_params.xy),z));
        if(!(hit.z>1.3f) || !all(hit.xy>=0.0f) || !all(hit.xy<1.0f))return value;
        w*=gammaDepthConfidence(hit.z,gammaOldDepth(hit.xy));
    }
    float3 limit=0.06f+value.rgb*0.35f;
    value.rgb+=clamp(old.rgb-value.rgb,-limit,limit)*w;
    return value;
}
)ssr");
    source.insert(0,std::string("uniform float4 gammaSSR;\n")+geometry);
    return true;
}
}
