// Standalone R4 owns its swap chain. Inside GRE only the host presents.
#include "../../xrEngine/GammaPlay.h"
HRESULT GammaHostLevel(void*,D3D_FEATURE_LEVEL*);
extern "C" __declspec(dllimport) void GammaIdentifyGpu(IUnknown*);
static bool GammaStartNative(DXGI_SWAP_CHAIN_DESC& desc,D3D_FEATURE_LEVEL& level){
    auto* host=GammaPlayActive;
    void* queue=nullptr;
    if(!host)return false;
    if(host->surface&&host->surface(host->self,&queue,nullptr,nullptr,0,nullptr)&&queue){
        const HRESULT hr=GammaHostLevel(queue,&level);
        R_ASSERT2(SUCCEEDED(hr),"GRE requires a direct queue supporting R4");
        GammaIdentifyGpu(static_cast<IUnknown*>(queue));
    }else{
        // The offscreen Device12 enforces the same baseline on the selected
        // adapter when the first level is submitted. No swap chain is needed.
        GammaIdentifyGpu(nullptr);
        level=D3D_FEATURE_LEVEL_11_0;
        Msg("* GRE Frame12: offscreen readback");
    }
    desc.Windowed=TRUE;
    return true;
}
static HRESULT GammaRasterDevice(D3D_DRIVER_TYPE driver,UINT flags,D3D_FEATURE_LEVEL* levels,UINT count,
        DXGI_SWAP_CHAIN_DESC* desc,IDXGISwapChain** chain,ID3D11Device** device,
        D3D_FEATURE_LEVEL* level,ID3D11DeviceContext** context){
    *chain=nullptr;
    auto* host=GammaPlayActive;
    static HMODULE d3d=LoadLibraryExW(L"d3d11.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!d3d)return E_NOINTERFACE;
    if(host){
        auto create=reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(d3d,"D3D11CreateDevice"));
        desc->Windowed=TRUE;
        if(!create)return E_NOINTERFACE;
        return create(nullptr,driver,nullptr,flags,levels,count,D3D11_SDK_VERSION,device,level,context);
    }
    auto standalone=reinterpret_cast<decltype(&D3D11CreateDeviceAndSwapChain)>(GetProcAddress(d3d,"D3D11CreateDeviceAndSwapChain"));
    if(!standalone)return E_NOINTERFACE;
    return standalone(nullptr,driver,nullptr,flags,levels,count,D3D11_SDK_VERSION,desc,chain,device,level,context);
}
bool GammaOpenRaster(){
    if(GammaPlayActive&&GammaPlayActive->simulationOnly)return false;
    if(HW.pDevice)return true;
    D3D_FEATURE_LEVEL requested=D3D_FEATURE_LEVEL_11_0,level={};
    ID3D11Device* gpu=nullptr;
    ID3D11DeviceContext* ctx=nullptr;
    IDXGISwapChain* chain=nullptr;
    auto hr=GammaRasterDevice(HW.m_DriverType,0,&requested,1,&HW.m_ChainDesc,&chain,&gpu,&level,&ctx);
    if(FAILED(hr)){
        Msg("! GRE raster: cannot create compatibility device (0x%08x)",hr);
        return false;
    }
    HW.pDevice=gpu;
    HW.pContext=ctx;
    HW.m_pSwapChain=chain;
    HW.FeatureLevel=level;
    Msg("* GRE raster: compatibility device created");
    extern void GammaCreateRasterResources();
    GammaCreateRasterResources();
    return true;
}
static HRESULT GammaOffscreen(ID3D11Device* gpu,const DXGI_SWAP_CHAIN_DESC& source,ID3D11Texture2D** out){
    D3D11_TEXTURE2D_DESC d={};
    d.Width=source.BufferDesc.Width;d.Height=source.BufferDesc.Height;
    d.MipLevels=1;d.ArraySize=1;d.Format=source.BufferDesc.Format;
    d.SampleDesc=source.SampleDesc;d.BindFlags=D3D11_BIND_RENDER_TARGET;
    return gpu->CreateTexture2D(&d,nullptr,out);
}
HRESULT GammaBackBuffer(ID3D11Texture2D** out){
    *out=nullptr;
    if(HW.m_pSwapChain)return HW.m_pSwapChain->GetBuffer(0,__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(out));
    auto it=HW.viewPortsRTZB.find(MAIN_VIEWPORT);
    if(it==HW.viewPortsRTZB.end()||!it->second.baseRT)return E_FAIL;
    ID3D11Resource* resource=nullptr;
    it->second.baseRT->GetResource(&resource);
    if(!resource)return E_FAIL;
    *out=static_cast<ID3D11Texture2D*>(resource);
    return S_OK;
}
