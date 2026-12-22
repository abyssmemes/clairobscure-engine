#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <vector>
#include <DirectXPackedVector.h>
#include "../engine/GammaVolumeR4.h"
#include "../engine/GammaCloudsR4.h"
#include <cstdio>
#include <cassert>
#include "../engine/GammaScatterR4.h"
using Microsoft::WRL::ComPtr;
using namespace GammaScatterR4;
static void skyTest(ID3D11Device* d,ID3D11DeviceContext* ctx){
    using namespace GammaCloudsR4;
    Input input{0,0,1,0,0,.8f,.6f,.82f,2,0};
    auto a=update(d,ctx,input);
    assert(a.shadow&&a.dome&&a.updates==1);
    auto sample=[&](ID3D11ShaderResourceView* srv,bool sky){
        ComPtr<ID3D11Resource> resource;srv->GetResource(&resource);
        ComPtr<ID3D11Texture2D> texture,copy;assert(SUCCEEDED(resource.As(&texture)));
        D3D11_TEXTURE2D_DESC td{};texture->GetDesc(&td);
        td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        assert(SUCCEEDED(d->CreateTexture2D(&td,nullptr,&copy)));
        ctx->CopyResource(copy.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE m{};assert(SUCCEEDED(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&m)));
        double sum=0;
        for(UINT y=0;y<td.Height;y++){
            auto line=(const char*)m.pData+y*m.RowPitch;
            for(UINT x=0;x<td.Width;x++){
                float value=sky?DirectX::PackedVector::XMConvertHalfToFloat(((const unsigned short*)line)[4*x+2]):((const float*)line)[x];
                assert(value>=0&&value<=1);sum+=value;
            }
        }
        ctx->Unmap(copy.Get(),0);
        return sum/(td.Width*td.Height);
    };
    auto shade=sample(a.shadow,false),cover=sample(a.dome,true);
    assert(shade>0&&shade<1&&cover>0&&cover<1);
    input.time=.016f;assert(update(d,ctx,input).updates==1);
    input.time=.12f;auto b=update(d,ctx,input);
    assert(b.updates==2&&b.dome==a.dome&&sample(b.dome,true)!=cover);
    input.cover=.27f;
    auto c=update(d,ctx,input);
    auto lighter=sample(c.shadow,false),clearer=sample(c.dome,true);
    assert(c.updates==3&&lighter>shade&&clearer<cover);
    input.cover=0;assert(!update(d,ctx,input).dome);
    release();
    printf("R4 sky: opacity %.5f -> %.5f, transmission %.5f -> %.5f, cache and wind OK\n",cover,clearer,shade,lighter);
}
static void fieldTest(ID3D11Device* dev,ID3D11DeviceContext* ctx){
    GammaVolumeR4::Field field;
    assert(field.init(dev));
    GammaVolumeR4::Params p{};
    p.sun={0,1,0,1};p.air={.038f,0,0,0};
    p.shadow[0]=1.f/48;p.shadow[12]=p.shadow[13]=p.shadow[14]=.5f;
    p.shadow[15]=1;
    float image[64]{};
    for(int i=32;i<64;i++)image[i]=1;
    D3D11_TEXTURE2D_DESC imageDesc{};imageDesc.Width=64;imageDesc.Height=1;
    imageDesc.ArraySize=imageDesc.MipLevels=imageDesc.SampleDesc.Count=1;
    imageDesc.Format=DXGI_FORMAT_R32_FLOAT;imageDesc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA values{image,sizeof image,0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> shadow;
    assert(SUCCEEDED(dev->CreateTexture2D(&imageDesc,&values,&texture)));
    assert(SUCCEEDED(dev->CreateShaderResourceView(texture.Get(),nullptr,&shadow)));
    ctx->PSSetShaderResources(45,1,shadow.GetAddressOf());
    assert(!field.update(ctx,p,nullptr));
    ComPtr<ID3D11Resource> result;field.read[0]->GetResource(&result);
    D3D11_TEXTURE3D_DESC td{};td.Width=td.Depth=32;td.Height=16;td.MipLevels=1;
    td.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;td.Usage=D3D11_USAGE_STAGING;
    ComPtr<ID3D11Texture3D> read;assert(SUCCEEDED(dev->CreateTexture3D(&td,nullptr,&read)));
    auto sample=[&](int x,int channel=3){
        assert(field.update(ctx,p,p.sun.w?shadow.Get():nullptr));
        ComPtr<ID3D11ShaderResourceView> saved;ctx->PSGetShaderResources(45,1,&saved);
        assert(saved.Get()==shadow.Get());
        ctx->CopyResource(read.Get(),result.Get());
        D3D11_MAPPED_SUBRESOURCE map{};assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
        auto row=(unsigned short*)((char*)map.pData+16*map.DepthPitch+8*map.RowPitch);
        float value=DirectX::PackedVector::XMConvertHalfToFloat(row[x*4+channel]);
        ctx->Unmap(read.Get(),0);assert(std::isfinite(value));return value;
    };
    float lit=sample(24),shade=sample(7);
    assert(lit>.01f&&shade<lit*.05f);
    p.sun.w=0;assert(std::abs(sample(7)-lit)<.001f);
    float dry=sample(16,0);p.air.w=1;assert(sample(16,0)<dry);
    p.air.w=0;p.wind.z=1;assert(sample(24)<lit);
    p.wind.z=0;p.walls={1,0,0,0};p.low[0]={-20,-10,-20,0};p.high[0]={20,10,20,0};
    assert(sample(16)<.00001f);
    ctx->ClearState();
    printf("R4 near field: lit %.5f, shadow %.5f, rain, cloud, closed room and state restoration OK\n",lit,shade);
}
static std::string bodyForInclude,shaderPath;
struct includer {
    HRESULT Open(D3D_INCLUDE_TYPE,LPCSTR name,LPCVOID,LPCVOID* bytes,UINT* size){
        if(!strncmp(name,"combine_2_",10)||!strcmp(name,"screenspace_lut.h")||!strcmp(name,"settings_screenspace_LUT.h")||
            !strncmp(name,"deffer_base_",12)||!strcmp(name,"sload.h")||!strncmp(name,"accum_",6)||!strcmp(name,"water.vs")||!strcmp(name,"water.ps")||!strcmp(name,"rain_patch_normal.ps")){
            std::ifstream file(shaderPath+name,std::ios::binary);
            if(!file)return E_FAIL;
            bodyForInclude.assign(std::istreambuf_iterator<char>(file),{});
        }else if(strcmp(name,"combine_1.ps")&&strcmp(name,"water.ps"))return E_FAIL;
        *bytes=bodyForInclude.data();*size=UINT(bodyForInclude.size());return S_OK;
    }
    void Close(LPCVOID){}
};
#include "../engine/GammaScatterR4.inl"
static ComPtr<ID3DBlob> compile(const std::string& source,const char* file,const char* target,bool msaa=false,bool enhanced=false,bool softWater=false){
    ComPtr<ID3DBlob> code,error;
    const D3D_SHADER_MACRO macros[]={{"SM_5","1"},{softWater?"USE_SOFT_WATER":"GAMMA_NO_SOFT_WATER","1"},{"GBUFFER_OPTIMIZATION","1"},
        {"SSFX_RAIN_QUALITY","2"},{"SUN_QUALITY","2"},{"SMAP_size","2048"},{"G_SSR_QUALITY","2"},{"SSAO_QUALITY","1"},{"MSAA_SAMPLES","4"},{"ISAMPLE","0"},{enhanced?"ENCHANTED_SHADERS_ENABLED":"GAMMA_LEGACY","1"},{msaa?"USE_MSAA":nullptr,"1"},{nullptr,nullptr}};
    auto hr=D3DCompile(source.data(),source.size(),file,macros,D3D_COMPILE_STANDARD_FILE_INCLUDE,"main",target,
        D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_PACK_MATRIX_ROW_MAJOR,0,&code,&error);
    if(FAILED(hr)){
        if(error)fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());
        exit(1);
    }
    return code;
}
#include "../engine/GammaSsrR4.inl"
#include "../engine/GammaDetailR4.inl"
#include "../engine/GammaGradeR4.inl"
#include <filesystem>
#include "check-terrain-r4.inl"
#include "check-water-r4.inl"
static void skyPixel(ID3D11Device* d,ID3D11DeviceContext* c,ID3DBlob* code,ID3D11PixelShader* ps,bool enhanced){
    ComPtr<ID3D11ShaderReflection> reflection;
    assert(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&reflection))));
    auto matrix=reflection->GetVariableByName("m_inv_V");
    D3D11_SHADER_VARIABLE_DESC offset{};
    assert(SUCCEEDED(matrix->GetDesc(&offset)));
    D3D11_SHADER_BUFFER_DESC cb{};
    assert(SUCCEEDED(matrix->GetBuffer()->GetDesc(&cb)));
    D3D11_SHADER_INPUT_BIND_DESC binding{};
    assert(SUCCEEDED(reflection->GetResourceBindingDescByName(cb.Name,&binding)));
    std::vector<float> constants(cb.Size/4);
    constants.at(offset.StartOffset/4+6)=1; // camera looks straight up
    D3D11_BUFFER_DESC b{};b.ByteWidth=cb.Size;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA data{constants.data()};
    ComPtr<ID3D11Buffer> buf;
    assert(SUCCEEDED(d->CreateBuffer(&b,&data,&buf)));
    c->PSSetConstantBuffers(binding.BindPoint,1,buf.GetAddressOf());
    auto vsCode=compile(R"(
        float4 main(uint i:SV_VertexID,out float4 color:COLOR0,out float2 a:TEXCOORD0,out float2 b:TEXCOORD1):SV_Position{
          color=float4(1,1,1,.01);a=b=.5;return float4(i==2?3:-1,i==1?3:-1,0,1);
        })","sky-test","vs_5_0");
    ComPtr<ID3D11VertexShader> vs;
    assert(SUCCEEDED(d->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,&vs)));
    D3D11_TEXTURE2D_DESC t{};t.Width=t.Height=512;t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;
    t.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> dome,pixel,copy;
    ComPtr<ID3D11RenderTargetView> source,out;
    ComPtr<ID3D11ShaderResourceView> srv;
    assert(SUCCEEDED(d->CreateTexture2D(&t,nullptr,&dome)));
    assert(SUCCEEDED(d->CreateRenderTargetView(dome.Get(),nullptr,&source)));
    assert(SUCCEEDED(d->CreateShaderResourceView(dome.Get(),nullptr,&srv)));
    const float rgba[]={.4f,.2f,.6f,0};
    c->ClearRenderTargetView(source.Get(),rgba);
    c->PSSetShaderResources(46,1,srv.GetAddressOf());
    D3D11_SAMPLER_DESC sd{};sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxAnisotropy=1;
    ComPtr<ID3D11SamplerState> sampler;
    assert(SUCCEEDED(d->CreateSamplerState(&sd,&sampler)));
    assert(SUCCEEDED(reflection->GetResourceBindingDescByName("smp_base",&binding)));
    c->PSSetSamplers(binding.BindPoint,1,sampler.GetAddressOf());
    t.Width=t.Height=1;
    assert(SUCCEEDED(d->CreateTexture2D(&t,nullptr,&pixel)));
    assert(SUCCEEDED(d->CreateRenderTargetView(pixel.Get(),nullptr,&out)));
    t.BindFlags=0;t.Usage=D3D11_USAGE_STAGING;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    assert(SUCCEEDED(d->CreateTexture2D(&t,nullptr,&copy)));
    D3D11_VIEWPORT vp{0,0,1,1,0,1};c->RSSetViewports(1,&vp);
    c->OMSetRenderTargets(1,out.GetAddressOf(),nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(vs.Get(),nullptr,0);c->PSSetShader(ps,nullptr,0);
    c->Draw(3,0);c->CopyResource(copy.Get(),pixel.Get());
    D3D11_MAPPED_SUBRESOURCE m{};
    assert(SUCCEEDED(c->Map(copy.Get(),0,D3D11_MAP_READ,0,&m)));
    float opacity=((float*)m.pData)[3];
    c->Unmap(copy.Get(),0);c->ClearState();
    fprintf(stderr,"R4 clouds.ps enhanced %d, output alpha %.4f\n",enhanced,opacity);
    // Unbound legacy cloud textures contribute zero opacity. A vertical
    // ray receives the dome's 74% contribution below the 0.58 cap.
    const float expected=std::min(.58f,rgba[2]*.74f);
    assert(std::abs(opacity-expected)<.0001f);
}
// Feed the three real integrators identical depth, phase, visibility and fog.
// No SSFX shadow extension here: that variant is not present in the MO2 provider.
static void compareShafts(ID3D11Device* d,ID3D11DeviceContext* ctx,const char* gammaPath,
                          ID3D11Buffer* output,ID3D11Buffer* read,ID3D11UnorderedAccessView* uav){
    auto load=[](const std::string& path){
        std::ifstream file(path,std::ios::binary);
        assert(file);
        return std::string(std::istreambuf_iterator<char>(file),{});
    };
    auto integrator=[](const std::string& src,const char* name){
        const auto begin=src.find("float\tcoeff");
        const auto end=src.find("#endif",src.find("return float4(result, 0);",begin));
        assert(begin!=std::string::npos && end!=std::string::npos);
        auto body=src.substr(begin,end-begin);
        if(body.find("#ifdef ES_PSEUDO_PBR")!=std::string::npos)body+="\n#endif\n";
        return std::string("float4 ")+name+R"(
            (float3 P, float4 gammaShaftOptics){
                float4 J0=0;
        )"+body+"\n}\n";
    };
    auto wrapper=load(shaderPath+"accum_volumetric_sun_nomsaa.ps");
    std::string r4;
    assert(prepareShafts((const DWORD*)wrapper.data(),UINT(wrapper.size()),r4));
    const std::string source=R"(
        #define RAY_SAMPLES 30
        static const float sun_shafts_intensity=1;
        static const float3 Ldynamic_color=1;
        static const float3 Ldynamic_dir=float3(0,0,-1);
        static const float4 fog_params=0;
        static const float4x4 m_shadow=float4x4(0,0,0,.5,0,0,0,.5,0,0,.01,0,0,0,0,1);
        float sample_hw_pcf(float4 p,float4 unused){return p.z<.2 ? 1.0:0.0;}
    )"+integrator(load(shaderPath+"accum_volumetric_sun.ps"),"axr")+
       integrator(load(gammaPath),"gammaProfile")+integrator(r4,"gre")+R"(
        RWStructuredBuffer<float> results:register(u0);
        [numthreads(8,1,1)]
        void main(uint id:SV_DispatchThreadID){
            float z=id==0?.7:id==1?2:id==2?8:id==3?16:id==4?40:id==5?0:16;
            float3 P=float3(id==6?16:0,0,z);
            float4 optics=float4(1,.03,id==7?.08:.6,0);
            results[id]=axr(P,optics).x;
            results[id+8]=gammaProfile(P,optics).x;
            results[id+16]=gre(P,optics).x;
            results[id+24]=gre(P,0).x;
        }
    )";
    auto code=compile(source,"ShaftComparison","cs_5_0");
    ComPtr<ID3D11ComputeShader> cs;
    assert(SUCCEEDED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cs)));
    ctx->CSSetShader(cs.Get(),nullptr,0);
    ctx->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
    ctx->Dispatch(1,1,1);
    ID3D11UnorderedAccessView* none=nullptr;
    ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read,output);
    D3D11_MAPPED_SUBRESOURCE map{};
    assert(SUCCEEDED(ctx->Map(read,0,D3D11_MAP_READ,0,&map)));
    auto v=(const float*)map.pData;
    for(int i=0;i<8;++i){
        printf("Shaft case %d AXR %.4f GAMMA %.4f GRE %.4f inherit %.4f\n",i,v[i],v[i+8],v[i+16],v[i+24]);
        assert(v[i]>0 && std::abs(v[i]-v[i+8])<.0001f && std::abs(v[i]-v[i+24])<.0001f);
        assert(v[i+16]>=0 && v[i+16]<v[i]);
    }
    assert(v[16]==0 && v[17]>0 && v[17]<v[18] && v[18]<v[19]);
    assert(v[20]>0 && v[4]<v[3] && v[21]>0 && v[22]<v[19] && v[23]<v[19]);
    ctx->Unmap(read,0);
}
int main(int argc,char** argv){
    assert(argc>=2);
    shaderPath=argv[1];shaderPath.resize(shaderPath.find_last_of("/\\")+1);
    auto requested=[&](const char* what){
        for(int i=2;i<argc;i++)if(!strcmp(what,argv[i]))return true;
        return false;
    };
    std::ifstream stream(argv[1],std::ios::binary);
    std::string body(std::istreambuf_iterator<char>(stream),{});
    bodyForInclude=body;
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx)));
    auto createResults=[&](ComPtr<ID3D11Buffer>& output,ComPtr<ID3D11Buffer>& read,ComPtr<ID3D11UnorderedAccessView>& uav){
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=2048*4;desc.StructureByteStride=4;
        desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
        assert(SUCCEEDED(dev->CreateBuffer(&desc,nullptr,&output)));
        assert(SUCCEEDED(dev->CreateUnorderedAccessView(output.Get(),nullptr,&uav)));
        desc.MiscFlags=desc.StructureByteStride=desc.BindFlags=0;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.Usage=D3D11_USAGE_STAGING;
        assert(SUCCEEDED(dev->CreateBuffer(&desc,nullptr,&read)));
    };
    if(requested("shafts")){
        unsigned count=0;
        for(const char* name:{"ogse_sunshafts_blur.ps","ogse_sunshafts_final.ps","accum_volumetric_sun_nomsaa.ps",
                              "accum_volumetric_sun_msaa.ps","accum_volumetric_sun_minmax.ps"}){
            const auto path=shaderPath+name;
            std::ifstream file(path,std::ios::binary);
            std::string input(std::istreambuf_iterator<char>(file),{}),source,duplicate;
            assert(prepareShafts((const DWORD*)input.data(),UINT(input.size()),source));
            assert(!prepareShafts((const DWORD*)source.data(),UINT(source.size()),duplicate));
            for(int quality=1;quality<=3;++quality)for(bool msaa:{false,true}){
                auto code=compile("#define SUN_SHAFTS_QUALITY "+std::to_string(quality)+"\n"+source,path.c_str(),"ps_5_0",msaa);
                ComPtr<ID3D11PixelShader> ps;
                assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
                ++count;
            }
        }
        printf("R4 sun shafts: %u shader variants\n",count);
        if(argc==4){
            ComPtr<ID3D11Buffer> output,read;
            ComPtr<ID3D11UnorderedAccessView> uav;
            createResults(output,read,uav);
            compareShafts(dev.Get(),ctx.Get(),argv[3],output.Get(),read.Get(),uav.Get());
        }else assert(argc==3);
        return 0;
    }
    if(requested("occlusion")){
        unsigned count=0;
        for(auto name:{"ssfx_ao.ps","ssfx_ao_blur.ps","combine_1_nomsaa.ps","combine_1_msaa.ps",
                "accum_sun_near_nomsaa_nominmax.ps","accum_sun_far_nomsaa.ps","accum_sun_near_msaa_minmax.ps","accum_sun_far_msaa.ps"}){
            const auto path=shaderPath+name;
            std::ifstream file(path,std::ios::binary);
            std::string input(std::istreambuf_iterator<char>(file),{});
            const bool phase=!strncmp(name,"ssfx_",5);
            for(bool horizon:{false,true}){
                std::string source;
                bodyForInclude=body;
                bool ok=phase?GammaOcclusionR4::adapt((const DWORD*)input.data(),UINT(input.size()),source,strstr(name,"blur")!=nullptr):
                    GammaScatterR4::prepare((const DWORD*)input.data(),UINT(input.size()),source,horizon,true);
                if(!ok){fprintf(stderr,"Cannot adapt %s\n",name);return 1;}
                for(bool enhanced:{false,true}){
                    auto code=compile(std::string(enhanced?"#define SSFX_SSS 1\n#define USE_R2_STATIC_SUN 1\n":"")+"#define SSFX_AO_QUALITY 4\n"+source,
                        path.c_str(),"ps_5_0",phase?horizon:strstr(name,"_msaa")!=nullptr,enhanced);
                    ComPtr<ID3D11PixelShader> ps;
                    assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
                    ++count;
                }
            }
        }
        printf("R4 AO and contact: %u shader variants\n",count);
        return 0;
    }
    if(requested("grade")){
        unsigned count=0;
        for(auto variant:{"bloom_luminance_3.ps","combine_2_naa.ps","combine_2_naa_d.ps","combine_2_aa.ps","combine_2_aa_d.ps"}){
            const auto path=shaderPath+variant;
            std::ifstream file(path,std::ios::binary);
            std::string input(std::istreambuf_iterator<char>(file),{}),source,again;
            const auto transform=!strcmp(variant,"bloom_luminance_3.ps")?GammaGradeR4::luminance:GammaGradeR4::adapt;
            if(!transform((const DWORD*)input.data(),UINT(input.size()),source)){
                fprintf(stderr,"Failed to adapt %s\n",variant);return 1;
            }
            assert(!transform((const DWORD*)source.data(),UINT(source.size()),again));
            for(bool msaa:{false,true})for(bool enhanced:{false,true})for(bool native:{false,true}){
                auto code=compile((native?"#define SSFX_LUT_INUSE 1\n":"")+source,path.c_str(),"ps_5_0",msaa,enhanced);
                ComPtr<ID3D11PixelShader> ps;
                assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
                ++count;
            }
        }
        printf("R4 LUT/eye: %u shader combinations\n",count);
        return 0;
    }
    if(requested("details")){
        assert(argc==3||argc==6);
        unsigned variants=0;
        for(const auto& entry:std::filesystem::directory_iterator(shaderPath)){
            const auto path=entry.path().string(),name=entry.path().filename().string();
            if(name.find("deffer_base_")!=0 || (name.find("_d")==std::string::npos&&name.find("_steep")==std::string::npos) || entry.path().extension()!=".ps")continue;
            std::ifstream in(path,std::ios::binary);
            std::string original(std::istreambuf_iterator<char>(in),{}),source;
            assert(GammaDetailR4::adapt(original.data(),original.size(),source));
            std::string duplicate;
            assert(!GammaDetailR4::adapt(source.data(),source.size(),duplicate));
            for(bool msaa:{false,true}){
                const auto macros=msaa?"#define SSFX_POM_REFINE 1\n":"#define SSFX_POM_REFINE 0\n";
                auto code=compile("#define ALLOW_STEEPPARALLAX 1\n"+std::string(macros)+source,path.c_str(),"ps_5_0",msaa);
                ComPtr<ID3D11PixelShader> ps;
                assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
                ++variants;
            }
        }
        assert(variants==90);
        fprintf(stderr,"R4 details %u pixel variants\n",variants);
        terrainTest(dev.Get(),ctx.Get(),argc==6?argv+3:nullptr,true);
        return 0;
    }
    if(requested("terrain")){assert(argc==3||argc==7);terrainTest(dev.Get(),ctx.Get(),argc==7?argv+3:nullptr);return 0;}
    skyTest(dev.Get(),ctx.Get());
    fieldTest(dev.Get(),ctx.Get());
    std::string untouched="custom source",expanded;
    assert(!prepare((const DWORD*)untouched.data(),UINT(untouched.size()),expanded));
    for(bool msaa:{false,true}){
        std::string path=argv[1];
        path.resize(path.find_last_of("/\\")+1);
        std::ifstream wrapper(path+(msaa?"combine_1_msaa.ps":"combine_1_nomsaa.ps"),std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(wrapper),{});
        assert(prepare((const DWORD*)original.data(),UINT(original.size()),expanded));
        assert(!inject(expanded));
        assert(expanded.find("float3 gammaExtra=")<expanded.find("tonemap(o.low"));
        auto code=compile(expanded,argv[1],"ps_5_0",msaa);
        ComPtr<ID3D11PixelShader> pixel;
        assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&pixel)));
        ComPtr<ID3D11ShaderReflection> reflect;
        assert(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&reflect))));
        D3D11_SHADER_INPUT_BIND_DESC grid{};
        assert(SUCCEEDED(reflect->GetResourceBindingDescByName("gammaVolumeGrid",&grid))&&grid.BindPoint==45);
        printf("Actual R4 combine compiled, MSAA %d, %zu bytes\n",msaa,code->GetBufferSize());
    }
    for(std::string name:{"clouds.ps","effects_rain.ps"}){
        std::ifstream file(shaderPath+name,std::ios::binary);
        std::string raw(std::istreambuf_iterator<char>(file),{});
        assert(prepare((const DWORD*)raw.data(),UINT(raw.size()),expanded));
        for(bool enhanced:{false,true}){
            auto code=compile(expanded,argv[1],"ps_5_0",false,enhanced);
            ComPtr<ID3D11PixelShader> ps;
            assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
            if(name=="clouds.ps")skyPixel(dev.Get(),ctx.Get(),code.Get(),ps.Get(),enhanced);
        }
    }
    if(requested("light")){
        {
            std::ifstream src(shaderPath+"accum_volumetric_msaa.ps",std::ios::binary);
            std::string raw(std::istreambuf_iterator<char>(src),{});
            assert(prepare((const DWORD*)raw.data(),UINT(raw.size()),expanded));
            assert(expanded.find("gammaCoverage")!=std::string::npos);
            assert(expanded.find("SV_SAMPLEINDEX")==std::string::npos);
            assert(!prepareVolume(expanded));
            auto code=compile("#define MSAA_OPTIMIZATION 1\n"+expanded,argv[1],"ps_5_0",true);
            ComPtr<ID3D11PixelShader> ps;
            assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps)));
            puts("R4 volumetric pixel shading with per-sample depth OK");
        }
        for(std::string name:{"accum_sun","accum_sun_near","accum_sun_near_minmax","accum_sun_near_nominmax","accum_sun_far","accum_omni_normal",
            "accum_omni_transluent","accum_omni_unshadowed","accum_spot_normal","accum_spot_fullsize","accum_spot_unshadowed"}){
            for(bool msaa:{false,true}){
                auto id=name;
                id.insert(name.find("accum_sun_near_")==0?14:name.size(),msaa?"_msaa":"_nomsaa");
                std::ifstream wrapper(shaderPath+id+".ps",std::ios::binary);
                std::string original(std::istreambuf_iterator<char>(wrapper),{});
                assert(prepare((const DWORD*)original.data(),UINT(original.size()),expanded));
                assert(expanded.find("light.rgb=gammaSurface")!=std::string::npos);
                auto code=compile(expanded,argv[1],"ps_5_0",msaa);
                ComPtr<ID3D11PixelShader> light;
                assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&light)));
            }
            printf("%s with and without MSAA OK\n",name.c_str());
        }
    }
    if(requested("water")){
        std::string path=argv[1];path.resize(path.find_last_of("/\\")+1);
        shaderPath=path;
        for(auto name:{"water_regular","water_soft","water_ryaska","water_studen","water_underground"}){
            std::ifstream wrapper(path+name+".ps",std::ios::binary);
            std::string original(std::istreambuf_iterator<char>(wrapper),{});
            std::ifstream vs(path+name+".vs",std::ios::binary);
            std::string vertex(std::istreambuf_iterator<char>(vs),{});
            assert(waterVertex((const DWORD*)vertex.data(),UINT(vertex.size()),expanded));
            for(bool soft:{false,true}){
                auto position=compile(expanded,argv[1],"vs_5_0",false,false,soft);
                ComPtr<ID3D11VertexShader> waterVS;
                assert(SUCCEEDED(dev->CreateVertexShader(position->GetBufferPointer(),position->GetBufferSize(),nullptr,&waterVS)));
            }
            for(bool horizon:{false,true}){
                assert(prepare((const DWORD*)original.data(),UINT(original.size()),expanded,horizon));
                assert(!waterOptics(expanded,horizon));
                assert((expanded.find("gammaRainSlopes")!=std::string::npos)==horizon);
                for(bool msaa:{false,true}){
                    auto code=compile(expanded,argv[1],"ps_5_0",msaa,false,true);
                    ComPtr<ID3D11PixelShader> waterPS;
                    assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&waterPS)));
                }
            }
        }
        puts("R4: five water vertex shaders with and without soft edges, basic and Horizon pixels with and without MSAA OK");
    }
    auto kernel=compile(shader()+R"(
RWStructuredBuffer<float> results:register(u0);
[numthreads(64,1,1)]
void main(uint id:SV_DispatchThreadID){
    float fog=(id%32)/32.;
    float y=(id/32%8)/7.;
    float mu=(id/256)/7.;
    float3 p=float3(0,y,sqrt(max(0,1-y*y)));
    results[id]=gammaFogLight(p,fog,float3(0,1,0),mu,float3(1,.5,.25),float3(1,1,1)).r;
}
)","GammaFlux","cs_5_0");
    ComPtr<ID3D11ComputeShader> cs;
    assert(SUCCEEDED(dev->CreateComputeShader(kernel->GetBufferPointer(),kernel->GetBufferSize(),nullptr,&cs)));
    D3D11_BUFFER_DESC desc{};
    ComPtr<ID3D11Buffer> output,read;ComPtr<ID3D11UnorderedAccessView> uav;
    createResults(output,read,uav);
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->Dispatch(32,1,1);
    ID3D11UnorderedAccessView* none=nullptr;ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read.Get(),output.Get());
    D3D11_MAPPED_SUBRESOURCE map{};assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
    double worst=0;unsigned lit=0;
    for(int i=0;i<2048;i++){
        double tau=-std::log(1-(i%32)/32.),y=(i/32%8)/7.,mu=(i/256)/7.;
        auto ref=GammaAtmosphere::solve(tau,std::max(mu,.04));
        double expected=y==1?0:mu/3.14159265*(ref.up+(.5+.5*y)*(ref.down-ref.up));
        float got=((float*)map.pData)[i];
        assert(std::isfinite(got)&&got>=0);
        if(!expected)assert(!got);
        worst=std::max(worst,std::abs(expected-got));
        lit+=got>0;
    }
    ctx->Unmap(read.Get(),0);
    GammaVolumeR4::Field volume;
    assert(volume.init(dev.Get()));
    GammaVolumeR4::Params params{};
    params.sun={0,1,0,0};params.air={.04f,0,0,0};
    params.walls={1,0,0,0};params.low[0]={-20,-8,-120,0};params.high[0]={.2f,8,120,0};
    assert(volume.update(ctx.Get(),params,nullptr));
    auto local=compile(shader()+R"(
SamplerState gammaLinear:register(s2);
RWStructuredBuffer<float> results:register(u0);
[numthreads(12,1,1)]
void main(uint id:SV_DispatchThreadID){
    if(id>=8){
        float y=id==9?45:id==11?25:0;
        float dy=id==10?.0001:id==11?-50:0;
        results[id]=gammaFloodplain(float3(0,y,0),float3(0,dy,-120));
        return;
    }
    if(id>=4){
        float3 eye=float3((id&1)?.21:.19,0,0);
        results[id]=gammaVolumeLight(1,eye,float3(0,0,id>=6?100:8),1,1,gammaLinear).x;
        return;
    }
    float3 origin=id==3?float3(0,0,3):0;
    float3 path=id==0?float3(0,0,1):id==1?float3(0,4,0):float3(0,0,6);
    results[id]=gammaLocalLight(1,origin,path,0).x;
}
)","GammaLocalAir","cs_5_0");
    ComPtr<ID3D11ShaderReflection> info;
    assert(SUCCEEDED(D3DReflect(local->GetBufferPointer(),local->GetBufferSize(),IID_PPV_ARGS(&info))));
    auto cb=info->GetConstantBufferByName("$Globals");
    D3D11_SHADER_BUFFER_DESC layout{};assert(SUCCEEDED(cb->GetDesc(&layout)));
    std::vector<unsigned char> data(layout.Size);
    auto field=[&](const char* name,float x,float y,float z,float w){
        D3D11_SHADER_VARIABLE_DESC v{};
        assert(SUCCEEDED(cb->GetVariableByName(name)->GetDesc(&v)));
        float value[]={x,y,z,w};memcpy(data.data()+v.StartOffset,value,16);
    };
    field("gammaLowMist",0,0,.004f,0);
    field("gammaLocalCount",1,1,1,0);
    field("gammaLocalSphere",0,0,3,1);
    field("gammaLocalMaterial",1,2,0,1);
    auto bounds=[&](const char* name,const GammaAirApi::Row* r){
        D3D11_SHADER_VARIABLE_DESC v{};
        assert(SUCCEEDED(cb->GetVariableByName(name)->GetDesc(&v)));
        memcpy(data.data()+v.StartOffset+16,r,16);
    };
    GammaAirApi::Row lo{-4,-4,3,0},hi{4,4,6,0};
    bounds("gammaLocalMin",&lo);bounds("gammaLocalMax",&hi);
    field("gammaLocalMin",-20,-8,-120,0);
    field("gammaLocalMax",.2f,8,120,0);
    D3D11_SUBRESOURCE_DATA src{data.data()};
    desc={};desc.ByteWidth=layout.Size;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> globals;
    assert(SUCCEEDED(dev->CreateBuffer(&desc,&src,&globals)));
    cs.Reset();
    assert(SUCCEEDED(dev->CreateComputeShader(local->GetBufferPointer(),local->GetBufferSize(),nullptr,&cs)));
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetConstantBuffers(0,1,globals.GetAddressOf());
    ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->CSSetShaderResources(45,1,volume.read[0].GetAddressOf());
    ctx->CSSetSamplers(2,1,volume.linear.GetAddressOf());
    ctx->Dispatch(1,1,1);ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read.Get(),output.Get());
    assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
    auto values=(const float*)map.pData;
    printf("Off-grid wall, 8m %.6f/%.6f, 100m %.6f/%.6f\n",values[4],values[5],values[6],values[7]);
    assert(values[4]<1e-6f&&values[5]>0&&values[6]<1e-6f&&values[7]>.7f);
    printf("Marsh extinction at water %.6f, high %.6f, grazing %.6f, crossing %.6f\n",values[8],values[9],values[10],values[11]);
    assert(values[8]>.15f&&values[8]<.65f&&values[9]>=0&&values[9]<.001f);
    assert(std::abs(values[8]-values[10])<.0001f&&values[11]>values[9]&&values[11]<values[8]);
    assert(values[0]==1&&values[1]==1);
    for(int i=2;i<4;i++)assert(std::abs(values[i]-std::exp(-.64f*2/3))<.00001f);
    ctx->Unmap(read.Get(),0);
    puts("R4 local media: wall, missed ray, clipped sphere and inside camera OK");
    const char surfaceSource[]=
