#pragma once
// Maps of Half-Life and Counter-Strike 1.6 (.bsp, version 30). A map becomes a .glb and goes the way of all models, as a .blend does.
// Pictures inside of the file come with it. Those of the wads do not: <map>.pictures.json beside the map says which picture
// of our game each of them gets, {"SandRoad":"ston\\ston_beton05"} or
// {"SandRoad":["ston\\ston_beton05","materials\\concrete"]} with the matter it is made of; the list is made by itself and the map is imported again when it is saved.
// Where players begin, bomb places and lamps go into <map>.places.json, in metres of the scene.
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace GammaSDK {
class Bsp {
    using Json=nlohmann::json;
    using Path=std::filesystem::path;
    using Bytes=std::vector<unsigned char>;
    struct Failed { std::string why; };
    static constexpr float Metre=.0254f; // a unit is an inch
    Bytes all;

    static std::string low(std::string s) { for (auto& c:s) if (c>='A' && c<='Z') c+=32; return s; }
    template<class T> T value(size_t at) const { if (at+sizeof(T)>all.size()) throw Failed{"the file is cut short"}; T v; memcpy(&v,&all[at],sizeof(T)); return v; }
    std::pair<size_t,size_t> lump(int i,size_t one) const {
        const size_t at=value<unsigned>(4+i*8),size=value<unsigned>(8+i*8);
        if (at+size>all.size()) throw Failed{"the file is cut short"};
        return {at,size/one};
    }
    std::string name(size_t at) const { std::string s; for (int i=0;i<16;++i) { const char c=char(value<unsigned char>(at+i)); if (!c) break; s+=c; } return s; }
    // Tools of the mapper, nobody sees them
    static bool hidden(const std::string& picture) {
        static const std::set<std::string> list={"sky","clip","null","origin","hint","skip","aaatrigger","translucent","bevel","contentwater"};
        return list.count(low(picture))>0;
    }
    using Thing=std::map<std::string,std::string>;
    std::vector<Thing> things() const {
        const auto [at,size]=lump(0,1);
        std::vector<Thing> out;
        std::string word,key;
        bool open=false,second=false;
        for (size_t i=at;i<at+size;++i) {
            const char c=char(all[i]);
            if (open) { if (c=='"') { open=false; if (second && !out.empty()) out.back()[key]=word; else key=word; second=!second; } else word+=c; }
            else if (c=='"') { open=true; word.clear(); }
            else if (c=='{') { out.emplace_back(); second=false; }
        }
        return out;
    }
    static std::array<float,3> three(const std::string& s) { std::array<float,3> v{}; sscanf_s(s.c_str(),"%f %f %f",&v[0],&v[1],&v[2]); return v; }
    static std::string text(const Thing& t,const char* key) { const auto i=t.find(key); return i==t.end()?"":i->second; }
    // A picture with 256 colours as a .bmp with a see-through part
    Bytes picture(size_t at,unsigned w,unsigned h,bool holes) const {
        const size_t pixels=at+value<unsigned>(at+24),colours=pixels+size_t(w)*h*85/64+2;
        Bytes out(14+124+size_t(w)*h*4);
        auto put=[&](size_t p,unsigned v,int n) { for (int i=0;i<n;++i) out[p+i]=(unsigned char)(v>>i*8); };
        put(0,0x4D42,2); put(2,unsigned(out.size()),4); put(10,138,4);
        put(14,124,4); put(18,w,4); put(22,h,4); put(26,1,2); put(28,32,2); put(30,3,4); put(34,w*h*4,4);
        put(54,0xFF0000,4); put(58,0xFF00,4); put(62,0xFF,4); put(66,0xFF000000,4); put(70,0x73524742,4);
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            const auto c=value<unsigned char>(pixels+size_t(y)*w+x);
            const size_t to=138+(size_t(h-1-y)*w+x)*4;
            for (int k=0;k<3;++k) out[to+k]=value<unsigned char>(colours+c*3+2-k);
            out[to+3]=holes && c==255?0:255;
        }
        return out;
    }
    static Json list(const Path& file) { std::ifstream in(file); auto j=Json::parse(in,nullptr,false); return j.is_object()?j:Json::object(); }
    static void write(const Path& file,const Json& j) { std::ofstream(file,std::ios::trunc)<<j.dump(1,'\t',false,Json::error_handler_t::replace); }

    void make(const Path& from,const Path& to) {
        { std::ifstream in(from,std::ios::binary); all.assign((std::istreambuf_iterator<char>(in)),{}); }
        if (value<int>(0)!=30) throw Failed{"only maps of Half-Life and Counter-Strike 1.6 can be read"};
        const auto planes=lump(1,20),textures=lump(2,1),points=lump(3,12),ways=lump(6,40),faces=lump(7,20),edges=lump(12,4),around=lump(13,4),models=lump(14,64);
        struct Texture { std::string name; unsigned w=0,h=0; size_t at=0; bool inside=false; };
        std::vector<Texture> all1;
        for (int i=0,n=value<int>(textures.first);i<n;++i) {
            const int off=value<int>(textures.first+4+i*4);
            Texture t;
            if (off>=0) { t.at=textures.first+off; t.name=name(t.at); t.w=value<unsigned>(t.at+16); t.h=value<unsigned>(t.at+20); t.inside=value<unsigned>(t.at+24)!=0; }
            if (!t.w || t.w>4096) t.w=64;
            if (!t.h || t.h>4096) t.h=64;
            all1.push_back(t);
        }
        // Only what is a wall or a floor: triggers and places of the bomb are not
        const auto all2=things();
        std::map<int,std::array<float,3>> shown{{0,{}}};
        for (auto& t:all2) if (const auto m=text(t,"model");m.size()>1 && m[0]=='*' && text(t,"classname").rfind("trigger",0)!=0 && text(t,"classname").find("bomb")==std::string::npos &&
            text(t,"classname")!="func_buyzone" && text(t,"classname")!="func_ladder") shown[atoi(m.c_str()+1)]=three(text(t,"origin"));
        struct Part { std::vector<float> points,normals,uv; std::vector<unsigned> faces; };
        std::map<int,Part> parts;
        for (auto& [m,shift]:shown) {
            if (m<0 || size_t(m)>=models.second) continue;
            const int first=value<int>(models.first+m*64+56),count=value<int>(models.first+m*64+60);
            for (int f=first;f<first+count;++f) {
                if (f<0 || size_t(f)>=faces.second) throw Failed{"a wall is missing"};
                const size_t face=faces.first+size_t(f)*20;
                const size_t plane=planes.first+size_t(value<unsigned short>(face))*20,way=ways.first+size_t(value<unsigned short>(face+10))*40;
                const int side=value<unsigned short>(face+2),edge=value<int>(face+4),n=value<unsigned short>(face+8),pic=value<int>(way+32);
                if (n<3 || pic<0 || size_t(pic)>=all1.size() || hidden(all1[pic].name)) continue;
                float normal[3];
                for (int k=0;k<3;++k) normal[k]=value<float>(plane+k*4)*(side?-1.f:1.f);
                auto& part=parts[pic];
                const auto base=unsigned(part.points.size()/3);
                std::vector<std::array<float,3>> ring;
                for (int i=0;i<n;++i) {
                    const int e=value<int>(around.first+size_t(edge+i)*4);
                    const auto v=value<unsigned short>(edges.first+size_t(abs(e))*4+(e<0?2:0));
                    std::array<float,3> p;
                    for (int k=0;k<3;++k) p[k]=value<float>(points.first+size_t(v)*12+k*4);
                    float uv[2];
                    for (int k=0;k<2;++k) uv[k]=(p[0]*value<float>(way+k*16)+p[1]*value<float>(way+k*16+4)+p[2]*value<float>(way+k*16+8)+value<float>(way+k*16+12))/(k?all1[pic].h:all1[pic].w);
                    for (int k=0;k<3;++k) p[k]+=shift[k];
                    ring.push_back(p);
                    part.points.insert(part.points.end(),{p[0]*Metre,p[2]*Metre,-p[1]*Metre});
                    part.normals.insert(part.normals.end(),{normal[0],normal[2],-normal[1]});
                    part.uv.insert(part.uv.end(),{uv[0],uv[1]});
                }
                for (int i=1;i+1<n;++i) {
                    float a[3],b[3];
                    for (int k=0;k<3;++k) { a[k]=ring[i][k]-ring[0][k]; b[k]=ring[i+1][k]-ring[0][k]; }
                    const float c[3]={a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
                    const float facing=c[0]*normal[0]+c[1]*normal[1]+c[2]*normal[2];
                    if (std::abs(facing)<1e-3f) continue;
                    if (facing>0) part.faces.insert(part.faces.end(),{base,base+i,base+i+1}); else part.faces.insert(part.faces.end(),{base,base+i+1,base+i});
                }
            }
        }
        // Which pictures the map wants from others
        const auto words=beside(from,".pictures.json");
        const auto known=list(words);
        Json wanted=known;
        Bytes body;
        Json doc={{"asset",{{"version","2.0"}}},{"scene",0},{"scenes",{{{"nodes",{0}}}}},{"nodes",{{{"mesh",0},{"name","map"}}}},
            {"meshes",{{{"primitives",Json::array()}}}},{"materials",Json::array()},{"accessors",Json::array()},{"bufferViews",Json::array()}};
        auto add=[&](const void* data,size_t size) {
            while (body.size()&3) body.push_back(0);
            doc["bufferViews"].push_back({{"buffer",0},{"byteOffset",body.size()},{"byteLength",size}});
            const auto* p=static_cast<const unsigned char*>(data);
            body.insert(body.end(),p,p+size);
            return int(doc["bufferViews"].size()-1);
        };
        auto numbers=[&](const auto& v,int kind,const char* type,int width) {
            const int at=add(v.data(),v.size()*4);
            doc["accessors"].push_back({{"bufferView",at},{"componentType",kind},{"count",v.size()/width},{"type",type}});
            return int(doc["accessors"].size()-1);
        };
        for (auto& [pic,part]:parts) {
            if (part.faces.empty()) continue;
            const auto& t=all1[pic];
            const bool holes=!t.name.empty() && t.name[0]=='{';
            Json look={{"name",t.name},{"pbrMetallicRoughness",{{"metallicFactor",0},{"roughnessFactor",.95}}}};
            std::string ours,stuff;
            if (const auto k=known.find(t.name);k!=known.end() && k->is_string()) ours=k->get<std::string>(); else if (k!=known.end() && k->is_array() && k->size()==2 && (*k)[0].is_string() && (*k)[1].is_string()) { ours=(*k)[0].get<std::string>(); stuff=(*k)[1].get<std::string>(); }
            if (!t.inside && !known.contains(t.name)) wanted[t.name]="";
            if (!ours.empty()) { look["extras"]={{"game_texture",ours}}; if (!stuff.empty()) look["extras"]["game_material"]=stuff; }
            else if (t.inside) {
                const auto image=picture(t.at,t.w,t.h,holes);
                doc["images"].push_back({{"bufferView",add(image.data(),image.size())},{"mimeType","image/bmp"}});
                doc["textures"].push_back({{"source",doc["images"].size()-1}});
                look["pbrMetallicRoughness"]["baseColorTexture"]={{"index",doc["textures"].size()-1}};
            } else look["pbrMetallicRoughness"]["baseColorFactor"]={.5,.45,.36,1};
            if (holes) { look["alphaMode"]="MASK"; look["doubleSided"]=true; }
            doc["materials"].push_back(look);
            Json one={{"attributes",{{"POSITION",numbers(part.points,5126,"VEC3",3)}}},{"material",doc["materials"].size()-1}};
            one["attributes"]["NORMAL"]=numbers(part.normals,5126,"VEC3",3);
            one["attributes"]["TEXCOORD_0"]=numbers(part.uv,5126,"VEC2",2);
            one["indices"]=numbers(part.faces,5125,"SCALAR",1);
            doc["meshes"][0]["primitives"].push_back(one);
        }
        if (doc["materials"].empty()) throw Failed{"there is nothing to see in this map"};
        if (wanted!=known) write(words,wanted);
        // The side axis turns round on the way to the game
        Json places=Json::array();
        for (auto& t:all2) {
            const auto kind=text(t,"classname");
            if (kind.rfind("info_player",0)!=0 && kind!="light" && kind!="light_spot" && kind!="light_environment" && kind!="func_bomb_target" && kind!="info_bomb_target") continue;
            auto p=three(text(t,"origin"));
            if (const auto m=text(t,"model");m.size()>1 && m[0]=='*') { const size_t at=models.first+size_t(atoi(m.c_str()+1))*64; for (int k=0;k<3;++k) p[k]=(value<float>(at+k*4)+value<float>(at+12+k*4))/2; }
            const float turn=text(t,"angles").empty()?float(atof(text(t,"angle").c_str())):three(text(t,"angles"))[1];
            const float a=turn*3.14159265f/180;
            Json one={{"kind",kind},{"position",{-p[0]*Metre,p[2]*Metre,-p[1]*Metre}},{"direction",{-std::cos(a),0.f,-std::sin(a)}}};
            if (const auto l=text(t,"_light");!l.empty()) one["light"]=l;
            places.push_back(one);
        }
        write(beside(from,".places.json"),places);
        while (body.size()&3) body.push_back(0);
        doc["buffers"]={{{"byteLength",body.size()}}};
        auto head=doc.dump(-1,' ',false,Json::error_handler_t::replace);
        while (head.size()&3) head+=' ';
        std::ofstream out(to,std::ios::binary|std::ios::trunc);
        auto number=[&](unsigned v) { out.write(reinterpret_cast<const char*>(&v),4); };
        number(0x46546C67); number(2); number(unsigned(12+8+head.size()+8+body.size()));
        number(unsigned(head.size())); number(0x4E4F534A); out.write(head.data(),std::streamsize(head.size()));
        number(unsigned(body.size())); number(0x004E4942); out.write(reinterpret_cast<const char*>(body.data()),std::streamsize(body.size()));
        if (!out) throw Failed{"the model could not be written"};
    }
public:
    static Path beside(const Path& map,const char* end) { auto p=map; p.replace_extension(); p+=end; return p; }
    static std::string convert(const Path& from,const Path& to) {
        try { Bsp().make(from,to); return {}; }
        catch (const Failed& f) { return f.why; }
        catch (const std::exception& e) { return e.what(); }
    }
};
}
