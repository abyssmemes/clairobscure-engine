#pragma once
#include "GammaAsset.h"
#include "GammaThumbnail.h"
#include "GammaGltf.h"
#include <functional>

namespace GammaSDK {
// The surfaces of a model of the game: the picture and the way it is drawn belong to the model, the relief, the shine
// and the kind of matter belong to the picture. What the user sets is kept in rawdata/materials next to what was there
// before, so every change starts from the original and can be taken back.
class Material {
    using Path=std::filesystem::path;
    using Json=nlohmann::json;
    using Bytes=std::vector<u8>;
    using Image=Thumbnails::Image;
    using Pair=std::pair<std::string,std::string>;
public:
    struct Matter { // of a picture
        std::string bump,detail;
        float relief=1,shine=1,repeat=1,weight=.5f;
        int kind=1;
        bool operator==(const Matter& o) const { return bump==o.bump && detail==o.detail && relief==o.relief && shine==o.shine && repeat==o.repeat && weight==o.weight && kind==o.kind; }
    };
    struct Surface { std::string texture,shader; bool operator==(const Surface& o) const { return texture==o.texture && shader==o.shader; } };
    struct State {
        std::vector<Surface> surfaces;
        std::map<std::string,Matter> matters;
        bool operator==(const State& o) const { return surfaces==o.surfaces && matters==o.matters; }
    };
private:
    std::string model;
    std::vector<Thumbnails::Mesh> meshes;
    std::vector<int> whose;       // the surface of every mesh
    State now,saved,first;        // first: as the pack or the import made it
    int chosen=0;
    History* undo=nullptr;
    void* owner=nullptr;

    static Path place(const char* kind,const std::string& name) { return std::filesystem::current_path()/"rawdata"/"materials"/kind/(name+".json"); }
    static Path folder(const char* alias) { string_path p; FS.update_path(p,alias,""); return p; }
    static Json stored(const Path& file) {
        std::ifstream in(file,std::ios::binary);
        if (!in) return {};
        auto j=Json::parse(in,nullptr,false);
        return j.is_object()?j:Json();
    }
    static bool store(const Path& file,const Json& j) {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(),ec);
        std::ofstream out(file,std::ios::binary|std::ios::trunc);
        out<<j.dump(1);
        return bool(out);
    }
    static bool params(const std::string& texture,STextureParams& p) {
        p.Clear();
        Bytes bytes;
        if (!Thumbnails::read(_game_textures_,texture+".thm",bytes)) return false;
        IReader in(bytes.data(),u32(bytes.size()));
        if (!in.find_chunk(THM_CHUNK_TEXTUREPARAM)) return false;
        p.Load(in);
        return true;
    }
    static Json write(const Matter& m) { return {{"bump",m.bump},{"detail",m.detail},{"relief",m.relief},{"shine",m.shine},{"repeat",m.repeat},{"weight",m.weight},{"kind",m.kind}}; }
    static Matter matter(const Json& j) {
        Matter m;
        m.bump=j.value("bump",""); m.detail=j.value("detail",""); m.relief=j.value("relief",1.f); m.shine=j.value("shine",1.f);
        m.repeat=j.value("repeat",1.f); m.weight=j.value("weight",.5f); m.kind=j.value("kind",1);
        return m;
    }
    void learn(const std::string& texture) {
        if (texture.empty() || now.matters.count(texture)) return;
        Matter is;
        STextureParams p;
        if (params(texture,p)) {
            if (p.bump_mode==STextureParams::tbmUse || p.bump_mode==STextureParams::tbmUseParallax) is.bump=p.bump_name.c_str()?p.bump_name.c_str():"";
            if (p.flags.is_any(STextureParams::flDiffuseDetail|STextureParams::flBumpDetail) && p.detail_name.size()) { is.detail=p.detail_name.c_str(); is.repeat=p.detail_scale; }
            is.kind=int(p.material); is.weight=p.material_weight;
        }
        if (is.bump.empty()) is.relief=0; // one could be made out of the picture
        auto was=is;
        if (const auto j=stored(place("textures",texture));!j.empty()) { was=matter(j["was"]); is=matter(j["now"]); }
        now.matters[texture]=is;
        saved.matters[texture]=is;
        first.matters[texture]=was;
    }