#include "GammaSurfaceR4.inc"
    ;
    auto materialKernel=compile(std::string(surfaceSource)+GammaWetR4::rainResponse+GammaSsrR4::geometry+GammaSsrR4::history+R"(
RWStructuredBuffer<float> results:register(u0);
[numthreads(8,1,1)]
void main(uint id:SV_DispatchThreadID){
    float3 axis=float3(0,0,-1);
    float3 light=id==6?-axis:axis;
    results[id]=gammaSurface(.12,.25,.45,-axis,axis,light,id==0?0:1,
        id==4?0:1,id==3?1:0,id==5?0:1,id==2?.05:0).x;
    results[8+id]=gammaRainFilm(id==6?0:1,id==7?0:1,id==1?0:1,id==2?-1:1,
        id==3?300:5,250,.5f,id==4,id==5,1);
    float2 uv=float2(.5,.5);
    float edge=id<4?0.f:.02f;
    if(id%4<2)uv.x=id%2?1-edge:edge;
    else uv.y=id%2?1-edge:edge;
    results[48+id]=gammaEdgeWeight(uv,float2(1280,720));
    results[56+id]=gammaFoliageDetail(id%4==3?100:(id%4)*18,-.001f,id<4?1:2);
    results[64+id]=gammaEdgeWeight(float2(.5f,id*.1f),float2(640,360));
    results[40+id]=gammaReachableHit(6,id<4?1:-1,4.0f+(id%4));
    results[32+id]=gammaColorConfidence(float3(.4f,.4f,.4f),float3(.4f+id*.05f,.4f,.4f));
    results[24+id]=gammaHistoryWeight(10,id==1?9:id==2?12:10,.20f,
        id==3?.01f:id==4?0:.20f,float2(id==5?.13f:id==6?.06f:.01f,0),id==7?0:.65f);
    results[16+id]=gammaRainFilm(1,1,1,1,id==0?0.5f:5,250,id==1?.98f:.5f,false,false,id==2?.4f:id==3?0:1);
}
)","Direct","cs_5_0");
    cs.Reset();
    assert(SUCCEEDED(dev->CreateComputeShader(materialKernel->GetBufferPointer(),materialKernel->GetBufferSize(),nullptr,&cs)));
    ctx->CSSetShader(cs.Get(),nullptr,0);
    ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->Dispatch(1,1,1);ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read.Get(),output.Get());
    assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
    values=(const float*)map.pData;
    for(int i=0;i<8;i++)assert(std::isfinite(values[i])&&values[i]>=0);
    assert(values[1]>values[0]&&values[1]>values[2]&&values[0]==values[4]);
    assert(values[3]==.12f&&values[5]==values[6]);
    assert(std::abs(values[8]-.2f)<.0001f && std::abs(values[15]-.15f)<.0001f);
    for(int i=9;i<=14;++i)assert(values[i]==0);
    assert(values[16]==0 && std::abs(values[17]-.025f)<.0001f);
    assert(std::abs(values[18]-.08f)<.0001f && values[19]==0);
    assert(std::abs(values[24]-.65f)<.0001f);
    for(int i=25;i<=29;++i)assert(values[i]==0);
    assert(values[30]>0 && values[30]<values[24] && values[31]==0);
    for(int i=0;i<8;++i)assert(values[40+i]==float(i>=2 && i<=6));
    assert(values[32]==1 && values[33]==1 && values[37]==0 && values[39]==0);
    for(int i=34;i<=37;++i)assert(values[i]<values[i-1]);
    for(int i=0;i<4;++i){
        assert(values[48+i]==0 && values[52+i]>0 && values[52+i]<1);
        assert(std::abs(values[52+i]-values[52+(i^1)])<1e-5f);
    }
    assert(values[56]==1 && values[57]<1 && values[57]>values[58] && values[58]>0 && values[59]==0);
    assert(values[60]==1 && values[61]==values[58] && values[62]==0 && values[63]==0);
    assert(values[64]==0);
    for(int i=1;i<8;++i)assert(values[64+i]==1);
    printf("SSR edges %.3f %.3f foliage 18m %.3f 36m %.3f 100m %.3f\n",
        values[52],values[54],values[57],values[58],values[59]);
    printf("SSR stable %.3f moving %.3f rejected depth, edge, fast pan and off\n",values[24],values[30]);
    printf("Rain gloss exposed %.3f sheltered %.3f drying %.3f\n",values[8],values[9],values[15]);
    printf("GGX dry %.4f wet %.4f roughened %.4f foliage %.4f\n",values[0],values[1],values[2],values[3]);
    ctx->Unmap(read.Get(),0);
    const char waterSource[]=
