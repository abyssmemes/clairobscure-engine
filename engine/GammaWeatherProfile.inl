// Same parameter order and ranges in the SDK and runtime.
struct WeatherProfile {
#define FIELD(key,lo,hi,a,b,c,d,e) key,
    enum {
#include "GammaWeather.inc"
        Count
    };
#undef FIELD
    static constexpr int schema[Count][7]={
#define FIELD(key,lo,hi,a,b,c,d,e) {lo,hi,a,b,c,d,e},
#include "GammaWeather.inc"
#undef FIELD
    };
    int values[Count]{};
    void preset(int n){for(int i=0;i<Count;++i)values[i]=schema[i][2+n];}
    static constexpr int magic=0x45575247; // GRWE, version 14
    static constexpr int words=Count+1;
    static_assert(WetMaterials==96 && ObjectGloss==104 && SSRStrength==107 && WaterOptics==111 && DetailTextures==116 && ParallaxMaps==121 && ColorGrading==129 && EyeAdaptation==134 && Occlusion==138 && ShaftMode==143 && CycleWeather==146 && Count==150,"Version the weather format when extending it");
    void wetPreset(){
        for(int i=WetMaterials;i<WaterOptics;++i)values[i]=schema[i][2];
        values[WetMaterials]=1;
    }
    bool decode(int header,const void* bytes,size_t length){
        const int count=header==0x31575247?SkyX:header==0x32575247?StartHour:
            header==0x33575247?WetMaterials:header==0x34575247?ObjectGloss:header==0x35575247?SSRStrength:
            header==0x36575247?WaterOptics:header==0x37575247?DetailTextures:header==0x38575247?ParallaxMaps:
            header==0x39575247?ColorGrading:header==0x41575247?EyeAdaptation:header==0x42575247?Occlusion:header==0x43575247?ShaftMode:header==0x44575247?CycleWeather:header==magic?Count:0;
        if(!count||!bytes||length!=sizeof(int)*count)return false;
        int data[Count]{};
        std::memcpy(data,bytes,length);
        for(int i=count;i<Count;++i)data[i]=schema[i][2];
        for(int i=0;i<count;++i)if(data[i]<schema[i][0]||data[i]>schema[i][1])return false;
        if(count<=SSRStrength)data[SSRHistory]=0; // No temporal override in GRW1-5.
        if(count==SkyX){

            // GRW1 used the shaft origin for both lights. Seed independent
            // controls on import, preserving the authored placement.
            std::copy_n(data+BeamX,3,data+SkyX);
            data[SkyRadius]=data[BeamLength]*3;
            data[SkyRed]=88;data[SkyGreen]=100;data[SkyBlue]=84;
            data[SkyPower]=std::min(100,data[BeamPower]);
        }
        std::copy_n(data,Count,values);
        return true;
    }
    bool read(const wchar_t* path){
        FILE* f=nullptr;
        if(_wfopen_s(&f,path,L"rb"))return false;
        int data[words]{};
        const size_t size=fread(data,1,sizeof(data),f);
        const bool complete=fgetc(f)==EOF&&!ferror(f);
        fclose(f);
        return complete&&size>=sizeof(int)&&decode(data[0],data+1,size-sizeof(int));
    }
};
