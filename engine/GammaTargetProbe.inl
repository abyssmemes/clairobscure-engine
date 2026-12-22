// GRE_TARGET_PROBE=<first frame>,<step>: average the contents of a render
// target after each pass and write them to the log. This finds the pass where
// a frame turns black or NaN without a graphics debugger. Off by default.
#include <wrl/client.h>
#include <DirectXPackedVector.h>

namespace GammaTargetProbe {
static bool due(){
    static u32 first=0,step=0;
    static const bool enabled=[]{
        string64 value{};
        return GetEnvironmentVariableA("GRE_TARGET_PROBE",value,sizeof(value))&&sscanf(value,"%u,%u",&first,&step)==2&&step;
    }();
    return enabled&&g_pGameLevel&&Device.dwFrame>=first&&!((Device.dwFrame-first)%step);
}
static void read(LPCSTR pass,LPCSTR name,ID3D11Resource* resource){
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Texture2D> source,staging;
    if(!resource||FAILED(resource->QueryInterface(source.GetAddressOf())))return;
    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    if(desc.SampleDesc.Count>1)return;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.BindFlags=desc.MiscFlags=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if(FAILED(HW.pDevice->CreateTexture2D(&desc,nullptr,&staging)))return;
    HW.pContext->CopyResource(staging.Get(),source.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(HW.pContext->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped)))return;
    double sum[4]{};
    float low[4]{FLT_MAX,FLT_MAX,FLT_MAX,FLT_MAX},high[4]{-FLT_MAX,-FLT_MAX,-FLT_MAX,-FLT_MAX};
    u32 count=0,broken=0;
    const u32 stepX=std::max(1u,desc.Width/160),stepY=std::max(1u,desc.Height/90);
    bool known=true;
    for(u32 y=0;y<desc.Height&&known;y+=stepY)for(u32 x=0;x<desc.Width;x+=stepX){
        const auto* row=static_cast<const u8*>(mapped.pData)+size_t(y)*mapped.RowPitch;
        float v[4]{};
        switch(desc.Format){
        case DXGI_FORMAT_R16G16B16A16_FLOAT:for(int i=0;i<4;++i)v[i]=DirectX::PackedVector::XMConvertHalfToFloat(reinterpret_cast<const u16*>(row)[x*4+i]);break;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:for(int i=0;i<4;++i)v[i]=reinterpret_cast<const float*>(row)[x*4+i];break;
        case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:case DXGI_FORMAT_B8G8R8A8_UNORM:
            for(int i=0;i<4;++i)v[i]=row[x*4+i]/255.f;break;
        case DXGI_FORMAT_R32_FLOAT:v[0]=reinterpret_cast<const float*>(row)[x];break;
        case DXGI_FORMAT_R16_FLOAT:v[0]=DirectX::PackedVector::XMConvertHalfToFloat(reinterpret_cast<const u16*>(row)[x]);break;
        case DXGI_FORMAT_R8_UNORM:v[0]=row[x]/255.f;break;
        default:known=false;break;
        }
        if(!known)break;
        ++count;
        bool finite=true;
        for(float f:v)finite=finite&&_finite(f);
        if(!finite){++broken;continue;}
        for(int i=0;i<4;++i){sum[i]+=v[i];low[i]=std::min(low[i],v[i]);high[i]=std::max(high[i],v[i]);}
    }
    HW.pContext->Unmap(staging.Get(),0);
    if(!known){Msg("* GRE target %s %s format=%d",pass,name,int(desc.Format));return;}
    const double n=std::max(1u,count-broken);
    Msg("* GRE target %s %s %ux%u mean=%.4f %.4f %.4f %.4f max=%.3f %.3f %.3f %.3f nan=%u/%u",pass,name,desc.Width,desc.Height,
        sum[0]/n,sum[1]/n,sum[2]/n,sum[3]/n,high[0],high[1],high[2],high[3],broken,count);
}
static void state(u32 base,u32 gray,const Fvector& add,float grayAmount,float noise,float map){
    if(!due())return;
    const auto& env=*g_pGamePersistent->Environment().CurrentEnv;
    Msg("* GRE weather ambient=%.3f %.3f %.3f hemi=%.3f %.3f %.3f %.3f sun=%.3f %.3f %.3f dir=%.2f %.2f %.2f sky=%.3f %.3f %.3f fog=%.3f %.3f %.3f %.1f lumscale=%.2f %.2f %.2f",
        VPUSH(env.ambient),env.hemi_color.x,env.hemi_color.y,env.hemi_color.z,env.hemi_color.w,VPUSH(env.sun_color),VPUSH(env.sun_dir),VPUSH(env.sky_color),
        VPUSH(env.fog_color),env.fog_distance,env.sun_lumscale,env.sun_lumscale_hemi,env.sun_lumscale_amb);
    Msg("* GRE post base=%08x gray=%08x add=%.3f %.3f %.3f gray=%.2f noise=%.2f colormap=%.2f",base,gray,VPUSH(add),grayAmount,noise,map);
}
static void target(LPCSTR pass,LPCSTR name,const ref_rt& rt){
    if(due()&&rt&&rt->pSurface)read(pass,name,rt->pSurface);
}
static void bound(LPCSTR pass,LPCSTR name,ID3D11View* view){
    if(!due()||!view)return;
    Microsoft::WRL::ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    read(pass,name,resource.Get());
}
}
#define GRE_PROBE(pass,rt) GammaTargetProbe::target(pass,#rt,rt)