#include "GammaWaterR4.inc"
    ;
    auto waterKernel=compile(std::string(waterSource)+R"(
RWStructuredBuffer<float> results:register(u0);
[numthreads(64,1,1)]
void main(uint id:SV_DispatchThreadID){
    float3 light=normalize(float3(0,.12,1));
    float2 p=float2(id%32,id/32)*.151;
    if(id<4){
        float3 axis=id==2?float3(0,1,0):light;
        results[id]=gammaWaterLight(light,axis,1,0,.01,id==1?0:1,id==3?1:0).x;
    }else{
        float2 rings=gammaRainSlopes(p,.75,id<512?0:1,id>=1024?25:3,.01);
        results[id]=length(rings);
    }
}
)","GammaWater","cs_5_0");
    cs.Reset();globals.Reset();
    assert(SUCCEEDED(dev->CreateComputeShader(waterKernel->GetBufferPointer(),waterKernel->GetBufferSize(),nullptr,&cs)));
    float still[4]{};src.pSysMem=still;desc.ByteWidth=16;
    assert(SUCCEEDED(dev->CreateBuffer(&desc,&src,&globals)));
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetConstantBuffers(0,1,globals.GetAddressOf());
    ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->Dispatch(32,1,1);ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read.Get(),output.Get());
    assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
    values=(const float*)map.pData;
    assert(values[0]>values[3]&&values[3]>0&&values[1]==0&&values[2]==0);
    unsigned wet=0;
    for(int i=4;i<2048;i++){
        assert(std::isfinite(values[i]));
        if(i<512||i>=1024)assert(values[i]==0);
        else wet+=values[i]>.001f;
    }
    assert(wet>20);
    printf("Water: peak %.3f, rain %.3f, nearby rings %u/512, dry and distant clear\n",values[0],values[3],wet);
    ctx->Unmap(read.Get(),0);
    if(requested("water-reference")){
        auto paired=compile(waterReference(argv[argc-2],argv[argc-1]),"WaterComparison","cs_5_0");
        cs.Reset();
        assert(SUCCEEDED(dev->CreateComputeShader(paired->GetBufferPointer(),paired->GetBufferSize(),nullptr,&cs)));
        ctx->CSSetShader(cs.Get(),nullptr,0);
        ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
        ctx->Dispatch(1,1,1);
        ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
        ctx->CopyResource(read.Get(),output.Get());
        assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
        verifyWaterReference((const float*)map.pData);
        ctx->Unmap(read.Get(),0);
    }
    printf("2048 GPU tests, lit %u, maximum absolute error %.7f\n",lit,worst);
    return worst<.001&&lit==1519?0:1;
}
