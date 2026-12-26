#pragma once
// The small map of a location seen from above, as in Counter-Strike: made from the places where people can walk, so
// nobody has to draw it. Higher ground is lighter, the edges are bright.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace GammaSDK {
struct Radar {
    static constexpr int Side=1024;
    // bounds: x and z of the lower corner, then of the upper one, always a square
    static bool draw(const std::filesystem::path& walk,const std::filesystem::path& picture,float bounds[4]) {
        std::ifstream in(walk,std::ios::binary);
        std::vector<char> file{std::istreambuf_iterator<char>(in),{}};
        struct Head { uint32_t version,count; float cell,rise,low[3],high[3]; char id[16]; } head;
        if (file.size()<sizeof(head)) return false;
        memcpy(&head,file.data(),sizeof(head));
        if (head.version!=10 || !head.count || head.cell<=0 || file.size()<sizeof(head)+size_t(head.count)*23) return false;
        const int row=int((head.high[2]-head.low[2])/head.cell+1.5f),line=int((head.high[0]-head.low[0])/head.cell+1.5f);
        if (row<1 || line<1 || size_t(row)*line>16000000) return false;
        std::vector<float> ground(size_t(row)*line,-1.f);
        for (uint32_t i=0;i<head.count;++i) {
            const auto* p=reinterpret_cast<const unsigned char*>(file.data())+sizeof(head)+size_t(i)*23+18;
            const uint32_t xz=p[0]|p[1]<<8|p[2]<<16;
            const float y=(p[3]|p[4]<<8)/65535.f;
            if (xz<ground.size()) ground[xz]=std::max(ground[xz],y);
        }
        const float wide=std::max(head.high[0]-head.low[0],head.high[2]-head.low[2])+16.f;
        const float left=(head.low[0]+head.high[0]-wide)/2,down=(head.low[2]+head.high[2]-wide)/2;
        bounds[0]=left; bounds[1]=down; bounds[2]=left+wide; bounds[3]=down+wide;
        const auto at=[&](int x,int z) { return x<0 || z<0 || x>=line || z>=row?-1.f:ground[size_t(x)*row+z]; };
        std::vector<uint32_t> out(size_t(Side)*Side);
        for (int v=0;v<Side;++v) for (int u=0;u<Side;++u) {
            const float x=(left+(u+.5f)*wide/Side-head.low[0])/head.cell,z=(down+wide-(v+.5f)*wide/Side-head.low[2])/head.cell;
            const int a=int(std::floor(x)),b=int(std::floor(z));
            float part=0,height=0;
            for (int i=-1;i<3;++i) for (int k=-1;k<3;++k) {
                const float h=at(a+i,b+k),w=std::max(0.f,1.5f-std::abs(x-a-i))*std::max(0.f,1.5f-std::abs(z-b-k))/5.0625f;
                if (h>=0) part+=w,height+=h*w;
            }
            const auto step=[](float from,float to,float t) { t=std::clamp((t-from)/(to-from),0.f,1.f); return t*t*(3-2*t); };
            const float full=.42f,inside=step(full*.42f,full*.56f,part),edge=inside*(1-step(full*.62f,full*.8f,part));
            const float tone=part>0?.34f+.34f*height/part:0;
            const float light=tone+(.86f-tone)*edge;
            const auto byte=[](float t) { return uint32_t(std::clamp(t,0.f,1.f)*255+.5f); };
            out[size_t(v)*Side+u]=byte(.45f+.5f*inside)<<24|byte((.05f+(light-.05f)*inside))<<16|byte((.05f+(light*.97f-.05f)*inside))<<8|byte(.05f+(light*.88f-.05f)*inside);
        }
        uint32_t dds[32]={0x20534444,124,0x100F,Side,Side,Side*4};
        dds[19]=32; dds[20]=0x41; dds[22]=32; dds[23]=0xFF0000; dds[24]=0xFF00; dds[25]=0xFF; dds[26]=0xFF000000; dds[27]=0x1000;
        std::error_code ec;
        std::filesystem::create_directories(picture.parent_path(),ec);
        std::ofstream made(picture,std::ios::binary|std::ios::trunc);
        made.write(reinterpret_cast<char*>(dds),sizeof(dds)).write(reinterpret_cast<char*>(out.data()),out.size()*4);
        return bool(made);
    }
    // The picture and its place go to the description of the level, the game takes them from there for the small and the big map
    static bool put(const std::filesystem::path& gamedata,const std::string& level) {
        namespace fs=std::filesystem;
        float b[4];
        const auto about=gamedata/"levels"/level/"level.ltx";
        if (!draw(gamedata/"levels"/level/"level.ai",gamedata/"textures"/"map"/("map_"+level+".dds"),b)) return false;
        std::ifstream in(about,std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in),{}};
        in.close();
        const auto from=text.find("[level_map]");
        if (from!=std::string::npos) {
            const auto to=text.find("\n[",from);
            text.erase(from,to==std::string::npos?to:to+1-from);
        }
        char lines[160];
        sprintf_s(lines,"[level_map]\r\nbound_rect = %.2f, %.2f, %.2f, %.2f\r\ntexture = ",b[0],b[1],b[2],b[3]);
        if (!text.empty() && text.back()!='\n') text+="\r\n";
        std::ofstream out(about,std::ios::binary|std::ios::trunc);
        out<<text<<lines<<"map\\map_"<<level<<"\r\n";
        return bool(out);
    }
};
}