    // Baking ------------------------------------------------------------------------------------------------------------
    struct Relief { u32 w=0,h=0; std::vector<Fvector> normal; std::vector<float> gloss,height; };
    static Image whole(const std::string& texture,int most=4096) {
        Bytes bytes;
        return Thumbnails::read(_game_textures_,texture+".dds",bytes)?Thumbnails::decode(bytes,most):Image();
    }
    static Relief relief(const std::string& texture,const Matter& m,int most) {
        Relief r;
        if (!m.bump.empty()) {
            const auto a=whole(m.bump,most);
            const auto b=whole(m.bump+"#",most);
            if (!a.w) return r;
            r.w=a.w; r.h=a.h;
            const size_t n=size_t(r.w)*r.h;
            r.normal.resize(n); r.gloss.resize(n); r.height.assign(n,.5f);
            const bool fine=b.w==a.w && b.h==a.h;
            for (size_t i=0;i<n;++i) {
                const u8* p=&a.rgba[i*4];
                const u8* q=fine?&b.rgba[i*4]:nullptr;
                auto part=[&](int c,int e) { return p[c]/255.f+(q?q[e]/255.f-1.f:-.5f); };
                r.normal[i].set(part(3,0),part(2,1),part(1,2));
                r.gloss[i]=p[0]/255.f;
                if (q) r.height[i]=q[3]/255.f;
            }
        } else { // the dark places of the picture lie deeper
            const auto a=whole(texture,most);
            if (!a.w) return r;
            r.w=a.w; r.h=a.h;
            const size_t n=size_t(r.w)*r.h;
            r.normal.resize(n); r.gloss.resize(n); r.height.resize(n);
            for (size_t i=0;i<n;++i) r.height[i]=(a.rgba[i*4]*.3f+a.rgba[i*4+1]*.59f+a.rgba[i*4+2]*.11f)/255.f;
            const float k=2.f*r.w/512.f;
            for (u32 y=0;y<r.h;++y) for (u32 x=0;x<r.w;++x) {
                auto h=[&](u32 i,u32 j) { return r.height[size_t(j%r.h)*r.w+i%r.w]; };
                const float dx=h(x+1,y)-h(x+r.w-1,y),dy=h(x,y+1)-h(x,y+r.h-1);
                auto& to=r.normal[size_t(y)*r.w+x];
                to.set(-dx*k,-dy*k,1);
                r.gloss[size_t(y)*r.w+x]=.15f+.25f*h(x,y);
            }
        }
        // Without a relief of its own the first unit of the strength is the one made of the picture
        const float strength=m.relief;
        for (auto& n:r.normal) { n.x*=strength; n.y*=strength; if (n.z<.02f) n.z=.02f; n.normalize_safe(); }
        for (auto& g:r.gloss) g=clampr(g*m.shine,0.f,1.f);
        return r;
    }
    static bool plain(const Matter& m) { return m.relief==(m.bump.empty()?0.f:1.f) && m.shine==1; }
    static std::string own(const std::string& texture) { return texture+"_coe_bump"; }
    static bool compress(const std::vector<u8>& pixels,u32 w,u32 h,DirectX::ScratchImage& out) {
        using namespace DirectX;
        DirectX::Image one{w,h,DXGI_FORMAT_R8G8B8A8_UNORM,size_t(w)*4,size_t(w)*h*4,const_cast<u8*>(pixels.data())};
        ScratchImage chain;
        const bool many=SUCCEEDED(GenerateMipMaps(one,TEX_FILTER_BOX|TEX_FILTER_FORCE_NON_WIC,0,chain));
        return SUCCEEDED(many?Compress(chain.GetImages(),chain.GetImageCount(),chain.GetMetadata(),DXGI_FORMAT_BC3_UNORM,TEX_COMPRESS_PARALLEL|TEX_COMPRESS_UNIFORM,.5f,out):
            Compress(one,DXGI_FORMAT_BC3_UNORM,TEX_COMPRESS_PARALLEL|TEX_COMPRESS_UNIFORM,.5f,out));
    }
    static bool keep(const DirectX::ScratchImage& image,const std::string& texture) {
        const auto file=folder("$game_textures$")/(texture+".dds");
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(),ec);
        DirectX::Blob blob;
        if (FAILED(DirectX::SaveToDDSMemory(image.GetImages(),image.GetImageCount(),image.GetMetadata(),DirectX::DDS_FLAGS_NONE,blob))) return false;
        CMemoryWriter out;
        out.w(blob.GetBufferPointer(),u32(blob.GetBufferSize()));
        return out.save_to(file.string().c_str());
    }
    static bool bake(const std::string& texture,const Matter& m) {
        const auto r=relief(texture,m,2048);
        if (!r.w) return false;
        std::vector<u8> one(size_t(r.w)*r.h*4),two(one.size());
        auto byte=[](float v) { return u8(clampr(v*255.f+.5f,0.f,255.f)); };
        for (size_t i=0;i<r.normal.size();++i) {
            auto* p=&one[i*4];
            p[3]=byte(r.normal[i].x*.5f+.5f); p[2]=byte(r.normal[i].y*.5f+.5f); p[1]=byte(r.normal[i].z*.5f+.5f); p[0]=byte(r.gloss[i]);
        }
        DirectX::ScratchImage first_,second,plain;
        if (!compress(one,r.w,r.h,first_)) return false;
        // The second picture gives back what the compression of the first one lost
        if (FAILED(DirectX::Decompress(*first_.GetImage(0,0,0),DXGI_FORMAT_R8G8B8A8_UNORM,plain))) return false;
        const auto* got=plain.GetImage(0,0,0);
        for (u32 y=0;y<r.h;++y) for (u32 x=0;x<r.w;++x) {
            const size_t i=size_t(y)*r.w+x;
            const u8* g=got->pixels+y*got->rowPitch+x*4;
            auto* p=&two[i*4];
            p[0]=byte(r.normal[i].x*.5f+1-g[3]/255.f); p[1]=byte(r.normal[i].y*.5f+1-g[2]/255.f); p[2]=byte(r.normal[i].z*.5f+1-g[1]/255.f);
            p[3]=byte(r.height[i]);
        }
        return compress(two,r.w,r.h,second) && keep(first_,own(texture)) && keep(second,own(texture)+"#");
    }
    static bool describe(const std::string& texture,const Matter& m,const Matter& was) {
        STextureParams p;
        params(texture,p);
        p.type=p.type==STextureParams::ttTerrain?p.type:STextureParams::ttImage;
        const bool changed=!plain(m);
        if (changed && !bake(texture,m)) return false;
        if (!changed) for (const char* end:{".dds","#.dds"}) { std::error_code ec; std::filesystem::remove(folder("$game_textures$")/(own(texture)+end),ec); }
        const auto bump=changed?own(texture):m.bump;
        if (bump.empty()) p.bump_mode=STextureParams::tbmNone;
        else if (p.bump_mode!=STextureParams::tbmUseParallax) p.bump_mode=STextureParams::tbmUse;
        p.bump_name=bump.c_str();
        p.material=STextureParams::ETMaterial(m.kind);
        p.material_weight=m.weight;
        const bool detail=!m.detail.empty();
        if (!detail || m.detail!=was.detail) { p.flags.set(STextureParams::flDiffuseDetail,detail); p.flags.set(STextureParams::flBumpDetail,detail && Thumbnails::there(_game_textures_,m.detail+"_bump.dds")); }
        p.detail_name=m.detail.c_str();
        p.detail_scale=m.repeat;
        std::error_code ec;
        std::filesystem::create_directories((folder("$game_textures$")/(texture+".thm")).parent_path(),ec);
        Gltf::describe(texture,p);
        return true;
    }
    // The model with other pictures: every piece names its picture and its shader in one small chunk
    static void rename(const u8* from,size_t size,const std::map<Pair,Pair>& names,CMemoryWriter& out,int depth=0) {
        for (size_t at=0;at+8<=size;) {
            u32 id,room;
            memcpy(&id,from+at,4); memcpy(&room,from+at+4,4);
            const auto* body=from+at+8;
            if (room>size-at-8) { out.w(from+at,u32(size-at)); return; }
            if (id==2 && !IsBadStringPtrA(reinterpret_cast<const char*>(body),room)) {
                const std::string texture(reinterpret_cast<const char*>(body),strnlen(reinterpret_cast<const char*>(body),room));
                const auto rest=std::min<size_t>(texture.size()+1,room);
                const std::string shader(reinterpret_cast<const char*>(body)+rest,strnlen(reinterpret_cast<const char*>(body)+rest,room-rest));
                const auto it=names.find({texture,shader});
                const auto& to=it==names.end()?Pair{texture,shader}:it->second;
                out.open_chunk(2); out.w_stringZ(to.first.c_str()); out.w_stringZ(to.second.c_str()); out.close_chunk();
            } else if (id==9 && depth<4) {
                out.open_chunk(9);
                for (size_t c=0;c+8<=room;) {
                    u32 child,length;
                    memcpy(&child,body+c,4); memcpy(&length,body+c+4,4);
                    if (length>room-c-8) { out.w(body+c,u32(room-c)); break; }
                    out.open_chunk(child); rename(body+c+8,length,names,out,depth+1); out.close_chunk();
                    c+=8+size_t(length);
                }
                out.close_chunk();
            } else out.w(from+at,8+room);
            at+=8+size_t(room);
        }
    }
    bool model_(std::string& error) {
        if (now.surfaces==saved.surfaces) return true;
        Bytes bytes;
        if (!Thumbnails::read(_game_meshes_,model+".ogf",bytes)) { error="The model cannot be read"; return false; }
        std::map<Pair,Pair> names;
        for (size_t i=0;i<now.surfaces.size();++i) names[{saved.surfaces[i].texture,saved.surfaces[i].shader}]={now.surfaces[i].texture,now.surfaces[i].shader};
        CMemoryWriter out;
        rename(bytes.data(),bytes.size(),names,out);
        const auto file=folder(_game_meshes_)/(model+".ogf");
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(),ec);
        if (!out.save_to(file.string().c_str())) { error="The model cannot be written"; return false; }
        Json was=Json::array();
        for (auto& s:first.surfaces) was.push_back({s.texture,s.shader});
        store(place("models",model),{{"was",was}});
        return true;
    }

    // Preview -----------------------------------------------------------------------------------------------------------
    struct Skin { Image colour; Relief relief; };
    struct Shot { State state; float turn=0,lift=0,zoom=1,sun=0; int side=0; };
    std::map<std::string,std::pair<Matter,std::shared_ptr<Skin>>> skins; // the thread of the preview only
    std::thread worker;
    std::mutex guard;
    std::condition_variable wake;
    std::unique_ptr<Shot> asked;
    Bytes ready;
    int readySide=0;
    bool leave=false,busy=false;
    IRHISurface* shown=nullptr;
    IRHISurface* old=nullptr;
    Shot view;
    bool stale=true;

    const Skin& skin(const std::string& texture,const Matter& m) {
        auto& s=skins[texture];
        if (s.second && s.first==m) return *s.second;
        auto next=std::make_shared<Skin>();
        next->colour=s.second?s.second->colour:whole(texture,512);
        next->relief=relief(texture,m,512);
        s={m,next};
        return *next;
    }
    static void draw(const std::vector<Thumbnails::Mesh>& meshes,const std::vector<int>& whose,const Shot& shot,const std::function<const Skin&(const std::string&,const Matter&)>& skin,Bytes& out) {
        const int side=shot.side,big=side*2;
        float low[3]{1e9f,1e9f,1e9f},high[3]{-1e9f,-1e9f,-1e9f};
        for (auto& m:meshes) for (size_t i=0;i<m.points.size();i+=8) for (int c=0;c<3;++c) {
            low[c]=std::min(low[c],m.points[i+c]); high[c]=std::max(high[c],m.points[i+c]);
        }
        Fvector eye,right,up;
        eye.set(sinf(shot.turn)*cosf(shot.lift),sinf(shot.lift),cosf(shot.turn)*cosf(shot.lift));
        right.set(-eye.z,0,eye.x); right.normalize_safe();
        up.crossproduct(eye,right);
        if (up.y<0) up.invert();
        const float middle[3]={(low[0]+high[0])*.5f,(low[1]+high[1])*.5f,(low[2]+high[2])*.5f};
        const float wide=sqrtf((high[0]-low[0])*(high[0]-low[0])+(high[1]-low[1])*(high[1]-low[1])+(high[2]-low[2])*(high[2]-low[2]));
        if (!(wide>1e-5f)) return;
        const float k=big*.98f/wide*shot.zoom;
        Fvector sun;
        sun.set(eye.x*.55f+right.x*cosf(shot.sun)*.8f,eye.y*.55f+.65f,eye.z*.55f+right.z*cosf(shot.sun)*.8f); sun.normalize_safe();
        Fvector half_; half_.add(sun,eye); half_.normalize_safe();
        std::vector<float> color(size_t(big)*big*4),depth(size_t(big)*big,-1e9f);
        for (int turn=0;turn<2;++turn) for (size_t n=0;n<meshes.size();++n) { // what is seen through comes last
            const auto& mesh=meshes[n];
            const auto& surface=shot.state.surfaces[whose[n]];
            const auto m=shot.state.matters.find(surface.texture);
            const Matter look=m==shot.state.matters.end()?Matter():m->second;
            const bool clear=surface.shader.find("trans")!=std::string::npos || surface.shader.find("glass")!=std::string::npos || surface.shader.find("window")!=std::string::npos;
            if (clear!=(turn==1)) continue;
            const bool cut=surface.shader.find("aref")!=std::string::npos || surface.shader.find("hair")!=std::string::npos;
            const bool glows=surface.shader.find("selflight")!=std::string::npos;
            const Skin& s=skin(surface.texture,look);
            const float metal=look.kind>=2?.75f:0.f,polish=look.kind==0?.45f:look.kind==1?1.f:1.5f;
            for (size_t f=0;f+2<mesh.faces.size();f+=3) {
                const float* v[3]; float p[3][3];
                for (int i=0;i<3;++i) {
                    v[i]=&mesh.points[size_t(mesh.faces[f+i])*8];
                    const float x=v[i][0]-middle[0],y=v[i][1]-middle[1],z=v[i][2]-middle[2];
                    p[i][0]=(x*right.x+y*right.y+z*right.z)*k+big*.5f;
                    p[i][1]=-(x*up.x+y*up.y+z*up.z)*k+big*.5f;
                    p[i][2]=x*eye.x+y*eye.y+z*eye.z;
                }
                const float area=(p[1][0]-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(p[1][1]-p[0][1]);
                if (fabsf(area)<1e-6f) continue;
                const int x0=std::max(0,int(std::min({p[0][0],p[1][0],p[2][0]}))),x1=std::min(big-1,int(std::max({p[0][0],p[1][0],p[2][0]}))+1);
                const int y0=std::max(0,int(std::min({p[0][1],p[1][1],p[2][1]}))),y1=std::min(big-1,int(std::max({p[0][1],p[1][1],p[2][1]}))+1);
                if (x0>x1 || y0>y1) continue;
                // Where the picture goes to the right and down on this triangle
                Fvector a,b,along,down;
                a.set(v[1][0]-v[0][0],v[1][1]-v[0][1],v[1][2]-v[0][2]); b.set(v[2][0]-v[0][0],v[2][1]-v[0][1],v[2][2]-v[0][2]);
                const float u1=v[1][6]-v[0][6],t1=v[1][7]-v[0][7],u2=v[2][6]-v[0][6],t2=v[2][7]-v[0][7];
                const float turnd=u1*t2-u2*t1,q=fabsf(turnd)>1e-12f?1/turnd:0;
                along.set((a.x*t2-b.x*t1)*q,(a.y*t2-b.y*t1)*q,(a.z*t2-b.z*t1)*q);
                down.set((b.x*u1-a.x*u2)*q,(b.y*u1-a.y*u2)*q,(b.z*u1-a.z*u2)*q);
                along.normalize_safe(); down.normalize_safe();
                for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x) {
                    const float px=x+.5f,py=y+.5f;
                    const float w1=((px-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(py-p[0][1]))/area;
                    const float w2=((p[1][0]-p[0][0])*(py-p[0][1])-(px-p[0][0])*(p[1][1]-p[0][1]))/area;
                    const float w0=1-w1-w2;
                    if (w0<0 || w1<0 || w2<0) continue;
                    const float z=w0*p[0][2]+w1*p[1][2]+w2*p[2][2];
                    auto& before=depth[size_t(y)*big+x];
                    if (z<=before) continue;
                    const float u=w0*v[0][6]+w1*v[1][6]+w2*v[2][6],t=w0*v[0][7]+w1*v[1][7]+w2*v[2][7];
                    float rgb[3]{.55f,.55f,.55f},alpha=1;
                    if (s.colour.w) {
                        const int tx=std::clamp(int((u-floorf(u))*s.colour.w),0,s.colour.w-1),ty=std::clamp(int((t-floorf(t))*s.colour.h),0,s.colour.h-1);
                        const auto* c=&s.colour.rgba[(size_t(ty)*s.colour.w+tx)*4];
                        for (int i=0;i<3;++i) rgb[i]=powf(c[i]/255.f,2.2f);
                        alpha=c[3]/255.f;
                    }
                    if (cut && alpha<.4f) continue;
                    if (clear && alpha<.02f) continue;
                    if (!clear) before=z;
                    Fvector normal;
                    normal.set(w0*v[0][3]+w1*v[1][3]+w2*v[2][3],w0*v[0][4]+w1*v[1][4]+w2*v[2][4],w0*v[0][5]+w1*v[1][5]+w2*v[2][5]);
                    normal.normalize_safe();
                    float gloss=.15f;
                    if (s.relief.w) {
                        const auto& r=s.relief;
                        const u32 tx=std::min(r.w-1,u32((u-floorf(u))*r.w)),ty=std::min(r.h-1,u32((t-floorf(t))*r.h));
                        const auto& d=r.normal[size_t(ty)*r.w+tx];
                        gloss=r.gloss[size_t(ty)*r.w+tx];
                        Fvector bent;
                        bent.set(along.x*d.x+down.x*d.y+normal.x*d.z,along.y*d.x+down.y*d.y+normal.y*d.z,along.z*d.x+down.z*d.y+normal.z*d.z);
                        bent.normalize_safe();
                        normal=bent;
                    }
                    if (normal.dotproduct(eye)<-.2f) normal.invert();
                    const float light=std::max(0.f,normal.dotproduct(sun)),sky=.5f+.5f*normal.y;
                    const float shine=gloss*gloss*polish,sharp=8+gloss*90;
                    const float spot=powf(std::max(0.f,normal.dotproduct(half_)),sharp)*shine*3.f;
                    const float mirror=2*normal.dotproduct(eye)*normal.y-eye.y; // how high the look goes after the surface
                    const float around=(.12f+.55f*clampr(mirror*.5f+.5f,0.f,1.f))*shine*(.35f+.65f*powf(1-std::max(0.f,normal.dotproduct(eye)),3.f)+metal*.5f);
                    auto* to=&color[(size_t(y)*big+x)*4];
                    for (int i=0;i<3;++i) {
                        const float tone=metal*std::min(1.f,rgb[i]*2.2f)+(1-metal);
                        float value=glows?rgb[i]*1.6f:rgb[i]*(1-metal*.45f)*(light*1.9f+.16f+.34f*sky)+(spot+around)*tone;
                        value=powf(clampr(value,0.f,1.f),1/2.2f);
                        to[i]=clear?to[i]*(1-alpha)+value*alpha:value;
                    }
                    to[3]=clear?to[3]+(1-to[3])*alpha:1;
                }
            }
        }
        out.assign(size_t(side)*side*4,0);
        for (int y=0;y<side;++y) for (int x=0;x<side;++x) {
            float sum[4]{};
            for (int j=0;j<2;++j) for (int i=0;i<2;++i) {
                const auto* p=&color[(size_t(y*2+j)*big+x*2+i)*4];
                for (int c=0;c<3;++c) sum[c]+=p[c]*p[3];
                sum[3]+=p[3];
            }
            auto* to=&out[(size_t(y)*side+x)*4];
            for (int c=0;c<3;++c) to[2-c]=u8(clampr(sum[3]>0?sum[c]/sum[3]*255:0.f,0.f,255.f)); // blue first
            to[3]=u8(sum[3]*.25f*255);
        }
    }
    void work() {
        for (;;) {
            std::unique_ptr<Shot> shot;
            {
                std::unique_lock lock(guard);
                wake.wait(lock,[&]{ return leave || asked; });
                if (leave) return;
                shot=std::move(asked);
                busy=true;
            }
            Bytes pixels;
            draw(meshes,whose,*shot,[this](const std::string& t,const Matter& m)->const Skin& { return skin(t,m); },pixels);
            std::lock_guard lock(guard);
            ready=std::move(pixels); readySide=shot->side;
            busy=false;
        }
    }
    void preview(float room) {
        const int side=std::clamp(int(room),160,420);
        if (view.side!=side) { view.side=side; stale=true; }
        if (stale) {
            stale=false;
            view.state=now;
            { std::lock_guard lock(guard); asked=std::make_unique<Shot>(view); }
            if (!worker.joinable()) worker=std::thread([this]{ work(); });
            wake.notify_one();
        }
        Bytes pixels; int size=0;
        { std::lock_guard lock(guard); if (!ready.empty()) { pixels.swap(ready); size=readySide; } }
        if (old) { old->Release(); old=nullptr; }
        if (!pixels.empty()) {
            RHITextureDesc desc(size,size,ERHI_FORMAT::R8G8B8A8_UNORM);
            desc.BindFlags=ERHI_BIND_FLAG::SHADER_RESOURCE;
            RHISubResource part{};
            part.Width=part.Height=size;
            part.TextureFormat=desc.Format;
            part.RowPitch=size*4;
            part.Data=pixels.data();
            old=shown;
            shown=GRHI->CreateTexture2D(desc,part);
        }
        const auto at=ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##model",ImVec2(float(side),float(side)),ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
        auto* draw=ImGui::GetWindowDrawList();
        draw->AddRectFilled(at,ImVec2(at.x+side,at.y+side),tone(IM_COL32(50,52,56,255),IM_COL32(211,213,219,255)),4);
        auto* picture=shown?shown->GetShaderResourceView():nullptr;
        if (picture) draw->AddImage(picture->GetRawSRV(),at,ImVec2(at.x+side,at.y+side));
        const auto& io=ImGui::GetIO();
        if (ImGui::IsItemActive() && (io.MouseDelta.x || io.MouseDelta.y)) {
            if (ImGui::IsMouseDown(1)) view.sun+=io.MouseDelta.x*.015f;
            else { view.turn+=io.MouseDelta.x*.012f; view.lift=clampr(view.lift+io.MouseDelta.y*.012f,-1.5f,1.5f); }
            stale=true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
            if (io.MouseWheel) { view.zoom=clampr(view.zoom*powf(1.15f,io.MouseWheel),.5f,12.f); stale=true; }
            else if (!ImGui::IsItemActive()) ImGui::SetTooltip("Left button turns the model, right button moves the light, wheel comes closer");
        }
    }

    void record(const State& before,int field,bool drag) {
        for (auto& s:now.surfaces) learn(s.texture);
        stale=true;
        undo->edit(owner,1000+field,before,now,[this](const State& s) { now=s; for (auto& x:now.surfaces) learn(x.texture); stale=true; },drag);
    }
    static bool drop(std::string& to) {
        bool done=false;
        if (ImGui::BeginDragDropTarget()) {
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) {
                std::string name=static_cast<const char*>(load->Data);
                if (Thumbnails::there(_game_textures_,name+".dds")) { to=name; done=true; }
            }
            ImGui::EndDragDropTarget();
        }
        return done;
    }
    static bool line(const char* label,std::string& value,bool empty) {
        char text[260];
        strncpy_s(text,value.c_str(),_TRUNCATE);
        ImGui::InputText(label,text,sizeof(text));
        if (ImGui::IsItemDeactivatedAfterEdit() && value!=text && ((empty && !text[0]) || Thumbnails::there(_game_textures_,std::string(text)+".dds"))) { value=text; return true; }
        return drop(value);
    }
