// Embedded R4 keeps the lightweight controller on the native path. Build
// the old GPU pipeline only at a consumer that needs its surfaces.
namespace GammaLevelResidency {
static bool deferRasterTargets(){
    auto* host=GammaPlayActive;
    if(host&&host->simulationOnly)return true;
    void* queue=nullptr;
    return host&&host->surface&&host->surface(host->self,&queue,nullptr,nullptr,0,nullptr)&&queue;
}

static void reportTargets(CRenderTarget& t,const char* phase){
    auto present=[](ref_rt& r){return r&&r->pSurface?1u:0u;};
    unsigned gb=present(t.rt_Position)+present(t.rt_Normal)+present(t.rt_Color)+
                present(t.rt_Accumulator)+present(t.rt_Accumulator_temp)+present(t.rt_MSAADepth);
    unsigned sm=present(t.rt_smap_depth)+present(t.rt_smap_depth_minmax);
    Msg("* GRE targets: %s gbuffer=%u shadows=%u post=%u ready=%u generic=%u capture=%u",phase,gb,sm,
        t.GammaPostSurfaces(),unsigned(t.GammaReady()),present(t.rt_Generic_0),unsigned(t.t_ss_async!=nullptr));
}

bool ensureTargets(CRenderTarget& t){return t.GammaEnsureTargets();}
}

bool CRenderTarget::GammaEnsureTargets(){
    if(gammaReady)return true;
    if(gammaBuilding)return false;
    gammaBuilding=true;
    extern bool GammaOpenRaster();
    bool cold=!HW.pDevice;
    if(cold&&!GammaOpenRaster()){gammaBuilding=false;return false;}
    // The first compatibility frame may have skipped the normal Clear.
    if(!HW.pBaseRT){
        HW.GammaCreateViews();
        HW.SwitchVP(RImplementation.currentViewPort);
        const float clear[4]={};
        HW.pContext->ClearRenderTargetView(HW.pBaseRT,clear);
        HW.pContext->ClearDepthStencilView(HW.pBaseZB,D3D11_CLEAR_DEPTH|D3D11_CLEAR_STENCIL,1.f,0);
    }
    if(cold){
        RCache.OnFrameBegin();
        RCache.set_CullMode(CULL_CW);
        RCache.set_CullMode(CULL_CCW);
        RImplementation.rmNormal();
    }
    GammaBuildTargets(gammaSamples);
    if(GammaPlayActive)
        u_setrt(Device.dwWidth,Device.dwHeight,HW.pBaseRT,nullptr,nullptr,HW.pBaseZB);
    gammaReady=true;
    color_map_manager.SetTextures(gammaMaps[0],gammaMaps[1]);
    gammaBuilding=false;
    if(GammaPlayActive){
        if(RImplementation.currentViewPort==SECONDARY_WEAPON_SCOPE)
            SwitchViewPort(SECONDARY_WEAPON_SCOPE);
        GammaLevelResidency::reportTargets(*this,"compatibility");
    }
    return true;
}

// xrGame camera effects provide up to two display-space gradient textures.
// Read the centre line of mip zero from the mounted DDS once per name.
namespace GammaCameraMap {
static bool decode(IReader& reader,unsigned* out){
    if(reader.length()<128)return false;
    const auto* data=static_cast<const unsigned char*>(reader.pointer());
    auto field=[data](unsigned offset){
        u32 value;memcpy(&value,data+offset,sizeof value);return value;
    };
    if(field(0)!=0x20534444||field(4)!=124||field(76)!=32||
       !(field(80)&64)||(field(80)&4)||field(88)!=32)return false;
    const unsigned w=field(16),h=field(12);
    if(!w||!h||w>8192||h>8192)return false;
    const unsigned stride=(field(8)&8)?field(20):w*4;
    if(stride<w*4||stride>(reader.length()-128)/h)return false;
    const unsigned r=field(92),b=field(100);
    if(field(96)!=0xff00||!((r==255&&b==0xff0000)||(r==0xff0000&&b==255)))return false;
    const unsigned char *row=data+128+((h-1)/2)*stride;
    const unsigned char *next=(h&1)?row:row+stride;
    for(unsigned x=0;x<256;++x){
        const float at=clampr((x+.5f)*float(w)/256.f-.5f,0.f,float(w-1));
        const unsigned lo=unsigned(at),hi=(lo+1<w)?lo+1:lo;
        out[x]=0;
        for(unsigned j=0;j<3;++j){
            const unsigned channel=r==255?j:2-j;
            const float a=.5f*(row[4*lo+channel]+next[4*lo+channel]);
            const float c=.5f*(row[4*hi+channel]+next[4*hi+channel]);
            out[x]|=unsigned(a+(c-a)*(at-lo)+.5f)<<(j*8);
        }
    }
    return true;
}
static bool load(const shared_str& name,unsigned* table){
    if(!name.size()||name.size()>230||strstr(*name,"..")||strchr(*name,':'))return false;
    string_path fn;
    if(!FS.exist(fn,"$game_textures$",*name,".dds"))return false;
    auto* input=FS.r_open(fn);
    if(!input)return false;
    const bool ok=decode(*input,table);
    FS.r_close(input);
    if(!ok)Msg("! GRE camera: unsupported colour map %s",*name);
    return ok;
}
}
void CRenderTarget::GammaGradient(unsigned* table,float& strength){
    if(!_valid(param_color_map_influence)||!(param_color_map_influence>0.f))return;
    for(unsigned i=0;i<2;i++){
        if(gammaMaps[i]==gammaRead[i])continue;
        gammaRead[i]=gammaMaps[i];
        gammaValid[i]=GammaCameraMap::load(gammaMaps[i],gammaRamp[i]);
    }
    if(!gammaValid[0]&&!gammaValid[1])return;
    const unsigned* a=gammaRamp[gammaValid[0]?0:1];
    const unsigned* b=gammaRamp[gammaValid[1]?1:0];
    const float mix=_valid(param_color_map_interpolate)?clampr(param_color_map_interpolate,0.f,1.f):0.f;
    strength=clampr(param_color_map_influence,0.f,1.f);
    for(unsigned x=0;x<256;++x){
        unsigned rgb=0;
        for(unsigned shift=0;shift<24;shift+=8){
            const float l=float((a[x]>>shift)&255),r=float((b[x]>>shift)&255);
            rgb|=unsigned(l+(r-l)*mix+.5f)<<shift;
        }
        table[x]=rgb;
    }
}
