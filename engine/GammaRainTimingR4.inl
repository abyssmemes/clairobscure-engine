// Optional GRE measurements. Keep each weather sample with its timestamp pair.
// The Horizon timer polls completed slots without flushing or waiting for the GPU.
#include <wrl/client.h>
#include <unordered_map>
#include <DirectXPackedVector.h>
extern ENGINE_API Fvector4 ps_gamma_shafts;
extern ENGINE_API Fvector4 ps_gamma_occlusion;
extern ENGINE_API Fvector4 ps_gamma_eye;
extern ENGINE_API float ps_gamma_meter;
extern ENGINE_API Fvector4 ps_gamma_ssr;
extern ENGINE_API Fvector4 ps_gamma_wet_shape;
extern ENGINE_API Fvector4 ps_gamma_wet_response;
extern ENGINE_API Fvector4 ps_gamma_wet_objects;
namespace GammaRainTiming {
    using Microsoft::WRL::ComPtr;
    static void dx(HRESULT hr){CHK_DX(hr);}
    #include "GammaGpuBudget.inl"
    extern const bool enabled=wcsstr(GetCommandLineW(),L"--gre-rain-timing")!=nullptr;
    // Test-only readback before lighting. A dark floor alone cannot establish
    // whether the rain shadow actually blocked the G-buffer gloss contribution.
    extern const bool inspectEye=wcsstr(GetCommandLineW(),L"--gre-eye")!=nullptr;
    static const bool inspectRain=wcsstr(GetCommandLineW(),L"--gre-rain-compare")!=nullptr;
    static const bool inspectGloss=wcsstr(GetCommandLineW(),L"--gre-wet-shelter")!=nullptr;
    static const bool inspectPools=wcsstr(GetCommandLineW(),L"--gre-puddles")!=nullptr;
    extern const bool inspectSsr=wcsstr(GetCommandLineW(),L"--gre-ssr-pairs")!=nullptr;
    extern const bool compareSsr=wcsstr(GetCommandLineW(),L"--gre-ssr-compare")!=nullptr;
    constexpr unsigned cropW=240,cropH=160;
    template<class Read>
    static bool readCrop(ID3D11Texture2D* color,DXGI_FORMAT format,Read read,UINT x=520,UINT y0=200,bool scalar=false,bool scope=false){
        if(!color)return false;
        D3D11_TEXTURE2D_DESC desc{};
        color->GetDesc(&desc);
        if(scope?(x+cropW>desc.Width || y0+cropH>desc.Height):
           (desc.Width!=(scalar?1:1280) || desc.Height!=(scalar?1:720)))return false;
        if(desc.SampleDesc.Count!=1 ||
            desc.Format!=format)return false;
        if(!scalar){desc.Width=cropW;desc.Height=cropH;}
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=desc.MiscFlags=0;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> crop;
        if(FAILED(HW.pDevice->CreateTexture2D(&desc,nullptr,&crop)))return false;
        D3D11_BOX box{x,y0,0,x+desc.Width,y0+desc.Height,1};
        HW.pContext->CopySubresourceRegion(crop.Get(),0,0,0,0,color,0,&box);
        D3D11_MAPPED_SUBRESOURCE pixels{};
        if(FAILED(HW.pContext->Map(crop.Get(),0,D3D11_MAP_READ,0,&pixels)))return false;
        for(unsigned y=0;y<desc.Height;++y)
            read(static_cast<const unsigned char*>(pixels.pData)+y*pixels.RowPitch,y);
        HW.pContext->Unmap(crop.Get(),0);
        return true;
    }
    extern const bool inspectShafts=wcsstr(GetCommandLineW(),L"--gre-shafts")!=nullptr;
    void shafts(ID3D11Texture2D* texture,bool volume){
        double sum=0;
        unsigned lit=0,bad=0;
        if(readCrop(texture,volume?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM,
            [&](const unsigned char* row,unsigned){
                for(unsigned x=0;x<cropW;++x){
                    const float g=volume?DirectX::PackedVector::XMConvertHalfToFloat(
                        reinterpret_cast<const unsigned short*>(row)[4*x+1]):row[4*x+1]/255.f;
                    if(!std::isfinite(g)||g<0)++bad;
                    sum+=g;lit+=g>.0001f;
                }
            }))Msg("* GRE shaft frame=%u mode=%.0f pass=%s pixels=%u sum=%.5f invalid=%u",
                Device.dwFrame,::ps_gamma_shafts.x,volume?"volume":"screen",lit,sum,bad);
    }
    const bool inspectAo=wcsstr(GetCommandLineW(),L"--gre-ao")!=nullptr;
    void sampleSun(ID3D11Texture2D* light,float green){
        if(::ps_gamma_occlusion.x<0 || ::ps_gamma_occlusion.w<=0)return;
        double sum=0;unsigned lit=0;
        if(readCrop(light,DXGI_FORMAT_R16G16B16A16_FLOAT,[&](const unsigned char* row,unsigned){
            for(unsigned x=0;x<cropW;++x){
                float y=DirectX::PackedVector::XMConvertHalfToFloat(((const unsigned short*)row)[4*x+1]);
                sum+=y;lit+=y>.001f;
            }
        }))Msg("* GRE sun frame=%u light=%.3f contact=%.2f pixels=%u sum=%.5f",Device.dwFrame,green,
            ::ps_gamma_occlusion.w,lit,sum);
    }
    void sampleEye(ID3D11Texture2D* exposure){
        if(ps_gamma_eye.x<0.f)return;
        readCrop(exposure,DXGI_FORMAT_R32_FLOAT,[](const unsigned char* bytes,unsigned){
            float scale;
            memcpy(&scale,bytes,sizeof(scale));
            Msg("* GRE eye frame=%u gain=%.4f meter=%.3f dt=%.7f scale=%.7f bloom=%.3f",
                Device.dwFrame,ps_gamma_eye.x,ps_gamma_meter,Device.fTimeDelta,scale,ps_gamma_eye.w);
        },0,0,true);
    }
    void sampleScopeSsr(ID3D11Texture2D* image,float divisor,float weight,bool save){
        D3D11_TEXTURE2D_DESC desc{};
        image->GetDesc(&desc);
        const auto width=UINT(desc.Width/divisor),height=UINT(desc.Height/divisor);
        unsigned covered=0;
        const bool sampled=width>=cropW && height>=cropH && readCrop(image,DXGI_FORMAT_R8G8B8A8_UNORM,
            [&](const unsigned char* row,unsigned){
                for(unsigned i=0;i<cropW;i++)covered+=row[4*i+3]>0;
            },(width-cropW)/2,height-cropH,false,true);
        Msg("* GRE SSR scope frame=%u size=%ux%u weight=%.2f save=%d read=%d covered=%u",
            Device.dwFrame,width,height,weight,int(save),int(sampled),covered);
    }
    // Compare two draws of one frame before filtering. Only the history weight
    // changes. The second draw uses the scratch buffer reserved for blur.
    void sampleSsr(ID3D11Texture2D* blended,ID3D11Texture2D* raw,float divisor,float weight){
        const UINT x=UINT(640/divisor)-cropW/2,y=UINT(520/divisor)-cropH/2;
        static std::vector<unsigned char> current(cropW*cropH*4);
        if(!readCrop(blended,DXGI_FORMAT_R8G8B8A8_UNORM,[&](const unsigned char* row,unsigned i){
            memcpy(current.data()+cropW*4*i,row,cropW*4);
        },x,y))return;
        unsigned covered=0,different=0,invalid=0;
        if(!readCrop(raw,DXGI_FORMAT_R8G8B8A8_UNORM,[&](const unsigned char* row,unsigned i){
            auto p=current.data()+cropW*4*i;
            for(unsigned j=0;j<cropW;++j,p+=4,row+=4){
                if(p[3]!=row[3])++invalid;
                if(!row[3])continue;
                ++covered;
                if(memcmp(p,row,3))++different;
            }
        },x,y))return;
        Msg("* GRE SSR pair frame=%u scale=%.2f weight=%.2f covered=%u changed=%u invalid=%u",
            Device.dwFrame,1.f/divisor,weight,covered,different,invalid);
    }
    // Test-only side-by-side trace at the tree line. Both signals use the same
    // G-buffer and camera. Only compare consecutive pixels still classified as foliage.
    static void sampleTreeRays(ID3D11Texture2D* comparison){
        static unsigned char prior[cropH][cropW][4]{};
        unsigned leaves=0,lit=0,pairs=0,noise[2]={},power[2]={};
        if(!readCrop(comparison,DXGI_FORMAT_R8G8B8A8_UNORM,[&](const unsigned char* p,unsigned y){
            for(unsigned x=0;x<cropW;++x,p+=4){
                auto old=prior[y][x];
                if(p[3]){
                    ++leaves;
                    lit+=p[1]>0;
                    const bool same=old[3] && abs(int(p[2])-int(old[2]))<3;
                    pairs+=same;
                    for(unsigned k=0;k<2;k++){
                        power[k]+=p[k];
                        if(same)noise[k]+=abs(int(old[k])-int(p[k]));
                    }
                }
                memcpy(old,p,4);
            }
        },520,260))return;
        Msg("* GRE SSR trees leaves=%u lit=%u pairs=%u change=%u/%u power=%u/%u",
            leaves,lit,pairs,noise[0],noise[1],power[0],power[1]);
    }
    void compareHistory(ID3D11Texture2D* comparison){
        static const bool trees=wcsstr(GetCommandLineW(),L"--gre-ssr-trees")!=nullptr;
        if(trees){sampleTreeRays(comparison);return;}
        // RGB stores errors of the three filters. Alpha marks changed reflected depth.
        unsigned covered=0,moved=0,sums[3]={},peak=0,stable=0;
        if(!readCrop(comparison,DXGI_FORMAT_R8G8B8A8_UNORM,[&](const unsigned char* p,unsigned){
            for(unsigned x=0;x<cropW;++x,p+=4){
                if(p[3])++covered;
                if(p[3]!=255){
                    if(p[3] && p[0])++stable;
                    continue;
                }
                ++moved;
                for(unsigned k=0;k<3;++k)sums[k]+=p[k];
                peak=std::max(peak,unsigned(p[0]));
            }
        },520,440))return;
        Msg("* GRE SSR compare frame=%u covered=%u moved=%u r4=%u axr=%u gamma=%u peak=%u stable=%u",
            Device.dwFrame,covered,moved,sums[0],sums[1],sums[2],peak,stable);
    }
    // In the isolated comparison the two normal effects are off. The test
    // shader uses the unused RGB of the accumulator for the two references
    // and a validity marker. Alpha remains the real film applied by R4.
    static void sampleRain(ID3D11Texture2D* patch){
        if(ps_gamma_wet_shape.x<.5f||ps_gamma_wet_objects.y!=0||ps_gamma_wet_objects.z!=0)return;
        auto& env=g_pGamePersistent->Environment();
        if(env.wetness_accum<EPS_L)return;
        double sum[3]={};
        unsigned valid=0,bad=0;
        if(!readCrop(patch,DXGI_FORMAT_R16G16B16A16_FLOAT,[&](const unsigned char* row,unsigned){
            for(unsigned x=0;x<cropW;++x){
                unsigned short p[4];
                memcpy(p,row+x*8,sizeof(p));
                if(p[2]!=0x4000)continue; // exactly 2, outside the normal vector range
                ++valid;
                for(unsigned c=0;c<3;++c){
                    float v=DirectX::PackedVector::XMConvertHalfToFloat(p[c==2?3:c]);
                    if(!(v>=0 && v<=.201f))++bad;
                    else sum[c]+=v;
                }
            }
        }))return;
        double scale=valid?1./valid:0.;
        Msg("* GRE rain comparison y=%.2f rain=%.3f wet=%.6f strength=%.2f count=%u invalid=%u axr=%.6f gamma=%.6f r4=%.6f",
            Device.vCameraPosition.y,env.CurrentEnv->rain_density,env.wetness_accum,ps_gamma_wet_objects.x,
            valid,bad,sum[0]*scale,sum[1]*scale,sum[2]*scale);
    }
    static void sampleGloss(ID3D11Texture2D* color){
        if(ps_gamma_wet_shape.x<.5f)return;
        static float priorFilm=-1,priorGloss=-1;
        const float film=ps_gamma_wet_response.y, gloss=ps_gamma_wet_objects.x;
        if(film==priorFilm && gloss==priorGloss)return;
        unsigned sum=0;
        if(!readCrop(color,DXGI_FORMAT_R8G8B8A8_UNORM,[&](const unsigned char* row,unsigned){
            for(unsigned x=0;x<cropW;++x)sum+=row[x*4+3];
        }))return;
        Msg("* GRE wet buffer film=%.2f object=%.2f gloss=%.4f",film,gloss,float(sum)/(cropW*cropH));
        priorFilm=film;priorGloss=gloss;
    }
    // Compare packed normal changes only where gloss confirms a pool.
    // No readback or history allocation on the regular Play path.
    static void samplePools(ID3D11Texture2D* color,ID3D11Texture2D* position){
        if(ps_gamma_wet_shape.x<.5f || ps_gamma_wet_response.x!=1.f || ps_gamma_wet_response.y!=0.f)return;
        struct Pixel {unsigned normal; bool wet;};
        static std::vector<Pixel> history(cropW*cropH);
        bool wet[cropH][cropW];
        if(!readCrop(color,DXGI_FORMAT_R8G8B8A8_UNORM,[&](const unsigned char* row,unsigned y){
            for(unsigned x=0;x<cropW;++x)wet[y][x]=row[x*4+3]>=128;
        }))return;
        unsigned count=0,changed=0,invalid=0;
        if(!readCrop(position,DXGI_FORMAT_R16G16B16A16_FLOAT,[&](const unsigned char* row,unsigned y){
            for(unsigned x=0;x<cropW;++x){
                unsigned packed;
                memcpy(&packed,row+8*x,sizeof(packed));
                auto& old=history[y*cropW+x];
                if(wet[y][x]){
                    ++count;
                    // 0x3c00 is half-float 1. Includes NaNs and infinities.
                    if((packed&0x7fff)>0x3c00 || ((packed>>16)&0x7fff)>0x3c00)++invalid;
                    if(old.wet && old.normal!=packed)++changed;
                }
                old={packed,wet[y][x]};
            }
        }))return;
        Msg("* GRE pools size=%.2f ripple=%.2f count=%u changed=%u invalid=%u",
            ps_gamma_wet_shape.z,ps_gamma_wet_response.z,count,changed,invalid);
    }
    static GpuBudget timer;
    extern const bool timeSsr=wcsstr(GetCommandLineW(),L"--gre-ssr-timing")!=nullptr;
    // Rain and SSR timing modes are mutually exclusive. Each timestamp
    // retains the settings active at submission, even across profile changes.
    struct SsrTag {u32 frame; Fvector4 settings; bool depth,shared;};
    static SsrTag ssrTags[std::size(timer.ring)];
    void startSsr(bool depth,bool shared){
        auto& tag=ssrTags[timer.slot];
        const auto count=timer.samples;
        timer.begin(HW.pDevice,HW.pContext,true);
        if(count!=timer.samples)
            Msg("* GRE SSR frame=%u scale=%.2f blur=%.2f history=%.2f depth=%d shared=%d ms=%.6f",
                tag.frame,tag.settings.y,tag.settings.z,tag.settings.w,int(tag.depth),int(tag.shared),timer.lastMs);
        if(timer.recording)tag={Device.dwFrame,ps_gamma_ssr,depth,shared};
    }
    void endSsr(){timer.finish(HW.pContext);}
    struct Tag {u32 frame; float rain,wet; int normals;};
    static Tag tags[8];
    static_assert(std::size(tags)==std::size(timer.ring));
    struct Selection {u32 frame;float range,edge;bool nearPass;};
    static auto& ground(){
        static std::unordered_map<const dxRender_Visual*,Selection> state;
        return state;
    }
    void release(){
        if(enabled||timeSsr)timer=GpuBudget{};
        if(enabled)ground().clear();
    }
    // Track only a real terrain pair selected on consecutive frames. Changes
    // caused by moving the range slider or camera cuts don't count as walking.
    void terrain(dxRender_Visual* visual,bool nearPass,float edge,float range){
        auto matches=[&](int index,const char* name){
            auto& element=visual->shader->E[index];
            if(!element || !element->passes.size())return false;
            auto& ps=element->passes[0]->ps;
            return ps && ps->cName.size() && strstr(*ps->cName,name);
        };
        if(!matches(SE_R2_NORMAL_HQ,"deffer_terrain_high") ||
           !matches(SE_R2_NORMAL_LQ,"deffer_impl_flat"))return;
        auto& old=ground()[visual];
        if(old.frame+1==Device.dwFrame && old.range==range && old.nearPass!=nearPass &&
           fabsf(edge-old.edge)<.25f)
            Msg("* GRE wet LOD frame=%u range=%.4f edge=%.4f to=%.4f hq=%d",
                Device.dwFrame,range,old.edge,edge,int(nearPass));
        old={Device.dwFrame,range,edge,nearPass};
    }
    void normal(bool apply){
        if(timer.recording)tags[timer.slot].normals=apply?1:0;
    }
    static Tag completed;
    static bool valid;
    static void begin(){
        auto& tag=tags[timer.slot];
        const auto count=timer.samples;
        auto& env=g_pGamePersistent->Environment();
        Tag next{Device.dwFrame,env.CurrentEnv->rain_density,env.wetness_accum,-1};
        timer.begin(HW.pDevice,HW.pContext,true);
        valid=timer.samples!=count;
        if(valid)completed=tag;
        if(timer.recording)tag=next;
    }
    static void finish(){
        timer.finish(HW.pContext);
        if(valid)
            Msg("* GRE rain frame=%u rain=%.4f wet=%.4f ms=%.6f normals=%d",
                completed.frame,completed.rain,completed.wet,timer.lastMs,completed.normals);
    }
}
