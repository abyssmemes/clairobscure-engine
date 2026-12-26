#pragma once
// A model from Blender in one file. The file (.glb) lies in rawdata\import of the project, as assets lie in the project
// of Godot, and becomes a source object, a model of the game, textures and relief every time it is saved.
// A model without motion stands still. With bones or moving parts it gets a skeleton and all its actions, and with
// -rigid at the end of the name it is a thing with weight.
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <wincodec.h>
#include <wrl/client.h>
#include "GammaGraph.h"
#include "GammaSceneModel.h"
#include "../../utils/xrDXT/xrDXT.h"

namespace GammaSDK {
class Gltf {
    using Path=std::filesystem::path;
    using Json=nlohmann::json;
    template<class T> using Com=Microsoft::WRL::ComPtr<T>;
    static constexpr float Rate=30.f;
    struct Failed { std::string why; };
    [[noreturn]] static void fail(std::string why) { throw Failed{std::move(why)}; }

    struct Quat { float x=0,y=0,z=0,w=1; };
    struct Pose { Fvector t{0,0,0},s{1,1,1}; Quat r; };
    struct Node {
        std::string name;
        int parent=-1,mesh=-1,skin=-1,bone=-1;
        Pose rest;
        Fmatrix own; // when the file gives a matrix
        bool matrix=false;
    };
    struct Bone { std::string name; int parent=-1,node=-1; Fmatrix rest; Fbox box; bool used=false; };
    struct Corner { Fvector p,n; Fvector2 uv; int bone[4]; float weight[4]; };
    struct Look { std::string name,texture,matter,shader; bool both=false,cut=false,clear=false; };
    struct Part { int look; std::vector<Corner> points; std::vector<std::array<int,3>> faces; };
    struct Track { int node,path; bool step=false,cubic=false; std::vector<float> time,value; };
    struct Clip { std::string name; float length=0; std::vector<Track> tracks; };
    struct Image { u32 w=0,h=0; std::vector<u8> pixels; }; // blue, green, red, alpha

    Json doc;
    std::vector<u8> data;
    std::vector<Node> nodes;
    std::vector<Bone> bones;
    std::vector<Look> looks;
    std::vector<Part> parts;
    std::vector<Clip> clips;
    std::string ref;

    static std::string plain(std::string s) {
        for (char& c:s) {
            c=char(tolower(u8(c)));
            if (u8(c)>127 || (!isalnum(u8(c)) && c!='_' && c!='-')) c='_';
        }
        return s.empty()?"unnamed":s;
    }
    static bool ends(const std::string& s,const char* with) {
        const size_t n=strlen(with);
        return s.size()>=n && !s.compare(s.size()-n,n,with);
    }
    static const Json& at(const Json& from,const char* list,int i) {
        const auto it=from.find(list);
        if (it==from.end() || !it->is_array() || i<0 || size_t(i)>=it->size()) fail(std::string("the file names a missing part of ")+list);
        return (*it)[i];
    }
    static float number(const Json& from,const char* key,float other) { const auto it=from.find(key); return it!=from.end() && it->is_number()?it->get<float>():other; }
    static int index(const Json& from,const char* key) { const auto it=from.find(key); return it!=from.end() && it->is_number_integer()?it->get<int>():-1; }
    static std::string text(const Json& from,const char* key) { const auto it=from.find(key); return it!=from.end() && it->is_string()?it->get<std::string>():""; }

    void open(const Path& file) {
        std::ifstream in(file,std::ios::binary);
        std::vector<u8> all((std::istreambuf_iterator<char>(in)),{});
        auto word=[&](size_t p) { u32 v=0; if (p+4<=all.size()) memcpy(&v,&all[p],4); return v; };
        if (all.size()<20 || word(0)!=0x46546C67 || word(4)!=2) fail("this is not a .glb file of version 2");
        for (size_t p=12;p+8<=all.size();) {
            const size_t size=word(p),kind=word(p+4);
            if (size>all.size()-p-8) fail("the file is cut short");
            const auto* from=all.data()+p+8;
            if (kind==0x4E4F534A) doc=Json::parse(from,from+size,nullptr,false);
            else if (kind==0x004E4942 && data.empty()) data.assign(from,from+size);
            p+=8+((size+3)&~size_t(3));
        }
        if (!doc.is_object()) fail("the description inside cannot be read");
        if (const auto need=doc.find("extensionsRequired");need!=doc.end()) for (auto& e:*need) {
            const auto name=e.get<std::string>();
            if (name.find("draco")!=std::string::npos || name.find("meshopt")!=std::string::npos) fail("turn off compression in the export of Blender");
        }
    }
    std::pair<const u8*,size_t> view(int i) const {
        const auto& v=at(doc,"bufferViews",i);
        if (v.value("buffer",0)!=0) fail("all data must be inside of the one file");
        const size_t from=v.value("byteOffset",size_t(0)),size=v.value("byteLength",size_t(0));
        if (from>data.size() || size>data.size()-from) fail("the file is cut short");
        return {data.data()+from,size};
    }
    std::vector<float> read(int i,int& width) const {
        const auto& a=at(doc,"accessors",i);
        const auto type=text(a,"type");
        width=type=="SCALAR"?1:type=="VEC2"?2:type=="VEC3"?3:type=="VEC4"?4:type=="MAT4"?16:0;
        const int kind=a.value("componentType",0);
        const size_t count=a.value("count",size_t(0)),one=kind==5120 || kind==5121?1:kind==5122 || kind==5123?2:4;
        if (!width || a.contains("sparse") || count>50000000) fail("numbers of an unknown kind");
        std::vector<float> out(count*width);
        const int source=index(a,"bufferView");
        if (source<0) return out;
        const auto [base,size]=view(source);
        const size_t from=a.value("byteOffset",size_t(0)),row=one*width;
        size_t step=at(doc,"bufferViews",source).value("byteStride",size_t(0));
        if (!step) step=row;
        if (count && (from>size || (count-1)*step+row>size-from)) fail("the file is cut short");
        const bool share=a.value("normalized",false);
        for (size_t r=0;r<count;++r) for (int c=0;c<width;++c) {
            const u8* p=base+from+r*step+c*one;
            float v=0;
            switch (kind) {
            case 5120: v=float(s8(*p)); if (share) v=std::max(v/127.f,-1.f); break;
            case 5121: v=float(*p); if (share) v/=255.f; break;
            case 5122: { s16 n; memcpy(&n,p,2); v=n; if (share) v=std::max(v/32767.f,-1.f); break; }
            case 5123: { u16 n; memcpy(&n,p,2); v=n; if (share) v/=65535.f; break; }
            case 5125: { u32 n; memcpy(&n,p,4); v=float(n); break; }
            case 5126: memcpy(&v,p,4); break;
            default: fail("numbers of an unknown kind");
            }
            out[r*width+c]=v;
        }
        return out;
    }

