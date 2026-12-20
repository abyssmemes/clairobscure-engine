#include "../../xrEngine/GammaPlay.h"
#include "../xrRenderPC_R4/GammaCapture.h"
#include "../xrRenderPC_R4/GammaFrame12.h"
#include <wrl/client.h>

namespace GammaScreen {
using namespace GammaFrame12;
using Microsoft::WRL::ComPtr;
struct Pixels {
    xr_vector<unsigned> data;
    static unsigned* reserve(void* owner,unsigned count){
        auto& v=static_cast<Pixels*>(owner)->data;
        v.resize(count);
        return v.data();
    }
    Capture image{0,0,this,reserve};
};
static bool nativeView(){
    auto* host=GammaPlayActive;
    return host&&!host->simulationOnly&&host->drawLevel12&&GammaFrame12::controls().distance;
}

// The separate AXR player can still own its own swap chain. Only that
// renderer reads its render target. GRE reads the D3D12 display directly.
static bool readRaster(Capture& image,ID3D11Texture2D* pending=nullptr){
    if(!HW.pDevice||!HW.pContext)return false;
    ComPtr<ID3D11Texture2D> staging=pending;
    D3D11_TEXTURE2D_DESC desc{};
    if(!pending){
        auto vp=HW.viewPortsRTZB.find(MAIN_VIEWPORT);
        if(vp==HW.viewPortsRTZB.end()||!vp->second.baseRT)return false;
        ComPtr<ID3D11Resource> resource;
        vp->second.baseRT->GetResource(&resource);
        ComPtr<ID3D11Texture2D> source;
        if(!resource||FAILED(resource.As(&source)))return false;
        source->GetDesc(&desc);
        desc.Usage=D3D11_USAGE_DEFAULT;
        desc.BindFlags=desc.MiscFlags=desc.CPUAccessFlags=0;
        desc.ArraySize=desc.MipLevels=1;
        if(desc.SampleDesc.Count>1){
            desc.SampleDesc.Count=1;desc.SampleDesc.Quality=0;
            ComPtr<ID3D11Texture2D> resolved;
            if(FAILED(HW.pDevice->CreateTexture2D(&desc,nullptr,&resolved)))return false;
            HW.pContext->ResolveSubresource(resolved.Get(),0,source.Get(),0,desc.Format);
            source=resolved;
        }
        desc.Usage=D3D11_USAGE_STAGING;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        if(FAILED(HW.pDevice->CreateTexture2D(&desc,nullptr,&staging)))return false;
        HW.pContext->CopySubresourceRegion(staging.Get(),0,0,0,0,source.Get(),0,nullptr);
    }else pending->GetDesc(&desc);
    PixelLayout layout;
    switch(desc.Format){
    case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:layout=PixelLayout::RGBA;break;
    case DXGI_FORMAT_B8G8R8A8_UNORM:case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:case DXGI_FORMAT_B8G8R8X8_UNORM:layout=PixelLayout::BGRA;break;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:layout=PixelLayout::LinearHalf;break;
    default:return false;
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(HW.pContext->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped)))return false;
    bool ok=convertCapture(image,mapped.pData,mapped.RowPitch,desc.Width,desc.Height,layout);
    HW.pContext->Unmap(staging.Get(),0);
    return ok;
}
}

