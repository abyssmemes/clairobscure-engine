// Same input to the installed material equations. Read the active MO2 files
// only for this test. Texture samples, Fresnel and depth are held fixed so
// the results isolate normal displacement and mixing, not SSR hit quality.
static std::string waterReference(const char* ps,const char* settings){
    auto read=[](const std::string& path){
        std::ifstream input(path,std::ios::binary);
        assert(input);
        return std::string(std::istreambuf_iterator<char>(input),{});
    };
    const auto original=read(shaderPath+"water.ps"),gamma=read(ps);
    auto adapted=original;
    assert(waterOptics(adapted,false));
    auto section=[](const std::string& text,const char* first,const char* after){
        auto a=text.find(first);
        assert(a!=std::string::npos);
        auto b=text.find(after,a);
        assert(b!=std::string::npos);
        return text.substr(a,b-a)+"\n";
    };
    auto assignment=[&](const std::string& text,const char* first){
        return section(text,first,";")+";\n";
    };
    std::string code=R"(
RWStructuredBuffer<float> results:register(u0);
[numthreads(8,1,1)]
void main(uint id:SV_DispatchThreadID){
    float3 n0=float3(.62,.50,.96),n1=float3(.54,.48,.97);
    float2 PosTc=float2(.5,.625);
    float3 Pv=float3(0,-1,4),w_s=Pv;
    float waterDepth=id==0?.05:.35;
    float3 _P=Pv*(1+waterDepth);
    float sampleZ=id==2 ? 1 : _P.z;
    float3 screen=1,base_tex=0,reflection=.5;
    float fresnel_amount=.6;
    float3 n_tc=0;
    float Wind_Int=id==3?0:1;
    float4 wind_params=float4(0,Wind_Int*5,0,0);
    float4 ssfx_water_setup1=float4(1,3,0,0),ssfx_water_setup2=float4(.5,0,0,0);
    float4 gammaWaterProfile=float4(id==4?0:id==7?-1:1,id==5?0:1,id==6?0:1,1);
    float4 screen_res=float4(1280,720,1./1280,1./720);
    float4 pos_decompression_params=float4(1,-1,2./1280,-2./720);
    float4x4 m_inv_V=float4x4(1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1);
    float2 Ripples=0;
    float is_raining=0;
)";
    for(unsigned mode=0;mode<3;++mode){
        const auto& material=mode==0?original:mode==1?gamma:adapted;
        code+="{\n"+read(mode==1?std::string(settings):shaderPath+"settings_screenspace_WATER.h")+"\n";
        if(mode==1)code+=section(material,"float3 Waves_Normal =","// ----");
        else{
            code+=section(material,"float3\tbasenormal","// Load Data");
            if(mode==2)code+=section(material,"bool gammaOptical","basenormal += float3(Ripples");
        }
        auto ray=section(material,"float2 N_Scr =","float2 Refraction_UV =");
        auto depth=ray.find("SSFX_get_depth(");
        assert(depth!=std::string::npos);
        ray.replace(depth,ray.find(')',depth)-depth+1,"sampleZ");
        if(mode==2){
            const auto pixel=ray.find("I.hpos.xy");
            assert(pixel!=std::string::npos);
            ray.replace(pixel,strlen("I.hpos.xy"),"(PosTc*screen_res.xy)");
        }
        code+=ray+assignment(material,"float2 Refraction_UV =");
        // Same bed depth and segment length for all three evaluations.
        code+="float3 _P2=_P;\n"+section(material,"float waterFog =","// Screen buffer");
        code+=assignment(material,"float3 turbidity =")+assignment(material,"float3 acc =");
        code+="uint index=id*9+"+std::to_string(mode*3)+";\n";
        code+="results[index]=Refraction_UV.x;results[index+1]=turbidity.x;results[index+2]=acc.x;\n}\n";
        code+="#undef G_SSR_WATER_FOG_MAXDEPTH\n#undef G_SSR_WATER_MAP_REFLECTION\n#undef G_SSR_WATER_SKY_REFLECTION\n"
              "#undef G_SSR_WATER_SPECULAR_NORMAL\n#undef G_SSR_WATER_CAUSTICS_SCALE\n";
    }
    return code+"}\n";
}
static void verifyWaterReference(const float* values){
    auto get=[&](int row,int component){return values[row*9+component];};
    for(int i=0;i<72;++i)assert(std::isfinite(values[i]));
    for(int k=0;k<9;k+=3){
        assert(get(1,k)>0 && get(2,k)==0);
        assert(get(0,k+1)>get(1,k+1));
        assert(std::abs(get(1,k+2)-(.7f*get(1,k+1)+.15f))<.0001f);
        printf("Water %s: shift %.6f calm %.6f, bottom %.5f -> %.5f, composite %.5f\n",
            k==0?"AXR":k==3?"GAMMA":"R4",get(1,k),get(3,k),get(0,k+1),get(1,k+1),get(1,k+2));
    }
    for(int i=0;i<3;++i)assert(std::abs(get(7,6+i)-get(7,i))<.0001f);
    assert(get(3,3)<get(1,3) && get(3,6)<get(1,6));
    assert(get(4,6)==0 && get(5,6)==0 && get(6,7)>.99f);
    assert(get(1,7)<get(1,1));
}