    // Blender is right-handed and the game left-handed: the side axis turns round
    static Fvector side(const float* v) { return {-v[0],v[1],v[2]}; }
    static Quat turn(const float* q) { return {q[0],-q[1],-q[2],q[3]}; }
    static Fmatrix matrix(const Pose& p) {
        const auto& q=p.r;
        Fmatrix m;
        m.i.set(1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.z*q.w),2*(q.x*q.z-q.y*q.w));
        m.j.set(2*(q.x*q.y-q.z*q.w),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.x*q.w));
        m.k.set(2*(q.x*q.z+q.y*q.w),2*(q.y*q.z-q.x*q.w),1-2*(q.x*q.x+q.y*q.y));
        m.i.mul(p.s.x); m.j.mul(p.s.y); m.k.mul(p.s.z);
        m.c=p.t;
        m._14=m._24=m._34=0; m._44=1;
        return m;
    }
    static Fmatrix matrix(const float* v) { // the same turn of the side axis on both ends
        Fmatrix m;
        m.i.set(v[0],-v[1],-v[2]); m.j.set(-v[4],v[5],v[6]); m.k.set(-v[8],v[9],v[10]); m.c.set(-v[12],v[13],v[14]);
        m._14=m._24=m._34=0; m._44=1;
        return m;
    }
    static Fvector apply(const Fmatrix& m,const Fvector& p) {
        return {m.i.x*p.x+m.j.x*p.y+m.k.x*p.z+m.c.x,m.i.y*p.x+m.j.y*p.y+m.k.y*p.z+m.c.y,m.i.z*p.x+m.j.z*p.y+m.k.z*p.z+m.c.z};
    }
    static Fmatrix times(const Fmatrix& a,const Fmatrix& b) {
        Fmatrix m;
        auto way=[&](const Fvector& v) { return Fvector{a.i.x*v.x+a.j.x*v.y+a.k.x*v.z,a.i.y*v.x+a.j.y*v.y+a.k.y*v.z,a.i.z*v.x+a.j.z*v.y+a.k.z*v.z}; };
        m.i=way(b.i); m.j=way(b.j); m.k=way(b.k); m.c=apply(a,b.c);
        m._14=m._24=m._34=0; m._44=1;
        return m;
    }
    static float mirror(const Fmatrix& m) { Fvector c; c.crossproduct(m.j,m.k); return m.i.dotproduct(c); }
    // Bones of the game turn and move, but do not stretch
    static Fmatrix stiff(Fmatrix m) {
        if (mirror(m)<0) m.i.invert();
        m.k.normalize_safe();
        if (m.k.square_magnitude()<.5f) m.k.set(0,0,1);
        m.i.mad(m.i,m.k,-m.i.dotproduct(m.k)); m.i.normalize_safe();
        if (m.i.square_magnitude()<.5f) m.i.set(1,0,0);
        m.j.crossproduct(m.k,m.i);
        return m;
    }
    static Fmatrix back(const Fmatrix& m) { // of a stiff one
        Fmatrix r;
        r.i.set(m.i.x,m.j.x,m.k.x); r.j.set(m.i.y,m.j.y,m.k.y); r.k.set(m.i.z,m.j.z,m.k.z);
        r.c.set(-m.i.dotproduct(m.c),-m.j.dotproduct(m.c),-m.k.dotproduct(m.c));
        r._14=r._24=r._34=0; r._44=1;
        return r;
    }

    void tree() {
        const auto list=doc.find("nodes");
        if (list==doc.end() || !list->is_array()) fail("the file is empty");
        nodes.resize(list->size());
        for (size_t i=0;i<nodes.size();++i) {
            const auto& from=(*list)[i];
            auto& n=nodes[i];
            n.name=text(from,"name");
            n.mesh=index(from,"mesh");
            n.skin=index(from,"skin");
            auto numbers=[&](const char* key,float* to,size_t count) {
                const auto it=from.find(key);
                if (it==from.end() || !it->is_array() || it->size()!=count) return false;
                for (size_t k=0;k<count;++k) to[k]=(*it)[k].get<float>();
                return true;
            };
            float v[16];
            if (numbers("matrix",v,16)) { n.own=matrix(v); n.matrix=true; }
            if (numbers("translation",v,3)) n.rest.t=side(v);
            if (numbers("rotation",v,4)) n.rest.r=turn(v);
            if (numbers("scale",v,3)) n.rest.s.set(v[0],v[1],v[2]);
            if (const auto kids=from.find("children");kids!=from.end()) for (auto& k:*kids) {
                const auto id=k.get<size_t>();
                if (id>=nodes.size()) fail("the tree of the file is broken");
                nodes[id].parent=int(i);
            }
        }
    }
    std::vector<Fmatrix> world(const std::vector<Pose>& now) const {
        std::vector<Fmatrix> out(nodes.size());
        std::vector<u8> done(nodes.size(),0);
        std::function<void(int,int)> go=[&](int i,int depth) {
            if (done[i]) return;
            if (depth>1000) fail("the tree of the file is broken");
            out[i]=nodes[i].matrix?nodes[i].own:matrix(now[i]);
            if (nodes[i].parent>=0) { go(nodes[i].parent,depth+1); out[i]=times(out[nodes[i].parent],out[i]); }
            done[i]=1;
        };
        for (size_t i=0;i<nodes.size();++i) go(int(i),0);
        return out;
    }
    std::vector<Pose> resting() const { std::vector<Pose> v; for (auto& n:nodes) v.push_back(n.rest); return v; }

    // What the thing is made of: the name of the material in Blender tells it, or its own property game_material
    static std::string matter(const Json& m,const std::string& name,bool moves) {
        std::string want;
        if (const auto extra=m.find("extras");extra!=m.end() && extra->is_object()) want=text(*extra,"game_material");
        auto known=[&](const std::string& n) { auto* one=PGMLib->GetMaterial(n.c_str()); return one && (!moves || one->Flags.test(SGameMtl::flDynamic)); };
        if (!want.empty() && known(want)) return want;
        const auto low=plain(name);
        for (auto* word:{"metal","wood","glass","concrete","brick","cloth","gravel","sand","grass","earth","water","plastic"})
            if (low.find(word)!=std::string::npos) for (const auto& from:{std::string("objects\\")+word,std::string("materials\\")+word})
                if (known(from)) return from;
        return moves && known("default_object")?"default_object":"default";
    }

    Image picture(int texture,u32 w=0,u32 h=0) const {
        const auto& t=at(doc,"textures",texture);
        int source=index(t,"source");
        if (source<0) fail("a texture is in an unknown format, use PNG or JPEG");
        const auto [bytes,size]=view(index(at(doc,"images",source),"bufferView"));
        CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        Com<IWICImagingFactory> factory;
        Com<IWICStream> stream;
        Com<IWICBitmapDecoder> decoder;
        Com<IWICBitmapFrameDecode> frame;
        Com<IWICFormatConverter> pixels;
        Com<IWICBitmapScaler> scaler;
        Image out;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
            FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(const_cast<u8*>(bytes),DWORD(size))) ||
            FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)) ||
            FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&out.w,&out.h)) ||
            FAILED(factory->CreateFormatConverter(&pixels)) ||
            FAILED(pixels->Initialize(frame.Get(),GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))
            fail("a texture cannot be read, use PNG or JPEG");
        auto fit=[](u32 n) { u32 p=4; while (p<4096 && p*3/2<=n) p*=2; return p; }; // the nearest size that the game likes
        out.w=w?w:fit(out.w); out.h=h?h:fit(out.h);
        out.pixels.resize(size_t(out.w)*out.h*4);
        if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(pixels.Get(),out.w,out.h,WICBitmapInterpolationModeFant)) ||
            FAILED(scaler->CopyPixels(nullptr,out.w*4,UINT(out.pixels.size()),out.pixels.data()))) fail("a texture cannot be read");
        return out;
    }
    static Image plate(u32 side,u8 r,u8 g,u8 b,u8 a) {
        Image out{side,side,std::vector<u8>(size_t(side)*side*4)};
        for (size_t i=0;i<out.pixels.size();i+=4) { out.pixels[i]=b; out.pixels[i+1]=g; out.pixels[i+2]=r; out.pixels[i+3]=a; }
        return out;
    }
    static u8 shade(float linear) { // colours of Blender are light, pictures are not
        linear=clampr(linear,0.f,1.f);
        return u8(clampr((linear<=.0031308f?linear*12.92f:1.055f*powf(linear,1/2.4f)-.055f)*255.f+.5f,0.f,255.f));
    }
    static Path folder(const char* alias) { string_path p; FS.update_path(p,alias,""); return p; }