void CRender::ScreenshotImpl(ScreenshotMode mode,LPCSTR name,CMemoryWriter* memory_writer){
    if(GammaPlayActive&&GammaPlayActive->simulationOnly)return;
    if(mode==SM_NORMAL&&GammaPlayActive&&GammaPlayActive->event){
        GammaPlayActive->event(GammaPlayActive->self,"gre.frame.screenshot","");
        return;
    }
    GammaScreen::Pixels pixels;
    auto& image=pixels.image;
    if(mode==SM_FOR_GAMESAVE){
        if(!name||save_screenshot_size<=0||save_screenshot_size>2048)return;
        image.width=image.height=save_screenshot_size;
    }else if(mode==SM_FOR_MPSENDING){
        if(!name&&!memory_writer)return;
        image.width=SM_FOR_SEND_WIDTH;image.height=SM_FOR_SEND_HEIGHT;
    }
    const bool native=GammaScreen::nativeView();
    if(!(native?GammaFrame12::readCapture(image):GammaScreen::readRaster(image))){
        Msg("! R4 capture unavailable for mode %d",int(mode));
        return;
    }

    if(mode==SM_FOR_GAMESAVE||mode==SM_FOR_MPSENDING){
        auto* file=memory_writer?nullptr:FS.w_open(name);
        IWriter* writer=memory_writer?static_cast<IWriter*>(memory_writer):file;
        if(!writer){Msg("! R4 capture write failed");return;}
        writer->w(pixels.data.data(),u32(pixels.data.size()*sizeof(unsigned)));
        if(file)FS.w_close(file);
        if(mode==SM_FOR_GAMESAVE&&native)Msg("* GRE save preview: D3D12 BC1 %ux%u",image.width,image.height);
        return;
    }

    string_path buf;
    const bool jpeg=strstr(Core.Params,"-ss_jpg")!=nullptr;
    const bool tga=!jpeg&&strstr(Core.Params,"-ss_tga");
    if(mode==SM_NORMAL){
        string64 stamp;
        xr_sprintf(buf,sizeof(buf),"%s_%s_%s_(%s).%s",tga?"ssq":"ss",Core.UserName,timestamp(stamp),
            g_pGameLevel?g_pGameLevel->name().c_str():"mainmenu",jpeg?"jpg":tga?"tga":"png");
        if(jpeg&&name&&strstr(Core.Params,"-gamma_zone_tour")&&!strncmp(name,"gr-zone-",8)&&
            strlen(name)==16&&strspn(name+8,"0123456789")==4&&!strcmp(name+12,".jpg"))
            xr_sprintf(buf,sizeof(buf),"%s",name);
    }else if((mode==SM_FOR_CUBEMAP||mode==SM_FOR_LEVELMAP)&&name){
        strconcat(sizeof(buf),buf,name,".tga");
        if(image.width!=image.height){
            xr_vector<unsigned> square(image.height*image.height);
            imf_Process(square.data(),image.height,image.height,pixels.data.data(),image.width,image.height,imf_lanczos3);
            pixels.data.swap(square);
            image.width=image.height;
        }
    }else return;

    auto* file=FS.w_open("$screenshots$",buf);
    if(!file){Msg("! R4 screenshot write failed");return;}
    if(mode==SM_NORMAL&&!tga){
        if(!GammaFrame12::encodeStill(pixels.data.data(),image.width,image.height,jpeg,file,
            [](void* target,const void* bytes,unsigned count){static_cast<IWriter*>(target)->w(bytes,count);}))
            Msg("! R4 screenshot encoding failed");
    }else{
        TGAdesc t;
        t.format=IMG_24B;t.scanlenght=int(image.width*4);
        t.width=image.width;t.height=image.height;t.data=pixels.data.data();
        t.maketga(*file);
    }
    FS.w_close(file);
}

void CRender::ScreenshotAsyncBegin(){
    if(GammaScreen::nativeView()){
        if(!GammaFrame12::beginCapture())Msg("! GRE capture request unavailable");
        return;
    }
    VERIFY(!m_bMakeAsyncSS);
    m_bMakeAsyncSS=true;
}

void CRender::ScreenshotAsyncEnd(CMemoryWriter& writer){
    GammaScreen::Pixels pixels;
    auto& image=pixels.image;
    if(GammaScreen::nativeView()){
        if(!GammaFrame12::endCapture(image))return;
    }else if(m_bMakeAsyncSS||!Target->t_ss_async||!GammaScreen::readRaster(image,Target->t_ss_async))return;
    writer.w(&image.width,sizeof(image.width));
    writer.w(&image.height,sizeof(image.height));
    writer.w(pixels.data.data(),u32(pixels.data.size()*sizeof(unsigned)));
}
