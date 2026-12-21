#include "../engine/GammaWetR4.inl"
#include <array>
#include <cmath>

// Render both AXR pixel shaders on the adapter. Each column advances by one
// metre. Compare both MRTs where the two materials must be interchangeable.
static void terrainTest(ID3D11Device* d,ID3D11DeviceContext* ctx){
    for(bool msaa:{false,true}){
        const std::string file=shaderPath+(msaa?"rain_patch_normal_msaa.ps":"rain_patch_normal_nomsaa.ps");
        std::ifstream input(file,std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(input),{}),source;
        assert(GammaWetR4::rain((const DWORD*)original.data(),UINT(original.size()),source));
        auto code=compile(source,file.c_str(),"ps_5_0",msaa);
        ComPtr<ID3D11PixelShader> rain;
        assert(SUCCEEDED(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&rain)));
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
    auto mask=tex({1,0,0,0}),open=tex({0,0,0,0});
    D3D11_SAMPLER_DESC sd{};sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxAnisotropy=1;
    ComPtr<ID3D11SamplerState> sampler;
    assert(SUCCEEDED(d->CreateSamplerState(&sd,&sampler)));
    auto draw=[&](bool distant,bool enabled,float wet,bool covered,float range){
        const std::string file=shaderPath+(distant?"deffer_impl_flat.ps":"deffer_terrain_high_flat_d.ps");
        std::ifstream input(file,std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(input),{}),source;
        assert(GammaWetR4::terrain((const DWORD*)original.data(),UINT(original.size()),source,distant));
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
                auto srv=name=="s_puddles_mask"?(covered?mask:open):name=="s_mask"?mask:
                    name=="s_dn_r"||(name=="s_puddles_normal"&&range==100)?bump:name=="s_base"||name=="s_dt_r"?base:open;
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
            set("gammaWetShape",{enabled?1.f:0.f,1,0,.5f});
            set("gammaWetResponse",{.5f,.4f,0,1});
            set("rain_params",{0,wet,0,0});
            set("parallax",{0,0,1/range,1/range});
            set("normal_strength_params",{1,1,1,1});
            set("ssfx_terrain_pom",{8,20,.01f,1});
            for(auto matrix:{"m_inv_V","m_V"})set(matrix,{1,0,0,0,0,1,0,0,0,0,1,0});
            D3D11_BUFFER_DESC b{};b.ByteWidth=layout.Size;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA initial{data.data()};
            ComPtr<ID3D11Buffer> buffer;
            assert(SUCCEEDED(d->CreateBuffer(&b,&initial,&buffer)));
            ctx->PSSetConstantBuffers(binding.BindPoint,1,buffer.GetAddressOf());
        }
        assert(foundMask);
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
                o.tcdbump=o.tcdh;
            #else
                o.N=float3(0,1,0);
            #endif
                o.hpos=float4(x*2-1,i==1?3:-1,0,1);
                return o;
            })";
        auto vsCode=compile(vertex,file.c_str(),"vs_5_0");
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