public:
    static void describe(const std::string& name,STextureParams& params) {
        CMemoryWriter out;
        out.open_chunk(0x0810); out.w_u16(0x0012); out.close_chunk();
        out.open_chunk(0x0813); out.w_u32(1); out.close_chunk(); // a texture
        params.Save(out);
        out.save_to((folder("$game_textures$")/(name+".thm")).string().c_str());
    }
private:
    static int textureOf(const Json& from,const char* key) { const auto it=from.find(key); return it==from.end()?-1:index(*it,"index"); }
    void paint(const Json& m,Look& look) {
        const Json none=Json::object();
        const auto it=m.find("pbrMetallicRoughness");
        const Json& pbr=it==m.end()?none:*it;
        const auto name=ref+"_"+look.name;
        std::error_code error;
        const auto file=folder("$game_textures$")/(name+".dds");
        std::filesystem::create_directories(file.parent_path(),error);
        float tint[4]={1,1,1,1},shine[3]={0,0,0};
        if (const auto f=pbr.find("baseColorFactor");f!=pbr.end()) for (int k=0;k<4;++k) tint[k]=(*f)[k].get<float>();
        if (const auto f=m.find("emissiveFactor");f!=m.end()) for (int k=0;k<3;++k) shine[k]=(*f)[k].get<float>();
        const bool shines=shine[0]+shine[1]+shine[2]>.05f;
        int base=textureOf(pbr,"baseColorTexture");
        if (shines) { // light of its own: the picture of the light is the picture
            const int light=textureOf(m,"emissiveTexture");
            if (light>=0) base=light; else if (base<0) std::copy(shine,shine+3,tint);
            look.shader="models\\selflight";
        }
        Image colour=base>=0?picture(base):plate(16,255,255,255,255);
        if (base<0 || tint[0]*tint[1]*tint[2]*tint[3]<.999f) for (size_t i=0;i<colour.pixels.size();i+=4) {
            auto* p=&colour.pixels[i];
            const float light[3]={shade(tint[2])/255.f,shade(tint[1])/255.f,shade(tint[0])/255.f};
            for (int k=0;k<3;++k) p[k]=u8(p[k]*light[k]);
            p[3]=u8(p[3]*clampr(tint[3],0.f,1.f));
        }
        const bool alpha=look.cut || look.clear;
        if (look.cut) { // the game cuts at its own height
            const float edge=number(m,"alphaCutoff",.5f);
            for (size_t i=3;i<colour.pixels.size();i+=4) colour.pixels[i]=u8(clampr((colour.pixels[i]/255.f-edge)*4+.78f,0.f,1.f)*255);
        }
        STextureParams params;
        params.Clear();
        params.type=STextureParams::ttImage;
        params.fmt=alpha?STextureParams::tfDXT5:STextureParams::tfDXT1;
        params.flags.set(STextureParams::flDitherColor,false);
        params.flags.set(STextureParams::flHasAlpha,alpha);
        params.width=int(colour.w); params.height=int(colour.h);
        const float metal=number(pbr,"metallicFactor",1),rough=number(pbr,"roughnessFactor",1);
        params.material=metal>.5f?STextureParams::tmPhong_Metal:STextureParams::tmBlin_Phong;
        params.material_weight=.5f;
        if (DXTUtils::Compress(file.string().c_str(),colour.pixels.data(),nullptr,colour.w,colour.h,colour.w*4,&params,4)!=1) fail("the texture "+name+" could not be written");
        // Relief and shine lie in one more pair of pictures
        const int normal=textureOf(m,"normalTexture"),surface=textureOf(pbr,"metallicRoughnessTexture");
        if (!shines) {
            Image relief=normal>=0?picture(normal):surface>=0?picture(surface):plate(16,128,128,255,255);
            Image dull=surface>=0?picture(surface,relief.w,relief.h):Image();
            std::vector<u8> gloss(relief.pixels.size());
            const float strength=normal>=0?number(m["normalTexture"],"scale",1):0;
            for (size_t i=0;i<gloss.size();i+=4) {
                const float r=clampr(rough*(dull.pixels.empty()?1.f:dull.pixels[i+1]/255.f),0.f,1.f);
                const float k=clampr(metal*(dull.pixels.empty()?1.f:dull.pixels[i]/255.f),0.f,1.f);
                gloss[i]=gloss[i+1]=gloss[i+2]=128;
                gloss[i+3]=u8(255*clampr((1-r)*(.45f+.55f*k),.02f,1.f));
                auto* p=&relief.pixels[i];
                Fvector n;
                n.set((p[2]/127.5f-1)*strength,-(p[1]/127.5f-1)*strength,p[0]/127.5f-1); // down is plus in the game
                if (normal<0) n.set(0,0,1);
                n.normalize_safe();
                p[2]=u8(n.x*127.5f+128); p[1]=u8(n.y*127.5f+128); p[0]=u8(std::min(255.f,n.z*127.5f+128)); p[3]=255;
            }
            STextureParams bump;
            bump.Clear();
            bump.type=STextureParams::ttBumpMap;
            bump.fmt=STextureParams::tfDXT5;
            bump.width=int(relief.w); bump.height=int(relief.h);
            const auto bumped=folder("$game_textures$")/(name+"_bump.dds");
            const int res=DXTUtils::Compress(bumped.string().c_str(),gloss.data(),relief.pixels.data(),relief.w,relief.h,relief.w*4,&bump,4);
            if (res==1 || res==-1000) {
                params.bump_mode=STextureParams::tbmUse;
                params.bump_name=(name+"_bump").c_str();
                describe(name+"_bump",bump);
            } else Msg("! GRE import: no relief for %s",name.c_str());
        }
        describe(name,params);
        look.texture=name;
    }
    void materials(bool moves) {
        std::set<std::string> taken;
        const auto list=doc.find("materials");
        const size_t count=list==doc.end()?0:list->size();
        for (size_t i=0;i<=count;++i) { // the last one is for faces without a material
            const Json m=i<count?(*list)[i]:Json{{"pbrMetallicRoughness",{{"baseColorFactor",{.6,.6,.6,1}},{"metallicFactor",0}}}};
            Look look;
            look.name=i<count?plain(text(m,"name")):"plain";
            while (!taken.insert(look.name).second) look.name+="_"+std::to_string(i);
            const auto mode=text(m,"alphaMode");
            look.cut=mode=="MASK"; look.clear=mode=="BLEND";
            look.both=m.value("doubleSided",false);
            look.shader=look.cut?"models\\model_aref":look.clear?"models\\transparent":"models\\model";
            look.matter=matter(m,i<count?text(m,"name"):"",moves);
            bool used=false;
            for (auto& p:parts) used|=p.look==int(i);
            // A picture that is in the game already, a property "game_texture" of the material
            std::string ours;
            if (const auto extra=m.find("extras");extra!=m.end() && extra->is_object()) ours=text(*extra,"game_texture");
            if (string_path p;!ours.empty() && FS.exist(p,"$game_textures$",(ours+".dds").c_str())) look.texture=ours;
            else if (used) paint(m,look);
            looks.push_back(std::move(look));
        }
    }

    void actions() {
        const auto list=doc.find("animations");
        if (list==doc.end()) return;
        std::set<std::string> taken;
        for (auto& from:*list) {
            Clip clip;
            clip.name=plain(text(from,"name"));
            while (!taken.insert(clip.name).second) clip.name+="_"+std::to_string(clips.size());
            if (!from.contains("channels")) continue;
            for (auto& c:from["channels"]) {
                const auto target=c.find("target");
                if (target==c.end()) continue;
                Track track;
                track.node=index(*target,"node");
                const auto path=text(*target,"path");
                track.path=path=="translation"?0:path=="rotation"?1:path=="scale"?2:-1;
                if (track.node<0 || size_t(track.node)>=nodes.size() || track.path<0) continue;
                const auto& s=at(from,"samplers",index(c,"sampler"));
                const auto how=text(s,"interpolation");
                track.step=how=="STEP"; track.cubic=how=="CUBICSPLINE";
                int width;
                track.time=read(index(s,"input"),width);
                track.value=read(index(s,"output"),width);
                const size_t need=track.time.size()*(track.path==1?4:3)*(track.cubic?3:1);
                if (track.time.empty() || track.value.size()<need) continue;
                clip.length=std::max(clip.length,track.time.back());
                clip.tracks.push_back(std::move(track));
            }
            if (!clip.tracks.empty() && clip.length>0) clips.push_back(std::move(clip));
        }
    }
    static void put(Pose& pose,const Track& t,float now) {
        const int n=t.path==1?4:3;
        const size_t row=size_t(n)*(t.cubic?3:1),last=t.time.size()-1;
        size_t b=std::upper_bound(t.time.begin(),t.time.end(),now)-t.time.begin();
        const size_t a=b?b-1:0;
        b=std::min(b,last);
        const float span=t.time[b]-t.time[a],k=span>0?clampr((now-t.time[a])/span,0.f,1.f):0;
        const float* x=&t.value[a*row+(t.cubic?n:0)];
        const float* y=&t.value[b*row+(t.cubic?n:0)];
        float v[4];
        if (t.step || a==b) std::copy(x,x+n,v);
        else if (t.cubic) {
            const float* out=&t.value[a*row+2*n];
            const float* in=&t.value[b*row];
            const float k2=k*k,k3=k2*k;
            for (int i=0;i<n;++i) v[i]=(2*k3-3*k2+1)*x[i]+span*(k3-2*k2+k)*out[i]+(3*k2-2*k3)*y[i]+span*(k3-k2)*in[i];
        } else {
            float sign=1,p=1-k,q=k;
            if (n==4) {
                float dot=0;
                for (int i=0;i<4;++i) dot+=x[i]*y[i];
                if (dot<0) { sign=-1; dot=-dot; }
                if (dot<.9995f) { const float w=acosf(dot),s=sinf(w); p=sinf((1-k)*w)/s; q=sinf(k*w)/s; }
            }
            for (int i=0;i<n;++i) v[i]=x[i]*p+y[i]*q*sign;
        }
        if (n==4) {
            const float len=_sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]+v[3]*v[3]);
            if (len>0) for (float& f:v) f/=len;
            pose.r=turn(v);
        } else if (t.path==0) pose.t=side(v);
        else pose.s.set(v[0],v[1],v[2]);
    }

    int joint(int node) const { for (;node>=0;node=nodes[node].parent) if (nodes[node].bone>=0) return nodes[node].bone; return 0; }
    void skeleton(const std::vector<Fmatrix>& rest) {
        std::vector<u8> keep(nodes.size(),0);
        if (const auto list=doc.find("skins");list!=doc.end()) for (auto& s:*list) for (auto& j:s["joints"]) {
            const auto id=j.get<size_t>();
            if (id>=nodes.size()) fail("the tree of the file is broken");
            keep[id]=1;
        }
        for (auto& c:clips) for (auto& t:c.tracks) keep[t.node]=1;
        // One root for all, as the game wants
        bones.push_back({"root",-1,-1,Fidentity});
        std::set<std::string> taken{"root"};
        std::function<void(int)> go=[&](int i) {
            if (keep[i]) {
                Bone b;
                b.name=plain(nodes[i].name);
                while (!taken.insert(b.name).second) b.name+="_"+std::to_string(i);
                b.parent=nodes[i].parent>=0?joint(nodes[i].parent):0;
                b.node=i;
                b.rest=stiff(rest[i]);
                nodes[i].bone=int(bones.size());
                bones.push_back(std::move(b));
            }
            for (size_t k=0;k<nodes.size();++k) if (nodes[k].parent==int(i)) go(int(k));
        };
        for (size_t i=0;i<nodes.size();++i) if (nodes[i].parent<0) go(int(i));
        for (auto& b:bones) b.box.invalidate();
        if (bones.size()>120) fail("the skeleton has "+std::to_string(bones.size()-1)+" bones, the game takes 119. Export only bones that deform");
    }
    void meshes(const std::vector<Fmatrix>& rest,bool moves) {
        const auto list=doc.find("materials");
        const int without=list==doc.end()?0:int(list->size());
        for (size_t i=0;i<nodes.size();++i) if (nodes[i].mesh>=0) {
            const auto& mesh=at(doc,"meshes",nodes[i].mesh);
            std::vector<int> joints; // bones of the skin
            std::vector<Fmatrix> bind;
            if (moves && nodes[i].skin>=0) {
                const auto& skin=at(doc,"skins",nodes[i].skin);
                int width=0;
                const int from=index(skin,"inverseBindMatrices");
                const auto inverse=from>=0?read(from,width):std::vector<float>();
                for (auto& j:skin["joints"]) {
                    const auto id=j.get<size_t>();
                    joints.push_back(nodes[id].bone);
                    bind.push_back(inverse.size()>=bind.size()*16+16?times(rest[id],matrix(&inverse[bind.size()*16])):rest[id]);
                }
            }
            for (auto& prim:mesh["primitives"]) {
                if (prim.value("mode",4)!=4 || !prim.contains("attributes")) continue;
                const auto& has=prim["attributes"];
                int w=0;
                auto get=[&](const char* name,int width) { const int id=index(has,name); int got=0; auto v=id<0?std::vector<float>():read(id,got); if (got!=width) v.clear(); return v; };
                const auto p=get("POSITION",3),n=get("NORMAL",3),uv=get("TEXCOORD_0",2),jo=get("JOINTS_0",4),we=get("WEIGHTS_0",4);
                if (p.empty()) continue;
                Part part;
                part.look=index(prim,"material");
                if (part.look<0 || part.look>=without) part.look=without;
                Fvector2 shift{0,0},scale{1,1};
                if (part.look<without) if (const auto pbr=(*list)[part.look].find("pbrMetallicRoughness");pbr!=(*list)[part.look].end())
                    if (const auto base=pbr->find("baseColorTexture");base!=pbr->end() && base->contains("extensions") && (*base)["extensions"].contains("KHR_texture_transform")) {
                        const auto& t=(*base)["extensions"]["KHR_texture_transform"];
                        if (t.contains("offset")) shift.set(t["offset"][0].get<float>(),t["offset"][1].get<float>());
                        if (t.contains("scale")) scale.set(t["scale"][0].get<float>(),t["scale"][1].get<float>());
                    }
                const bool skinned=!joints.empty() && jo.size()==we.size() && jo.size()/4==p.size()/3;
                const int one=moves?joint(int(i)):0;
                bool turned=mirror(rest[i])<0;
                for (size_t v=0;v<p.size()/3;++v) {
                    Corner c;
                    const Fvector from=side(&p[v*3]);
                    Fvector way{0,0,0};
                    if (n.size()==p.size()) way=side(&n[v*3]);
                    c.uv.set(uv.size()/2>v?uv[v*2]*scale.x+shift.x:0,uv.size()/2>v?uv[v*2+1]*scale.y+shift.y:0);
                    for (int k=0;k<4;++k) { c.bone[k]=one; c.weight[k]=k?0.f:1.f; }
                    auto bend=[](const Fmatrix& m,const Fvector& d) { // a normal under a stretch
                        Fvector x,y,z,o;
                        x.crossproduct(m.j,m.k); y.crossproduct(m.k,m.i); z.crossproduct(m.i,m.j);
                        o.set(x.x*d.x+y.x*d.y+z.x*d.z,x.y*d.x+y.y*d.y+z.y*d.z,x.z*d.x+y.z*d.y+z.z*d.z);
                        return o;
                    };
                    float sum=0;
                    if (skinned) for (int k=0;k<4;++k) sum+=we[v*4+k];
                    if (sum>0) {
                        turned=false;
                        c.p.set(0,0,0); c.n.set(0,0,0);
                        for (int k=0;k<4;++k) {
                            const float part_=we[v*4+k]/sum;
                            const auto id=std::min(size_t(jo[v*4+k]),joints.size()-1);
                            c.bone[k]=joints[id]; c.weight[k]=part_;
                            if (part_<=0) continue;
                            c.p.mad(apply(bind[id],from),part_);
                            c.n.mad(bend(bind[id],way),part_);
                        }
                    } else { c.p=apply(rest[i],from); c.n=bend(rest[i],way); if (turned) c.n.invert(); }
                    c.n.normalize_safe();
                    part.points.push_back(c);
                }
                std::vector<float> order;
                if (index(prim,"indices")>=0) order=read(index(prim,"indices"),w);
                else for (size_t v=0;v<part.points.size();++v) order.push_back(float(v));
                for (size_t f=0;f+3<=order.size();f+=3) {
                    std::array<int,3> face{int(order[f]),int(order[f+2]),int(order[f+1])}; // the turned side turns the faces
                    if (turned) std::swap(face[1],face[2]);
                    for (int id:face) if (id<0 || size_t(id)>=part.points.size()) fail("the faces of the file are broken");
                    part.faces.push_back(face);
                }
                if (!part.faces.empty()) parts.push_back(std::move(part));
            }
        }
        if (parts.empty()) fail("there is no mesh in the file");
    }

    void bone(CMemoryWriter& out,size_t i,const std::vector<Fmatrix>& local,bool weight) const {
        const auto& b=bones[i];
        auto chunk=[&](u32 id,auto fill) { out.open_chunk(id); fill(); out.close_chunk(); };
        chunk(1,[&]{ out.w_u16(2); });
        chunk(2,[&]{ out.w_stringZ(b.name.c_str()); out.w_stringZ(b.parent<0?"":bones[b.parent].name.c_str()); out.w_stringZ(b.name.c_str()); });
        Fvector turned;
        local[i].getXYZi(turned);
        chunk(3,[&]{ out.w_fvector3(local[i].c); out.w_fvector3(turned); out.w_float(.1f); });
        chunk(2,[&]{ out.w_stringZ(b.name.c_str()); });
        const auto stuff=looks[parts.front().look].matter;
        chunk(4,[&]{ out.w_stringZ(stuff.c_str()); });
        SBoneShape shape;
        if (b.used) {
            Fvector half;
            b.box.getradius(half);
            half.x=std::max(half.x,.01f); half.y=std::max(half.y,.01f); half.z=std::max(half.z,.01f);
            shape.type=SBoneShape::stBox;
            shape.box.m_rotate.identity();
            b.box.getcenter(shape.box.m_translate);
            shape.box.m_halfsize=half;
        }
        chunk(5,[&]{ out.w(&shape,sizeof(shape)); });
        SJointIKData joint;
        if (b.used && !clips.empty() && !weight) joint.type=jtJoint; // each follows its own motion
        chunk(8,[&]{ out.w_u32(0); });
        chunk(6,[&]{ out.w_u32(joint.type); out.w(joint.limits,sizeof(SJointLimit)*3); out.w_float(1); out.w_float(1); });
        chunk(9,[&]{ out.w_float(0); out.w_float(0); });
        chunk(16,[&]{ out.w_float(0); });
        Fvector middle{0,0,0};
        if (b.used) b.box.getcenter(middle);
        chunk(7,[&]{ out.w_float(weight && b.used?10.f:1.f); out.w_fvector3(middle); });
    }
    static std::vector<Fmatrix> locals(const std::vector<Bone>& bones,const std::vector<Fmatrix>& whole) {
        std::vector<Fmatrix> out;
        for (size_t i=0;i<bones.size();++i) out.push_back(bones[i].parent<0?whole[i]:times(back(whole[bones[i].parent]),whole[i]));
        return out;
    }
    void motions(CMemoryWriter& out) const {
        out.w_u32(u32(clips.size()));
        for (auto& clip:clips) {
            const int last=std::max(1,int(ceilf(clip.length*Rate-.01f)));
            std::vector<std::vector<std::array<float,6>>> keys(bones.size());
            for (int f=0;f<=last;++f) {
                auto now=resting();
                for (auto& t:clip.tracks) put(now[t.node],t,std::min(f/Rate,clip.length));
                const auto all=world(now);
                std::vector<Fmatrix> whole;
                for (auto& b:bones) whole.push_back(b.node<0?Fidentity:stiff(all[b.node]));
                const auto local=locals(bones,whole);
                for (size_t i=0;i<bones.size();++i) {
                    Fvector r;
                    local[i].getXYZi(r);
                    std::array<float,6> key{local[i].c.x,local[i].c.y,local[i].c.z,r.y,r.x,r.z}; // the heading goes before the pitch
                    if (f) for (int k=3;k<6;++k) { // no jumps over the half turn
                        const float was=keys[i].back()[k];
                        while (key[k]-was>PI) key[k]-=PI_MUL_2;
                        while (key[k]-was<-PI) key[k]+=PI_MUL_2;
                    }
                    keys[i].push_back(key);
                }
            }
            out.w_stringZ(clip.name.c_str());
            out.w_u32(0); out.w_u32(u32(last)); out.w_float(Rate);
            out.w_u16(0x0007);
            out.w_u8(ends(clip.name,"-once")?2:0); // stays at its end
            out.w_u16(u16(-1));
            out.w_float(1); out.w_float(2); out.w_float(2); out.w_float(1);
            out.w_u16(u16(bones.size()));
            for (size_t i=0;i<bones.size();++i) {
                out.w_stringZ(bones[i].name.c_str());
                out.w_u8(0);
                for (int k=0;k<6;++k) {
                    bool still=true;
                    for (auto& key:keys[i]) still&=fabsf(key[k]-keys[i][0][k])<1e-6f;
                    const size_t count=still?1:keys[i].size();
                    out.w_u8(1); out.w_u8(1);
                    out.w_u16(u16(count));
                    for (size_t f=0;f<count;++f) {
                        out.w_float(keys[i][f][k]); out.w_float(f/Rate); out.w_u8(3); // straight lines
                        for (int z=0;z<7;++z) out.w_float_q16(0,-32.f,32.f);
                    }
                }
            }
            out.w_u32(0);
        }
    }
    bool source(const Path& to,bool moves,bool weight) {
        struct Face { int v[6]; };
        std::vector<Fvector> points,normals;
        std::map<std::array<float,3>,int> known;
        std::vector<Fvector2> uv;
        std::vector<int> owner;
        std::vector<Face> faces;
        std::map<int,std::vector<int>> lists;
        std::vector<std::vector<std::pair<float,int>>> weights(bones.size());
        std::vector<std::vector<std::pair<int,int>>> refs; // of every corner: the map and the place in it
        Fbox box;
        box.invalidate();
        for (auto& part:parts) {
            const int first=int(owner.size());
            for (auto& c:part.points) {
                const auto found=known.emplace(std::array<float,3>{c.p.x,c.p.y,c.p.z},int(points.size()));
                if (found.second) { points.push_back(c.p); box.modify(c.p); }
                const int point=found.first->second;
                refs.push_back({{0,int(uv.size())}});
                owner.push_back(point);
                uv.push_back(c.uv);
                if (moves) for (int k=0;k<4;++k) if (c.weight[k]>.001f) {
                    auto& b=bones[c.bone[k]];
                    refs.back().push_back({c.bone[k]+1,int(weights[c.bone[k]].size())});
                    weights[c.bone[k]].push_back({c.weight[k],point});
                    if (c.weight[k]>.4f) { b.box.modify(apply(back(b.rest),c.p)); b.used=true; }
                }
            }
            auto& list=lists[part.look];
            for (auto& f:part.faces) {
                Face face;
                for (int k=0;k<3;++k) { face.v[k*2+1]=first+f[k]; face.v[k*2]=owner[first+f[k]]; }
                if (face.v[0]==face.v[2] || face.v[2]==face.v[4] || face.v[4]==face.v[0]) continue;
                Fvector flat;
                flat.mknormal(points[face.v[0]],points[face.v[2]],points[face.v[4]]);
                list.push_back(int(faces.size()));
                faces.push_back(face);
                for (int k:f) {
                    const auto& n=part.points[k].n.square_magnitude()>.5f?part.points[k].n:flat;
                    normals.push_back(Fvector().set(-n.x,n.y,-n.z)); // the source keeps them turned round
                }
            }
        }
        for (auto it=lists.begin();it!=lists.end();) it=it->second.empty()?lists.erase(it):std::next(it);
        if (faces.empty()) fail("there is no mesh in the file");
        CMemoryWriter out;
        auto chunk=[&](u32 id,auto fill) { out.open_chunk(id); fill(); out.close_chunk(); };
        chunk(0x7777,[&]{
            chunk(0x0900,[&]{ out.w_u16(0x0010); });
            chunk(0x0903,[&]{ out.w_u32(moves?u32(CEditableObject::eoDynamic|CEditableObject::eoHQExport):0); });
            // What moves by itself stays in its place and pushes others with its body
            if (moves && !clips.empty() && !weight) chunk(0x0912,[&]{ out.w_stringZ("[animated_object]\r\ncontroled_bones = all\r\n\r\n[collide]\r\nignore_static\r\n"); });
            chunk(0x0907,[&]{
                out.w_u32(u32(lists.size()));
                for (auto& [id,list]:lists) {
                    const auto& look=looks[id];
                    out.w_stringZ(look.name.c_str());
                    out.w_stringZ(moves || look.shader=="models\\selflight"?look.shader.c_str():look.cut?"def_shaders\\def_aref":look.clear?"def_shaders\\def_trans":"default");
                    out.w_stringZ("default");
                    out.w_stringZ(look.matter.c_str());
                    out.w_stringZ(look.texture.c_str());
                    out.w_stringZ("Texture");
                    out.w_u32(look.both?1:0); out.w_u32(0x112); out.w_u32(1);
                }
            });
            chunk(0x0910,[&]{ chunk(0,[&]{
                chunk(0x1000,[&]{ out.w_u16(0x0011); });
                chunk(0x1001,[&]{ out.w_stringZ("mesh"); });
                chunk(0x1004,[&]{ out.w(&box,sizeof(box)); });
                chunk(0x1002,[&]{ out.w_u8(1); });
                chunk(0x1005,[&]{ out.w_u32(u32(points.size())); out.w(points.data(),points.size()*sizeof(Fvector)); });
                chunk(0x1006,[&]{ out.w_u32(u32(faces.size())); out.w(faces.data(),faces.size()*sizeof(Face)); });
                chunk(0x1014,[&]{ out.w(normals.data(),normals.size()*sizeof(Fvector)); });
                std::vector<int> place(bones.size()+1,0); // bones without points have no map
                int maps=1;
                for (size_t i=0;i<bones.size();++i) if (!weights[i].empty()) place[i+1]=maps++;
                chunk(0x1008,[&]{
                    out.w_u32(u32(refs.size()));
                    for (auto& r:refs) { out.w_u8(u8(r.size())); for (auto& [map,id]:r) { out.w_u32(u32(place[map])); out.w_u32(u32(id)); } }
                });
                chunk(0x1009,[&]{
                    out.w_u16(u16(lists.size()));
                    for (auto& [id,list]:lists) { out.w_stringZ(looks[id].name.c_str()); out.w_u32(u32(list.size())); out.w(list.data(),list.size()*sizeof(int)); }
                });
                chunk(0x1012,[&]{
                    out.w_u32(u32(maps));
                    out.w_stringZ("Texture"); out.w_u8(2); out.w_u8(0); out.w_u8(0); out.w_u32(u32(uv.size()));
                    out.w(uv.data(),uv.size()*sizeof(Fvector2)); out.w(owner.data(),owner.size()*sizeof(int));
                    for (size_t i=0;i<bones.size();++i) if (!weights[i].empty()) {
                        out.w_stringZ(bones[i].name.c_str()); out.w_u8(1); out.w_u8(0); out.w_u8(1); out.w_u32(u32(weights[i].size()));
                        for (auto& w:weights[i]) out.w_float(w.first);
                        for (auto& w:weights[i]) out.w_u32(u32(w.second));
                    }
                });
            }); });
            if (moves) {
                std::vector<Fmatrix> whole;
                for (auto& b:bones) whole.push_back(b.rest);
                const auto local=locals(bones,whole);
                chunk(0x0921,[&]{ for (size_t i=0;i<bones.size();++i) chunk(u32(i),[&]{ bone(out,i,local,weight); }); });
                if (!clips.empty()) chunk(0x0916,[&]{ motions(out); });
                chunk(0x0923,[&]{ out.w_u32(1); out.w_stringZ("default"); out.w_u32(u32(bones.size())); for (auto& b:bones) out.w_stringZ(b.name.c_str()); });
            }
        });
        std::error_code error;
        std::filesystem::create_directories(to.parent_path(),error);
        return out.save_to(to.string().c_str());
    }
    static void tell(const Path& file) { // written by the packer, the editor learns of it when it writes itself
        std::ifstream in(file,std::ios::binary);
        std::vector<char> all((std::istreambuf_iterator<char>(in)),{});
        in.close();
        CMemoryWriter out;
        out.w(all.data(),all.size());
        out.save_to(file.string().c_str());
    }
    std::string make(const Path& file) {
        open(file);
        ref=called(file);
        tree();
        actions();
        const bool weight=ends(ref,"-rigid"),skinned=doc.contains("skins") && !doc["skins"].empty();
        const bool moves=weight || skinned || !clips.empty();
        const auto rest=world(resting());
        if (moves) skeleton(rest);
        meshes(rest,moves);
        materials(moves);
        const auto object=folder(_objects_)/(ref+".object"),model=folder(_game_meshes_)/(ref+".ogf");
        if (!source(object,moves,weight)) fail("the source could not be written");
        std::error_code error;
        std::filesystem::create_directories(model.parent_path(),error);
        for (std::filesystem::directory_iterator it(folder("$game_textures$")/"imported",error),end;!error && it!=end;it.increment(error))
            if (it->path().extension()==".dds" && ("imported\\"+it->path().filename().string()).rfind(ref+"_",0)==0) tell(it->path());
        auto* ready=new CEditableObject(ref.c_str());
        const auto smooth=EPrefs->SmoothGroup;
        EPrefs->SmoothGroup=ESmoothGroup::Normals; // the smoothness of Blender
        const bool done=ready->Load(object.string().c_str()) && (moves?ready->ExportOGF(model.string().c_str(),4):SceneModel::write(*ready,model));
        EPrefs->SmoothGroup=smooth;
        xr_delete(ready);
        if (!done) fail("the model of the game could not be written");
        size_t triangles=0;
        for (auto& p:parts) triangles+=p.faces.size();
        Msg("GRE import: %s, %u triangles, %u materials, %u bones, %u actions",ref.c_str(),u32(triangles),u32(looks.size()-1),u32(bones.size()),u32(clips.size()));
        return ref;
    }
public:
    static std::string called(const Path& file) { return "imported\\"+plain(file.stem().string()); }
    static Path sources() { return std::filesystem::current_path()/"rawdata"/"import"; }
    // The name of the model in the library, or why it did not come
    static std::string import(const Path& file,std::string& error) {
        try { return Gltf().make(file); }
        catch (const Failed& f) { error=f.why; }
        catch (const std::exception& e) { error=e.what(); }
        Msg("! GRE import: %s: %s",file.filename().string().c_str(),error.c_str());
        return {};
    }
    // The first action of a model plays when the thing stands in the game
    static std::string action(const std::string& ref) {
        const auto file=folder(_game_meshes_)/(ref+".ogf");
        auto* in=FS.r_open(file.string().c_str());
        if (!in) return {};
        std::string name;
        if (auto* all=in->open_chunk(OGF_S_MOTIONS)) {
            if (auto* one=all->open_chunk(1)) { shared_str s; one->r_stringZ(s); name=s.c_str(); one->close(); }
            all->close();
        }
        FS.r_close(in);
        return name;
    }
};
}
