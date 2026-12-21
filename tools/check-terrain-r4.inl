#include "../engine/GammaWetR4.inl"
#include <array>
#include <cmath>

// Compile the local profile's Terrain High against the same R4 packing ABI.
// Only Monolith's motion-vector output is excluded from this two-MRT test.
static std::string poolReference(char** paths){
    auto read=[](const char* path){
        std::ifstream input(path,std::ios::binary);
        assert(input);
        return std::string(std::istreambuf_iterator<char>(input),{});
    };
    std::string text=read(paths[0]);
    auto replace=[&](const std::string& token,const std::string& value){
        auto p=text.find(token);
        assert(p!=std::string::npos && text.find(token,p+token.size())==std::string::npos);
        text.replace(p,token.size(),value);
    };
    replace("#include \"screenspace_mvectors.h\"","");
    replace("O.velocity = ssfx_mv_calc(I.vel_curr, I.vel_prev, 0, 0);","");
    replace("#include \"screenspace_common_ripples.h\"",read(paths[1]));
    replace("#include \"settings_screenspace_PUDDLES.h\"",read(paths[2]));
    replace("#include \"settings_screenspace_TERRAIN.h\"",read(paths[3]));
    return text;
}

// Render both AXR pixel shaders on the adapter. Each column advances by one
// metre. Compare both MRTs where the two materials must be interchangeable.
static void terrainTest(ID3D11Device* d,ID3D11DeviceContext* ctx,char** reference,bool details=false){
    if(!details)for(bool msaa:{false,true}){
        const std::string file=shaderPath+(msaa?"rain_patch_normal_msaa.ps":"rain_patch_normal_nomsaa.ps");
        std::ifstream input(file,std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(input),{}),source;
        assert(GammaWetR4::rain((const DWORD*)original.data(),UINT(original.size()),source));
        auto code=compile(source,file.c_str(),"ps_5_0",msaa);
        ComPtr<ID3D11PixelShader> rain;
        assert(SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&rain)));
    }
    if(!details)for(auto name:{"ssfx_ssr.ps","ssfx_ssr_blur.ps","ssfx_ssr_combine.ps"}){
        std::string file=shaderPath+name;
        std::ifstream input(file,std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(input),{}),source;
        auto* bytes=reinterpret_cast<const DWORD*>(original.data());
        if(!strcmp(name,"ssfx_ssr.ps")){
            std::ifstream rays(shaderPath+"screenspace_reflections.h",std::ios::binary);
            assert(GammaSsrR4::adapt(bytes,UINT(original.size()),source,std::string(std::istreambuf_iterator<char>(rays),{})));
        }
        else assert(GammaSsrR4::edges(bytes,UINT(original.size()),source,strstr(name,"blur")!=nullptr));
        for(bool msaa:{false,true}){
            auto code=compile(source,file.c_str(),"ps_5_0",msaa);
            ComPtr<ID3D11PixelShader> ps;
            assert(SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
        }
    }
    constexpr unsigned width=128;
    using Pixel=std::array<float,4>;
    using Row=std::array<Pixel,width>;
    using Targets=std::array<Row,2>;
    D3D11_TEXTURE2D_DESC td{};
    td.Width=width;td.Height=td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;
    td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> output[2],copy;
    ComPtr<ID3D11RenderTargetView> view[2];
    for(int i=0;i<2;++i){
        assert(SUCCEEDED(d->CreateTexture2D(&td,nullptr,&output[i])));
        assert(SUCCEEDED(d->CreateRenderTargetView(output[i].Get(),nullptr,&view[i])));
    }
    td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    assert(SUCCEEDED(d->CreateTexture2D(&td,nullptr,&copy)));
    td.Width=1;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;td.Usage=D3D11_USAGE_IMMUTABLE;td.CPUAccessFlags=0;
    auto tex=[&](Pixel p){
        D3D11_SUBRESOURCE_DATA data{p.data(),sizeof(Pixel)};
        ComPtr<ID3D11Texture2D> t;
        ComPtr<ID3D11ShaderResourceView> srv;
        assert(SUCCEEDED(d->CreateTexture2D(&td,&data,&t)));
        assert(SUCCEEDED(d->CreateShaderResourceView(t.Get(),nullptr,&srv)));
        return srv;
    };
    auto base=tex({.32f,.26f,.15f,.7f}),bump=tex({.75f,1.f,.5f,.5f});
    auto matte=tex({.04f,1.f,.5f,.5f});
    auto drop=tex({.95f,1.f,.1f,.125f});
    auto mask=tex({1,0,0,0}),open=tex({0,0,0,0});
    D3D11_SAMPLER_DESC sd{};sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxAnisotropy=1;
    ComPtr<ID3D11SamplerState> sampler;
    assert(SUCCEEDED(d->CreateSamplerState(&sd,&sampler)));
    struct Pool {float size=0,gloss=0,film=.4f,ripple=0,rain=0,time=0;bool overhead=false,splash=false;};
    enum class Source { Profile, Disabled, Stock, Gamma };
    // Same G-buffer, camera and textures for stock, profile and audited SSS.
    Pixel detailProfile{24,1,1,1};
    auto micro=tex({.35f,.18f,.6f,.85f}),offset=tex({.5f,.5f,.5f,0});
    // V maps directly to red at the grazing test angle. A constant height
    // map makes the expected direction and distance cutoff unambiguous.
    std::array<Pixel,1024> ramp{};
    for(unsigned y=0;y<ramp.size();++y)ramp[y]={float(y)/ramp.size(),.4f,.7f,.2f};
    auto relief=tex({.2f,.2f,.2f,.2f});
    td.Height=UINT(ramp.size());
    D3D11_SUBRESOURCE_DATA strip{ramp.data(),sizeof(Pixel)};
    ComPtr<ID3D11Texture2D> gradient;
    ComPtr<ID3D11ShaderResourceView> rampView;
    assert(SUCCEEDED(d->CreateTexture2D(&td,&strip,&gradient)));
    assert(SUCCEEDED(d->CreateShaderResourceView(gradient.Get(),nullptr,&rampView)));
    bool parallax=false,refine=false;
    float reliefHeight=.04f,reliefDistance=20,objectAO=.5f;
    auto draw=[&](bool distant,bool enabled,float wet,bool covered,float range,Pool pool=Pool{},Source mode=Source::Profile){
        const std::string file=shaderPath+(details?"deffer_base_bump.ps":distant?"deffer_impl_flat.ps":"deffer_terrain_high_flat_d.ps");
        std::ifstream input(file,std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(input),{}),source;
        if(details){
            source="#define USE_TDETAIL\n#define USE_TDETAIL_BUMP\n"+original;
            if(parallax)source="#define ALLOW_STEEPPARALLAX 1\n#define USE_STEEPPARALLAX 1\n"+source;
            if(mode==Source::Gamma){
                std::ifstream sload(reference[0],std::ios::binary);
                assert(sload);
                const std::string include="#include \"sload.h\"";
                std::ifstream features(reference[1]),es(reference[2]);
                std::string checks(std::istreambuf_iterator<char>(features),{}),defs(std::istreambuf_iterator<char>(es),{});
                assert(checks.find("#include \"check_screenspace_ES.h\"")!=std::string::npos);
                assert(GammaDetailR4::compact(defs)=="#defineSSFX_ENHANCED_SHADERS");
                std::string header(std::istreambuf_iterator<char>(sload),{});
                const std::string check="#include \"check_screenspace.h\"";
                header.replace(header.find(check),check.size(),defs);
                source.replace(source.find(include),include.size(),header);
            }else if(mode==Source::Profile){
                assert(GammaDetailR4::adapt(source.data(),source.size(),source));
            }
        }else if(mode==Source::Gamma)source=poolReference(reference);
        else if(mode==Source::Stock)source=original;
        else assert(GammaWetR4::terrain((const DWORD*)original.data(),UINT(original.size()),source,distant));
        if(parallax && mode==Source::Profile)source=std::string("#define ")+(details?"SSFX_POM_REFINE ":"SSFX_TERRA_POM_REFINE ")+(refine?"1\n":"0\n")+source;
        if(!details && mode!=Source::Profile)source="#define SSFX_PUDDLES\n"+source;
        if(enabled && !covered && wet>0 && range==100){
            // Compile with AXR's own puddle switch as well as the profile-only path.
            auto msaa=compile("#define SSFX_PUDDLES\n"+source,file.c_str(),"ps_5_0",true);
            ComPtr<ID3D11PixelShader> variant;
            assert(SUCCEEDED(d->CreatePixelShader(msaa->GetBufferPointer(),msaa->GetBufferSize(),nullptr,&variant)));
        }
        auto code=compile(source,file.c_str(),"ps_5_0");
        ComPtr<ID3D11PixelShader> ps;
        assert(SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
        ComPtr<ID3D11ShaderReflection> r;
        assert(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&r))));
        D3D11_SHADER_DESC desc{};r->GetDesc(&desc);
        bool foundMask=false;
        for(UINT i=0;i<desc.BoundResources;++i){
            D3D11_SHADER_INPUT_BIND_DESC binding{};
            assert(SUCCEEDED(r->GetResourceBindingDesc(i,&binding)));
            const std::string name=binding.Name;
            if(binding.Type==D3D_SIT_SAMPLER)ctx->PSSetSamplers(binding.BindPoint,1,sampler.GetAddressOf());
            if(binding.Type==D3D_SIT_TEXTURE){
                if(distant)assert(name=="s_base"||name=="s_puddles_mask");
                foundMask|=name=="s_puddles_mask";
                auto srv=name=="s_rainsplash" && pool.splash?drop:name=="s_puddles_mask"?(covered?mask:open):name=="s_mask"?mask:
                    name=="s_dn_r"||(name=="s_puddles_normal"&&range==100)?(name=="s_dn_r"&&pool.splash?matte:bump):name=="s_base"||name=="s_dt_r"?base:open;
                if(details)srv=name=="s_detailBumpX"?offset:name=="s_detailBump"||name=="s_detail"?micro:
                    name=="s_base"?base:name=="s_bump"?bump:open;
                if(parallax){
                    if(name==(details?"s_base":"s_dt_r"))srv=rampView;
                    if(name=="s_bumpX"||name=="s_height_r")srv=relief;
                }
                ctx->PSSetShaderResources(binding.BindPoint,1,srv.GetAddressOf());
            }
            if(binding.Type!=D3D_SIT_CBUFFER)continue;
            auto cb=r->GetConstantBufferByName(binding.Name);
            D3D11_SHADER_BUFFER_DESC layout{};assert(SUCCEEDED(cb->GetDesc(&layout)));
            std::vector<float> data(layout.Size/4);
            auto set=[&](const char* key,std::initializer_list<float> values){
                D3D11_SHADER_VARIABLE_DESC v{};
                if(FAILED(cb->GetVariableByName(key)->GetDesc(&v)))return;
                assert(v.Size>=4*values.size());
                std::copy(values.begin(),values.end(),data.begin()+v.StartOffset/4);
            };
            if(details)set("gammaDetailProfile",{detailProfile[0],detailProfile[1],detailProfile[2],detailProfile[3]});
            set("gammaWetShape",{enabled?1.f:0.f,1,pool.size,.5f});
            set("gammaWetResponse",{pool.gloss,pool.film,pool.ripple,1});
            set("rain_params",{pool.rain,wet,0,0});
            set("timers",{pool.time,0,0,0});
            set("parallax",{0,0,1/range,1/range});
            set("normal_strength_params",{1,1,1,1});
            if(parallax){
                set("ssfx_pom",{16,reliefDistance,reliefHeight,objectAO});
                set("ssfx_terrain_pom",{12,reliefDistance,reliefHeight,1});
            }else set("ssfx_terrain_pom",{8,20,.01f,1});
            if(pool.overhead){
                set("m_V",{1,0,0,0,0,-.05f,.9987492f,0,0,-.9987492f,-.05f,0});
                set("m_inv_V",{1,0,0,0,0,-.05f,-.9987492f,0,0,.9987492f,-.05f,0});
            }else for(auto matrix:{"m_inv_V","m_V"})set(matrix,{1,0,0,0,0,1,0,0,0,0,1,0});
            D3D11_BUFFER_DESC b{};b.ByteWidth=layout.Size;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA initial{data.data()};
            ComPtr<ID3D11Buffer> buffer;
            assert(SUCCEEDED(d->CreateBuffer(&b,&initial,&buffer)));
            ctx->PSSetConstantBuffers(binding.BindPoint,1,buffer.GetAddressOf());
        }
        assert(details||foundMask);
        const std::string vertex=std::string(distant?"":"#define USE_TDETAIL\n")+R"(
            #include "common.h"
            #ifdef USE_TDETAIL
                #define OutputType v2p_bumped
            #else
                #define OutputType v2p_flat
            #endif
            OutputType main(uint i:SV_VertexID){
                OutputType o=(OutputType)0;
                float x=i==2?2:0;
                o.position=float4(0,0,x*128,1);
                o.tcdh=float2(x,0);
            #ifdef USE_TDETAIL
                o.M1=float3(1,0,0);o.M2=float3(0,0,1);o.M3=float3(0,1,0);
                #ifdef OVERHEAD
                o.M2=float3(0,.9987492,-.05);o.M3=float3(0,-.05,-.9987492);
                #endif
                o.tcdbump=o.tcdh;
            #else
                o.N=float3(0,1,0);
            #endif
                o.hpos=float4(x*2-1,i==1?3:-1,0,1);
                return o;
            })";
        auto vsCode=compile((pool.overhead?"#define OVERHEAD\n":"")+vertex,file.c_str(),"vs_5_0");
        ComPtr<ID3D11VertexShader> vs;
        assert(SUCCEEDED(d->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,&vs)));
        D3D11_VIEWPORT vp{0,0,float(width),1,0,1};ctx->RSSetViewports(1,&vp);
        ID3D11RenderTargetView* views[]={view[0].Get(),view[1].Get()};
        ctx->OMSetRenderTargets(2,views,nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->Draw(3,0);ctx->ClearState();
        Targets results;
        for(int i=0;i<2;++i){
            ctx->CopyResource(copy.Get(),output[i].Get());
            D3D11_MAPPED_SUBRESOURCE m{};
            assert(SUCCEEDED(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&m)));
            memcpy(results[i].data(),m.pData,sizeof(Row));ctx->Unmap(copy.Get(),0);
        }
        return results;
    };
    parallax=true;
    reliefHeight=details?.035f:.04f;
    reliefDistance=details?12.f:20.f;
    detailProfile={-1,0,0,0};
    auto pom=[&](Source mode){return draw(false,false,0,false,100,Pool{},mode);};
    auto stockPOM=pom(Source::Stock),profilePOM=pom(Source::Profile);
    auto gammaPOM=reference?pom(Source::Gamma):stockPOM;
    if(details){
        objectAO=0;
        auto unshaded=pom(Source::Profile);
        assert(unshaded[1][2][0]>profilePOM[1][2][0]+.001f);
        objectAO=.5f;
    }
    refine=true;
    auto refined=pom(Source::Profile);
    reliefDistance=7.f;
    auto shortPOM=pom(Source::Profile);
    reliefHeight=0;
    auto noPOM=pom(Source::Profile);
    fprintf(stderr,"POM %s red at 2.5m AXR %.6f GAMMA %.6f R4 %.6f refined %.6f flat %.6f at 7.5m %.6f\n",
        details?"object":"terrain",stockPOM[1][2][0],gammaPOM[1][2][0],profilePOM[1][2][0],refined[1][2][0],noPOM[1][2][0],shortPOM[1][7][0]);
    for(unsigned x=0;x<width;++x){
        float v=profilePOM[1][x][0],zero=noPOM[1][x][0];
        assert(std::abs(v-stockPOM[1][x][0])<.00001f);
        assert(std::abs(v-gammaPOM[1][x][0])<.00001f);
        assert(std::abs(v-refined[1][x][0])<.001f);
        if(x>=7)assert(std::abs(shortPOM[1][x][0]-zero)<.00001f);
        if(x>=unsigned(details?12:20))assert(std::abs(v-zero)<.00001f);
        if(x<5)assert(v>zero+.001f);
    }
    parallax=false;
    if(details){
        auto sample=[&](Pixel controls,Source mode=Source::Profile){
            detailProfile=controls;
            return draw(false,false,0,false,40,Pool{},mode);
        };
        auto stock=sample({},Source::Stock);
        auto off=sample({-1,0,0,0});
        auto on=sample({24,1,1,1});
        auto cap=sample({90,1,1,1});
        auto none=sample({24,0,0,0});
        auto gamma=reference?sample({},Source::Gamma):stock;
        auto same=[&](const Targets& a,const Targets& b,int x){
            for(int t=0;t<2;t++)for(int k=0;k<4;k++)
                if(!(std::abs(a[t][x][k]-b[t][x][k])<.00001f)){
                    fprintf(stderr,"Mismatch %s at %d target %d.%d %.9g %.9g\n",&b==&gamma?"GAMMA":&b==&off?"off":&b==&on?"on":"cap",x,t,k,a[t][x][k],b[t][x][k]);
                    abort();
                }
        };
        for(int x=0;x<int(width);x++){
            same(stock,off,x);
            same(stock,gamma,x);
            if(x<15)same(stock,on,x);
            if(x>=24)same(none,on,x);
            if(x>=40)same(none,cap,x);
        }
        for(int i=1;i<=3;i++){
            Pixel weights={24,0,0,0};weights[i]=1;
            auto only=sample(weights);
            for(int j=1;j<=3;j++){
                int t=j==2?0:1,k=j==3?3:0;
                float delta=std::abs(only[t][2][k]-none[t][2][k]);
                assert(i==j?delta>.01f:delta<.00001f);
            }
        }
        for(int x=16;x<=24;x++)assert(on[1][x][0]>on[1][x-1][0]);
        fprintf(stderr,"R4 object details: %s / disabled match AXR, independent RGB / normals / gloss, fade at 24 m and HQ cap 40 m\n",reference?"GAMMA":"stock");
        return;
    }
    Pool pool{1,1,0,2,1,0,true,true};
    auto above=draw(false,true,1,false,100,pool);
    fprintf(stderr,"R4 overhead packed z %.7f, gloss %.4f\n",above[0][12][1],above[1][12][3]);
    assert(above[1][12][3]>.99f);
    float maxZ=0;
    for(const auto& p:above[0]){
        assert(std::isfinite(p[0])&&std::isfinite(p[1]));
        maxZ=std::max(maxZ,std::abs(p[1]));
    }
    fprintf(stderr,"R4 max abs packed z %.7f\n",maxZ);
    assert(maxZ<=1);
    // A constant base-wave texture isolates the time-varying rain term.
    pool.overhead=false;
    pool.ripple=1;
    pool.gloss=.5f;
    auto series=[&](Source mode,bool on,float rain,float strength){
        auto cfg=pool;
        cfg.rain=rain;cfg.ripple=strength;
        auto a=draw(false,on,1,false,100,cfg,mode);
        cfg.time=.25f;
        auto b=draw(false,on,1,false,100,cfg,mode);
        float nearDelta=0,farDelta=0;
        for(int x=0;x<32;++x)for(int k=0;k<2;++k){
            float delta=std::abs(a[0][x][k]-b[0][x][k]);
            assert(std::isfinite(delta));
            (x<15?nearDelta:farDelta)+=delta;
        }
        const char* label=mode==Source::Stock?"AXR":mode==Source::Gamma?"GAMMA":
            mode==Source::Disabled?"R4 profile off":"R4 profile on";
        fprintf(stderr,"R4 terrain %s rain %.1f ripple %.1f near %.6f far %.6f gloss %.4f\n",
            label,rain,strength,nearDelta,farDelta,a[1][1][3]);
        // Stock slope compensation multiplies a flat surface by 1.3,
        // while the profile caps coverage before applying PuddleGloss.
        assert(std::abs(a[1][1][3]-(on?.5f:.52f))<.0001f);
        assert(farDelta<1.e-5f);
        if(rain && strength)assert(nearDelta>.001f);
        else assert(nearDelta<1.e-5f);
        return a;
    };
    auto stock=series(Source::Stock,false,1,1);
    auto disabled=series(Source::Disabled,false,1,1);
    auto profile=series(Source::Profile,true,1,1);
    auto match=[&](const Targets& ref){
        for(int t=0;t<2;++t)for(int x=0;x<32;++x)for(int k=0;k<4;++k)
            assert(std::abs(stock[t][x][k]-ref[t][x][k])<.0001f);
    };
    match(disabled);
    if(reference)match(series(Source::Gamma,false,1,1));
    // Normalization changes magnitude but preserves azimuth.
    for(int x=0;x<32;++x)assert(std::abs(stock[0][x][0]-profile[0][x][0])<.0001f);
    series(Source::Profile,true,0,1);
    series(Source::Profile,true,1,0);
    for(auto noPool:{draw(false,true,0,false,100,pool),draw(false,true,1,true,100,pool)})
        assert(std::abs(noPool[1][4][3]-.04f)<.0001f);
    auto distant=draw(true,true,.75f,false,100);
    assert(std::abs(distant[1][100][3]-.3f)<.0001f);
    for(auto test:{draw(true,false,1,false,100),draw(true,true,1,true,100),draw(true,true,0,false,100)})
        assert(std::abs(test[1][100][3]-.001f)<.0001f);
    for(int range:{50,100}){
        // 50 m uses a black ripple texel. Normalizing it must not poison a dry pixel.
        auto high=draw(false,true,.75f,false,float(range));
        float delta=0;
        for(unsigned x=1;x<width;++x){
            for(int target=0;target<2;++target)for(int c=0;c<4;++c){
                float val=high[target][x][c];
                if(!std::isfinite(val))fprintf(stderr,"invalid gbuffer at %u / %d / %d\n",x,target,c);
                assert(std::isfinite(val));
                if(x>=range*96/100)assert(std::abs(val-distant[target][x][c])<.0001f);
            }
            delta=std::max(delta,std::abs(high[1][x][3]-high[1][x-1][3]));
        }
        fprintf(stderr,"R4 terrain range=%d gloss %.4f -> %.4f max step %.5f\n",
            range,high[1][1][3],high[1][127][3],delta);
        assert(high[1][1][3]>.7f && delta<.06f);
    }
}