public:
    Material(History& h,void* asset,const std::string& name):model(name),undo(&h),owner(asset) {
        for (auto& c:model) c=char(tolower(u8(c)));
        std::string body;
        meshes=Thumbnails::parts(model,body);
        for (auto& m:meshes) {
            const Surface s{m.texture,m.shader};
            auto it=std::find(now.surfaces.begin(),now.surfaces.end(),s);
            if (it==now.surfaces.end()) { now.surfaces.push_back(s); it=now.surfaces.end()-1; }
            whose.push_back(int(it-now.surfaces.begin()));
        }
        saved.surfaces=first.surfaces=now.surfaces;
        if (const auto j=stored(place("models",model));j.contains("was") && j["was"].size()==now.surfaces.size())
            for (size_t i=0;i<now.surfaces.size();++i) first.surfaces[i]={j["was"][i][0].get<std::string>(),j["was"][i][1].get<std::string>()};
        for (auto& s:now.surfaces) learn(s.texture);
        for (auto& s:first.surfaces) learn(s.texture);
        view.turn=.5f; view.lift=.3f;
    }
    ~Material() {
        { std::lock_guard lock(guard); leave=true; }
        wake.notify_all();
        if (worker.joinable()) worker.join();
        if (shown) shown->Release();
        if (old) old->Release();
    }
    bool empty() const { return meshes.empty(); }
    bool dirty() const {
        if (!(now.surfaces==saved.surfaces)) return true;
        for (auto& [name,m]:now.matters) { const auto it=saved.matters.find(name); if (it==saved.matters.end() || !(it->second==m)) return true; }
        return false;
    }
    const State& state() const { return now; }
    const std::string& name() const { return model; }
    bool save(std::string& error) {
        for (auto& [name,m]:now.matters) {
            if (m==saved.matters[name]) continue;
            if (!describe(name,m,first.matters[name])) { error="The relief of "+name+" cannot be written"; return false; }
            if (m==first.matters[name]) { std::error_code ec; std::filesystem::remove(place("textures",name),ec); }
            else store(place("textures",name),{{"was",write(first.matters[name])},{"now",write(m)}});
            saved.matters[name]=m;
            news.push_back(name+"|"+first.matters[name].bump+"|"+(plain(m)?m.bump:own(name))+"|"+std::to_string(m.kind+(m.kind<4?m.weight:0)));
        }
        if (!model_(error)) return false;
        saved.surfaces=now.surfaces;
        Thumbnails::get().forget("m:"+model);
        return true;
    }
    // What the running game must be told of the last save
    std::vector<std::string> news;
    int surface() const { return chosen; }
    // The same for programs
    bool set(int surface,const Json& j,std::string& error) {
        if (surface<0 || surface>=int(now.surfaces.size())) { error="No such surface"; return false; }
        const auto before=now;
        auto& s=now.surfaces[surface];
        for (auto& [key,to]:{std::pair<const char*,std::string*>{"texture",&s.texture},{"shader",&s.shader}}) if (j.contains(key)) *to=j[key].get<std::string>();
        if (!Thumbnails::there(_game_textures_,s.texture+".dds")) { now=before; error="No such picture"; return false; }
        learn(s.texture);
        auto& m=now.matters[s.texture];
        auto all=write(m);
        for (auto& [key,value]:j.items()) if (all.contains(key) && (all[key].is_number()?value.is_number():value.type()==all[key].type())) all[key]=value;
        m=matter(all);
        record(before,surface*16,false);
        return true;
    }
    Json tell() const {
        Json out=Json::array();
        for (auto& s:now.surfaces) { auto j=write(now.matters.at(s.texture)); j["texture"]=s.texture; j["shader"]=s.shader; out.push_back(j); }
        return out;
    }
    void draw() {
        preview(ImGui::GetContentRegionAvail().x);
        ImGui::BeginChild("##surfaces",ImVec2(0,std::min(now.surfaces.size()*46.f+8,190.f)),true);
        for (int i=0;i<int(now.surfaces.size());++i) {
            ImGui::PushID(i);
            const auto& s=now.surfaces[i];
            const auto at=ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##one",i==chosen,0,ImVec2(0,42))) chosen=i;
            const auto before=now;
            if (drop(now.surfaces[i].texture)) { chosen=i; record(before,i*16,false); }
            auto* list=ImGui::GetWindowDrawList();
            if (auto* image=Thumbnails::get().find("t:"+s.texture)) list->AddImage(image,at,ImVec2(at.x+42,at.y+42));
            const auto slash=s.texture.find_last_of('\\');
            list->AddText(ImVec2(at.x+52,at.y+12),ImGui::GetColorU32(ImGuiCol_Text),s.texture.c_str()+(slash==std::string::npos?0:slash+1));
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (chosen>=int(now.surfaces.size())) return;
        const auto before=now;
        auto& s=now.surfaces[chosen];
        const int f=chosen*16;
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x*.6f);
        if (line("Picture",s.texture,false)) record(before,f,false);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A picture can be dragged here out of the library");
        static const std::pair<const char*,const char*> ways[]={{"Solid","models\\model"},{"With holes","models\\model_aref"},{"See-through","models\\transparent"},{"Shines by itself","models\\selflight"}};
        const char* way=s.shader.c_str();
        for (auto& w:ways) if (s.shader==w.second) way=w.first;
        if (ImGui::BeginCombo("Drawn as",way)) {
            for (auto& w:ways) if (ImGui::Selectable(w.first,way==w.first)) { s.shader=w.second; record(before,f+1,false); }
            ImGui::EndCombo();
        }
        learn(s.texture);
        auto& m=now.matters[s.texture];
        ImGui::Separator();
        const bool relief_=ImGui::SliderFloat("Relief",&m.relief,0,4,"%.2f");
        if (relief_) record(before,f+2,true);
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip(m.bump.empty()?"The picture has no relief, it is made out of its light and dark places":"These settings belong to the picture and work for every model with it");
        if (ImGui::SliderFloat("Shine",&m.shine,0,4,"%.2f")) record(before,f+3,true);
        static const char* kinds[]={"Matte","Plain","Polished","Metal"};
        if (ImGui::BeginCombo("Surface",m.kind>=0 && m.kind<4?kinds[m.kind]:"Own")) {
            for (int i=0;i<4;++i) if (ImGui::Selectable(kinds[i],i==m.kind)) { m.kind=i; record(before,f+4,false); }
            ImGui::EndCombo();
        }
        if (line("Relief from",m.bump,true)) record(before,f+5,false);
        if (line("Fine pattern",m.detail,true)) record(before,f+6,false);
        if (!m.detail.empty() && ImGui::DragFloat("Repeats",&m.repeat,.1f,.1f,64,"%.1f")) record(before,f+7,true);
        ImGui::PopItemWidth();
        const bool changed=!(s==first.surfaces[chosen]) || !(m==first.matters[s.texture]);
        ImGui::BeginDisabled(!changed);
        if (ImGui::Button("As it was")) {
            m=first.matters[s.texture];
            s=first.surfaces[chosen];
            record(before,f+8,false);
        }
        ImGui::EndDisabled();
    }
};
}
