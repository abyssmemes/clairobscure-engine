#pragma once
// The big world as a scene. Its ground, houses and trees are the ready pieces that the game itself reads, so nothing is
// exported or built: a region is read when it is asked for, as in World Partition of Unreal or additive scenes of Unity.
// Several regions stand together, and what the author puts on them is an ordinary scene in coordinates of the world.
#include "GammaFactions.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace GammaSDK {
class Regions {
    using Json=nlohmann::json;
    using Bytes=std::vector<u8>;
    struct Point { Fvector p,n; Fvector2 t; };
    struct Piece {
        std::string texture;
        bool holes=false,soft=false;   // soft: leaves and grass, nothing stands on them
        bool shape=false;              // a part of a tree, it is here once and is drawn in many places
        std::vector<Point> points;
        std::vector<u16> faces;
        Fbox box;
        IRenderVisual* visual=nullptr;
    };
public:
    // Everything that grows in a region, one of a kind, as the game has it: with its wind and its picture for the distance
    struct Stand { u32 piece; Fmatrix m; Fvector center; float radius; };
    struct PlantPart { Bytes decl,points,faces; size_t step=0; u32 count=0,corners=0; Fmatrix m; u8 light[40]{}; std::string shader,texture; float box[6]{}; bool holes=false; };
    struct Species {
        std::string id; // the same in every build of the region
        std::string home;
        int count=0;
        float high=0,wide=0,shine=-1;
        bool reed=false;
        std::vector<PlantPart> parts;
        Bytes lod;
        std::string lodShader;
        Fvector base{};
        float box[6]{};
        std::vector<IRenderVisual*> visuals;
        bool tall() const { return high>13; }
    };
private:
    enum State { Away, Wanted, Reading, Making, Here };
    struct Region {
        std::string name;
        Fvector offset{};
        Fbox2 walk{};
        Fvector2 low{},high{}; // of everything solid
        std::atomic<int> state{Away};
        bool land=false,room=false,held=false,broken=false; // held: the author asked for it, it does not go with the camera
        Bytes level,geometry,cut;
        std::vector<Piece> pieces;
        std::vector<Stand> stands;
        size_t made=0;
        size_t triangles=0;
        bool dead=false;
        std::vector<std::unique_ptr<Species>> plants;
        std::atomic<bool> studied{false};
        bool study_=false,seen_=false;
        bool only=false; // it is read for its plants, not to be seen
    };
    std::vector<std::unique_ptr<Region>> list;
    std::string home; // the level of the game that holds the world
    fs::path folder;
    std::thread worker;
    std::mutex guard;
    std::deque<Region*> queue;
    std::condition_variable wake;
    bool leave=false,opened=false,follow=true,front=false,visible=true,looked=false;
    float reach=250;
    std::string note;

    struct Chunk { u32 id; size_t at,size; };
    static u32 u32at(const Bytes& b,size_t p) { u32 v=0; if (p+4<=b.size()) memcpy(&v,&b[p],4); return v; }
    static u16 u16at(const Bytes& b,size_t p) { u16 v=0; if (p+2<=b.size()) memcpy(&v,&b[p],2); return v; }
    static float f32at(const Bytes& b,size_t p) { float v=0; if (p+4<=b.size()) memcpy(&v,&b[p],4); return v; }
    static std::vector<Chunk> chunks(const Bytes& b,size_t from,size_t to) {
        std::vector<Chunk> out;
        while (from+8<=to) { const u32 id=u32at(b,from)&0x7fffffff; const size_t n=u32at(b,from+4); if (from+8+n>to) break; out.push_back({id,from+8,n}); from+=8+n; }
        return out;
    }
    static const Chunk* find(const std::vector<Chunk>& c,u32 id) { for (auto& one:c) if (one.id==id) return &one; return nullptr; }

    static bool read(const fs::path& own,const std::string& inside,Bytes& out) {
        std::ifstream in(own,std::ios::binary|std::ios::ate);
        if (in) { out.resize(size_t(in.tellg())); in.seekg(0); in.read(reinterpret_cast<char*>(out.data()),std::streamsize(out.size())); return bool(in); }
        string_path path;
        FS.update_path(path,"$game_levels$",inside.c_str());
        if (!FS.exist(path)) return false;
        auto* r=FS.r_open(path);
        if (!r) return false;
        const auto* p=static_cast<const u8*>(r->pointer());
        out.assign(p,p+r->length());
        FS.r_close(r);
        return true;
    }
    static void study(Region& r,const Bytes& d,const Bytes& g,const std::vector<Chunk>& vis,const std::vector<std::string>& shaders,
        const std::function<bool(u32,size_t&,size_t&,Bytes&)>& buffer,const std::vector<size_t>& ib) {
        std::map<std::string,std::unique_ptr<Species>> all;
        for (auto& v:vis) {
            const auto c=chunks(d,v.at,v.at+v.size);
            const auto *head=find(c,1),*kids=find(c,10),*lod=find(c,11);
            if (!head || !kids || !lod || d[head->at+1]!=6 || lod->size!=896) continue;
            const u32 n=u32at(d,kids->at);
            if (!n || n>6) continue;
            struct Kid { std::vector<Chunk> c; const Chunk *head,*mesh,*tree; };
            std::vector<Kid> list;
            std::vector<std::string> names;
            for (u32 k=0;k<n;++k) {
                const u32 j=u32at(d,kids->at+4+k*4);
                if (j>=vis.size()) break;
                Kid one{chunks(d,vis[j].at,vis[j].at+vis[j].size)};
                one.head=find(one.c,1); one.mesh=find(one.c,21); one.tree=find(one.c,12);
                if (!one.head || !one.mesh || !one.tree || (d[one.head->at+1]!=7 && d[one.head->at+1]!=11) || one.tree->size<104) break;
                names.push_back(std::to_string(u32at(d,one.mesh->at))+"."+std::to_string(u32at(d,one.mesh->at+4)));
                list.push_back(std::move(one));
            }
            if (list.size()!=n) continue;
            for (auto& one:list) { one.head=find(one.c,1); one.mesh=find(one.c,21); one.tree=find(one.c,12); }
            std::sort(names.begin(),names.end());
            std::string id;
            for (auto& s:names) id+=(id.empty()?"":"-")+s;
            auto& s=all[id];
            if (!s) { s=std::make_unique<Species>(); s->id=id; s->home=r.name; }
            ++s->count;
            const float shine=f32at(d,list[0].tree->at+76);
            if (shine<=s->shine) continue;
            s->shine=shine;
            s->parts.clear();
            for (int k=0;k<6;++k) s->box[k]=f32at(d,head->at+4+k*4);
            s->high=s->box[4]-s->box[1];
            s->wide=std::max(s->box[3]-s->box[0],s->box[5]-s->box[2]);
            s->lod.assign(d.begin()+lod->at,d.begin()+lod->at+896);
            const u16 look=u16at(d,head->at+2);
            s->lodShader=look<shaders.size()?shaders[look]:"";
            if (const auto slash=s->lodShader.find('/');slash!=std::string::npos && s->lodShader.find('\\',slash)==std::string::npos) s->lodShader.insert(slash+1,r.name+"\\");
            int trunk=-1;
            for (auto& one:list) {
                PlantPart p;
                size_t at,step;
                const u32 first=u32at(d,one.mesh->at+4),count=u32at(d,one.mesh->at+8),I=u32at(d,one.mesh->at+12);
                u32 start=u32at(d,one.mesh->at+16),corners=u32at(d,one.mesh->at+20);
                if (const auto* fine=find(one.c,6)) { start+=u32at(d,fine->at+20); corners=u32(u16at(d,fine->at+24))*3; }
                const u16 look2=u16at(d,one.head->at+2);
                if (!buffer(u32at(d,one.mesh->at),at,step,p.decl) || I>=ib.size() || look2>=shaders.size()) continue;
                at+=first*step;
                const size_t from=ib[I]+size_t(start)*2;
                if (at+count*step>g.size() || from+size_t(corners)*2>g.size()) continue;
                p.step=step; p.count=count; p.corners=corners;
                p.points.assign(g.begin()+at,g.begin()+at+count*step);
                p.faces.assign(g.begin()+from,g.begin()+from+size_t(corners)*2);
                memcpy(&p.m,&d[one.tree->at],64);
                memcpy(p.light,&d[one.tree->at+64],40);
                p.shader=shaders[look2];
                const auto slash=p.shader.find('/');
                p.texture=slash==std::string::npos?"":p.shader.substr(slash+1,p.shader.find(',',slash)-slash-1);
                p.holes=p.shader.find("bark")==std::string::npos && p.shader.find("trunk")==std::string::npos;
                for (auto* w:{"kamish","kamysh","osoka"}) s->reed|=p.shader.find(w)!=std::string::npos;
                for (int k=0;k<6;++k) p.box[k]=f32at(d,one.head->at+4+k*4);
                if (!p.holes) trunk=int(s->parts.size());
                s->parts.push_back(std::move(p));
            }
            if (s->parts.empty()) { s->shine=-1; continue; }
            const auto& stem=s->parts[std::max(trunk,0)].m;
            s->base.set(stem.c.x,stem.c.y,stem.c.z);
            for (auto& p:s->parts) s->base.y=std::min(s->base.y,p.m.c.y);
        }
        for (auto& [id,s]:all) if (!s->parts.empty() && s->high>.4f && s->high<52 && s->wide<32) r.plants.push_back(std::move(s));
        std::sort(r.plants.begin(),r.plants.end(),[](auto& a,auto& b) { return a->count!=b->count?a->count>b->count:a->id<b->id; });
        if (r.plants.size()>40) r.plants.resize(40);
        r.studied=true;
    }
    // In the thread: geometry of a built level into pieces of 64 metres with one picture
    void parse(Region& r) {
        const auto& d=r.level;
        const auto& g=r.geometry;
        const auto top=chunks(d,0,d.size()),geo=chunks(g,0,g.size());
        const auto* names=find(top,2);
        const auto* visuals=find(top,3);
        if (!names || !visuals) { r.broken=true; return; }
        std::vector<std::string> shaders;
        { size_t p=names->at+4; const size_t end=names->at+names->size; for (u32 i=u32at(d,names->at);i-- && p<end;) { std::string s; while (p<end && d[p]) s+=char(d[p++]); ++p; for (auto& c:s) if (c>='A' && c<='Z') c+=32; shaders.push_back(s); } }
        struct Buffer { size_t at,step,from,to; int normal=-1,map=-1,tangent=-1,binormal=-1; };
        std::vector<Buffer> vb;
        std::vector<size_t> ib;
        static const int sizes[]={4,8,12,16,4,4,4,8,4,4,8,4,8,4,4,4,8,0};
        for (auto& c:geo) {
            size_t p=c.at+4;
            if (c.id==9) for (u32 n=u32at(g,c.at);n--;) {
                Buffer b{};
                b.from=p;
                while (p+8<=g.size() && u16at(g,p)!=255) {
                    const int off=u16at(g,p+2),type=g[p+4],use=g[p+6],index=g[p+7];
                    if (use==3) b.normal=off; else if (use==5 && !index) b.map=off; else if (use==6) b.tangent=off; else if (use==7) b.binormal=off;
                    b.step=std::max(b.step,size_t(off+sizes[std::min(type,17)]));
                    p+=8;
                }
                p+=8;
                b.to=p;
                const u32 count=u32at(g,p);
                b.at=p+4;
                p+=4+count*b.step;
                vb.push_back(b);
            }
            if (c.id==10) for (u32 n=u32at(g,c.at);n--;) { ib.push_back(p+4); p+=4+size_t(u32at(g,p))*2; }
        }
        if (!r.studied) study(r,d,g,chunks(d,visuals->at,visuals->at+visuals->size),shaders,[&](u32 v,size_t& at,size_t& step,Bytes& decl) { if (v>=vb.size()) return false; at=vb[v].at; step=vb[v].step; decl.assign(g.begin()+vb[v].from,g.begin()+vb[v].to); return true; },ib);
        if (r.only) { Bytes().swap(r.level); Bytes().swap(r.geometry); Bytes().swap(r.cut); return; }
        const u32 cuts=r.cut.size()>8?u32at(r.cut,0):0;
        std::map<std::tuple<int,int,std::string>,int> open; // the piece that still has room
        u32 own=0;
        std::vector<int> known;
        for (auto& v:chunks(d,visuals->at,visuals->at+visuals->size)) {
            if (r.dead || leave) return;
            const u32 index=v.id;
            ++own;
            if (index<cuts && r.cut[8+(index>>3)]>>(index&7)&1) continue;
            const auto c=chunks(d,v.at,v.at+v.size);
            const auto *head=find(c,1),*mesh=find(c,21);
            if (!head || !mesh) continue;
            const u8 type=d[head->at+1];
            const u16 look=u16at(d,head->at+2);
            if (type==1 || type==6 || look>=shaders.size()) continue;
            const auto& full=shaders[look];
            const auto slash=full.find('/');
            if (slash==std::string::npos) continue;
            const auto shader=full.substr(0,slash);
            const auto texture=full.substr(slash+1,full.find(',',slash)-slash-1);
            if (texture.find("nosun")!=std::string::npos || texture.find("level_lods")!=std::string::npos || shader.find("lightplanes")!=std::string::npos || shader.find("shadow")!=std::string::npos) continue;
            const bool tree=type==7 || type==11;
            const bool soft=tree && (shader.find("leaf")!=std::string::npos || shader.find("flora")!=std::string::npos);
            const bool holes=soft || shader.find("aref")!=std::string::npos || shader.find("leaf")!=std::string::npos || shader.find("trans")!=std::string::npos;
            Fmatrix m=Fidentity;
            if (tree) if (const auto* t=find(c,12)) memcpy(&m,&d[t->at],64);
            const u32 V=u32at(d,mesh->at),first=u32at(d,mesh->at+4),count=u32at(d,mesh->at+8),I=u32at(d,mesh->at+12);
            u32 start=u32at(d,mesh->at+16),faces=u32at(d,mesh->at+20);
            if (const auto* lod=find(c,6)) { start+=u32at(d,lod->at+20); faces=u32(u16at(d,lod->at+24))*3; }
            if (V>=vb.size() || I>=ib.size() || !count || count>65000) continue;
            const auto& b=vb[V];
            if (b.at+size_t(first+count)*b.step>g.size() || ib[I]+size_t(start+faces)*2>g.size() || b.map<0 || b.normal<0) continue;
            const float mx=(f32at(d,head->at+4)+f32at(d,head->at+16))*.5f+r.offset.x,mz=(f32at(d,head->at+12)+f32at(d,head->at+24))*.5f+r.offset.z;
            const auto key=tree?std::make_tuple(int(V),int(first),texture+"|"+std::to_string(start)):std::make_tuple(int(floorf(mx/64)),int(floorf(mz/64)),texture+(holes?"|1":"|0")+(soft?"1":"0"));
            if (tree) {
                Stand s;
                s.m=m;
                s.m.c.add(r.offset);
                s.center.set(mx,(f32at(d,head->at+8)+f32at(d,head->at+20))*.5f+r.offset.y,mz);
                s.radius=sqrtf(_sqr(f32at(d,head->at+16)-f32at(d,head->at+4))+_sqr(f32at(d,head->at+20)-f32at(d,head->at+8))+_sqr(f32at(d,head->at+24)-f32at(d,head->at+12)))*.5f;
                const auto same=open.find(key);
                s.piece=u32(same==open.end()?r.pieces.size():same->second);
                r.stands.push_back(s);
                r.triangles+=faces/3;
                if (same!=open.end()) continue;
            }
            auto at=open.find(key);
            if (at==open.end() || !tree && r.pieces[at->second].points.size()+count>65000) {
                Piece one;
                one.texture=texture; one.holes=holes; one.soft=soft; one.shape=tree;
                one.box.invalidate();
                r.pieces.push_back(std::move(one));
                open[key]=int(r.pieces.size())-1;
                at=open.find(key);
            }
            auto& piece=r.pieces[at->second];
            known.assign(count,-1);
            for (u32 k=0;k+2<faces;k+=3) {
                u16 t[3];
                memcpy(t,&g[ib[I]+size_t(start+k)*2],6);
                if (t[0]>=count || t[1]>=count || t[2]>=count) continue;
                for (u16 corner:t) {
                    if (known[corner]<0) {
                        const size_t q=b.at+size_t(first+corner)*b.step;
                        Point o;
                        memcpy(&o.p,&g[q],12);
                        o.n.set(g[q+b.normal+2]/127.5f-1,g[q+b.normal+1]/127.5f-1,g[q+b.normal]/127.5f-1);
                        s16 uv[2];
                        memcpy(uv,&g[q+b.map],4);
                        if (tree) o.t.set(uv[0]/2048.f,uv[1]/2048.f);
                        else o.t.set((uv[0]+(b.tangent>=0?g[q+b.tangent+3]/255.f:0))/1024.f,(uv[1]+(b.binormal>=0?g[q+b.binormal+3]/255.f:0))/1024.f);
                        if (!tree) o.p.add(r.offset);
                        piece.box.modify(o.p);
                        known[corner]=int(piece.points.size());
                        piece.points.push_back(o);
                    }
                    piece.faces.push_back(u16(known[corner]));
                }
                if (!tree) ++r.triangles;
            }
        }
        Bytes().swap(r.level); Bytes().swap(r.geometry); Bytes().swap(r.cut);
    }
    void work() {
        for (;;) {
            Region* r;
            {
                std::unique_lock<std::mutex> lock(guard);
                wake.wait(lock,[&] { return leave || !queue.empty(); });
                if (leave) return;
                r=queue.front();
                queue.pop_front();
            }
            parse(*r);
            r->state=Making;
        }
    }
    // The picture of the ground lies in the folder of its location, the land around takes it from there too
    static void ground(std::string& texture) {
        static std::map<std::string,std::string> known;
        auto it=known.find(texture);
        if (it==known.end()) {
            it=known.emplace(texture,texture).first;
            if (!Thumbnails::there(_game_textures_,texture+".dds")) for (auto& r:get().list)
                if (!r->land && Thumbnails::there(_game_levels_,r->name+"\\"+texture+".dds")) { it->second=r->name+"\\"+texture; break; }
        }
        texture=it->second;
    }
    // Mods take a part of a tree away with a picture of a few empty points
    static bool nothing(const std::string& texture) {
        static std::map<std::string,bool> known;
        const auto it=known.find(texture);
        if (it!=known.end()) return it->second;
        Bytes b;
        return known[texture]=Thumbnails::read(_game_textures_,texture+".dds",b) && b.size()<3000;
    }
    static void make(Region& r,Piece& p,size_t number) {
        ground(p.texture);
        if (p.shape && nothing(p.texture)) return;
        CMemoryWriter out;
        out.open_chunk(1);
        out.w_u8(4); out.w_u8(0); out.w_u16(0);
        out.w_fvector3(p.box.min); out.w_fvector3(p.box.max);
        Fvector center;
        float radius;
        p.box.getsphere(center,radius);
        out.w_fvector3(center); out.w_float(radius);
        out.close_chunk();
        out.open_chunk(2);
        out.w_stringZ(p.texture.c_str());
        out.w_stringZ(p.holes?"def_shaders\\def_aref":"default");
        out.close_chunk();
        out.open_chunk(3);
        out.w_u32(0x112); out.w_u32(u32(p.points.size()));
        out.w(p.points.data(),u32(p.points.size()*sizeof(Point)));
        out.close_chunk();
        out.open_chunk(4);
        out.w_u32(u32(p.faces.size()));
        out.w(p.faces.data(),u32(p.faces.size()*2));
        out.close_chunk();
        IReader in(out.pointer(),out.size());
        p.visual=RImplementation.model_Create(("clair\\world\\"+r.name+"_"+std::to_string(number)).c_str(),&in);
    }
    void take(Region& r) {
        for (auto& p:r.pieces) if (p.visual) RImplementation.model_Delete(p.visual,true);
        std::vector<Piece>().swap(r.pieces);
        std::vector<Stand>().swap(r.stands);
        r.made=0; r.triangles=0; r.seen_=false;
        r.state=Away;
    }
    void ask(Region& r) { r.seen_=true; if (r.state==Away && !r.broken) r.state=Wanted; }
    void load() {
        opened=true;
        const auto* root=worldFolder();
        if (!root) return;
        folder=(fs::path(root)/".."/"gamedata"/"levels").lexically_normal();
        std::error_code ec;
        for (auto& one:fs::directory_iterator(folder,ec)) if (fs::exists(one.path()/"world.ltx",ec)) { home=one.path().filename().string(); break; }
        if (home.empty()) return;
        // The file lies outside of the folders of the project, the file system does not know it
        std::ifstream in(folder/home/"world.ltx",std::ios::binary);
        std::string text(std::istreambuf_iterator<char>(in),{});
        IReader reader(text.data(),text.size());
        CInifile ini(&reader);
        for (const auto& section:ini.sections()) {
            const char* s=section.Name.c_str();
            auto r=std::make_unique<Region>();
            r->name=s;
            r->land=!strncmp(s,"land_",5);
            r->room=!!ini.line_exist(s,"above");
            r->offset=ini.r_fvector3(s,"offset");
            const auto walk=ini.r_fvector4(s,"walk");
            r->walk.min.set(walk.x+r->offset.x,walk.y+r->offset.z);
            r->walk.max.set(walk.z+r->offset.x,walk.w+r->offset.z);
            list.push_back(std::move(r));
        }
        worker=std::thread([this] { work(); });
    }
    static float distance(const Region& r,const Fvector& p) {
        const float x=std::max({r.walk.min.x-p.x,p.x-r.walk.max.x,0.f}),z=std::max({r.walk.min.y-p.z,p.z-r.walk.max.y,0.f});
        return sqrtf(x*x+z*z);
    }
public:
    void step() {
        if (static bool lit=false;!lit && scene() && g_pGamePersistent && g_pGamePersistent->pEnvironment) {
            // Without weather the scene shows bare pictures. A clear noon is the beginning, the author chooses another one in the menu
            lit=true;
            auto& weather=g_pGamePersistent->Environment();
            const std::string* best=nullptr;
            static std::string name;
            for (auto& c:weather.WeatherCycles) if (strstr(c.first.c_str(),"clear") && (!best || name.size()>c.first.size())) { name=c.first.c_str(); best=&name; }
            if (best && !psDeviceFlags.is(rsEnvironment)) { weather.SetGameTime(12.f*3600,1); weather.SetWeather(name.c_str(),true); psDeviceFlags.set(rsEnvironment,true); }
        }
        const auto eye=UI->CurrentView().m_Camera.GetPosition();
        if (follow && scene()) for (auto& r:list) if (!r->room) {
            const float d=distance(*r,eye);
            if (d<reach) ask(*r);
            else if (!r->held && d>reach+200 && r->state==Here) take(*r);
        }
        // One is read at a time, the nearest first: a file of the archives is unpacked here, in the main thread
        const bool busy=std::any_of(list.begin(),list.end(),[](auto& r) { return r->state==Reading; });
        Region* next=nullptr;
        if (!busy) for (auto& r:list) if (r->state==Wanted && (!next || distance(*r,eye)<distance(*next,eye))) next=r.get();
        if (next) {
            auto& r=*next;
            const auto own=folder/r.name;
            if (!read(own/"level",r.name+"\\level",r.level) || !read(own/"level.geom",r.name+"\\level.geom",r.geometry)) { r.broken=true; r.state=Away; note=r.name+" is not in this profile"; return; }
            std::ifstream cut(folder/home/(r.name+".cut"),std::ios::binary);
            if (cut) r.cut.assign(std::istreambuf_iterator<char>(cut),{});
            r.state=Reading;
            r.only=r.study_ && !r.seen_;
            { std::lock_guard<std::mutex> lock(guard); queue.push_back(&r); }
            wake.notify_one();
        }
        const auto from=GetTickCount64();
        for (auto& r:list) if (r->state==Making) {
            while (r->made<r->pieces.size() && GetTickCount64()-from<20) { if (!r->pieces[r->made].faces.empty()) make(*r,r->pieces[r->made],r->made); ++r->made; }
            UI->RedrawScene();
            if (r->only) { r->only=false; r->state=Away; if (r->seen_) ask(*r); break; }
            if (r->made==r->pieces.size()) { r->state=Here; Msg("GRE region: %s, %d pieces, %d triangles",r->name.c_str(),int(r->pieces.size()),int(r->triangles)); }
            break;
        }
    }
private:
    // Is the scene of the world the one that is open
    static bool scene() { return Project::get().world() && !LTools->m_LastFileName.empty(); }
    static ImU32 paint(const Region& r) {
        const int s=r.state;
        return s==Here?ink(IM_COL32(86,160,110,255)):s!=Away?ink(IM_COL32(196,150,64,255)):r.broken?ink(IM_COL32(150,70,66,255)):r.land?ImGui::GetColorU32(ImGuiCol_FrameBg):ImGui::GetColorU32(ImGuiCol_FrameBgHovered);
    }
    void map(ImVec2 size) {
        Fvector2 low={1e9f,1e9f},high={-1e9f,-1e9f};
        for (auto& r:list) if (!r->room) { low.min(r->walk.min); high.max(r->walk.max); }
        // North is to the left: the world is twice longer than wide, and the panel is wide
        const float k=std::min(size.x/(high.y-low.y),size.y/(high.x-low.x));
        const auto at=ImGui::GetCursorScreenPos();
        auto place=[&](float x,float z) { return ImVec2(at.x+(high.y-z)*k,at.y+(high.x-x)*k); };
        ImGui::InvisibleButton("##map",ImVec2((high.y-low.y)*k,(high.x-low.x)*k),ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight);
        const bool over=ImGui::IsItemHovered();
        const auto mouse=ImGui::GetMousePos();
        const float x=high.x-(mouse.y-at.y)/k,z=high.y-(mouse.x-at.x)/k;
        auto* draw=ImGui::GetWindowDrawList();
        Region* under=nullptr;
        for (int land=1;land>=0;--land) for (auto& r:list) if (!r->room && r->land==bool(land)) {
            const auto a=place(r->walk.max.x,r->walk.max.y),b=place(r->walk.min.x,r->walk.min.y);
            auto color=paint(*r);
            draw->AddRectFilled(a,b,(color&0xffffff)|(land?0xa0000000:0xe0000000),2);
            draw->AddRect(a,b,ImGui::GetColorU32(ImGuiCol_Border),2);
            if (over && x>r->walk.min.x && x<r->walk.max.x && z>r->walk.min.y && z<r->walk.max.y) under=r.get();
        }
        for (auto& r:list) if (!r->room && !r->land) {
            const auto a=place(r->walk.max.x,r->walk.max.y),b=place(r->walk.min.x,r->walk.min.y);
            draw->PushClipRect(a,b,true);
            draw->AddText(ImVec2(a.x+3,a.y+2),ImGui::GetColorU32(ImGuiCol_Text),r->name.c_str());
            draw->PopClipRect();
        }
        const auto eye=UI->CurrentView().m_Camera.GetPosition(),along=UI->CurrentView().m_Camera.GetDirection();
        const auto e=place(eye.x,eye.z),f=place(eye.x+along.x*160,eye.z+along.z*160);
        draw->AddCircleFilled(e,5,ink(IM_COL32(255,206,96,255)));
        draw->AddLine(e,f,ink(IM_COL32(255,206,96,255)),2);
        if (under) {
            draw->AddRect(place(under->walk.max.x,under->walk.max.y),place(under->walk.min.x,under->walk.min.y),ImGui::GetColorU32(ImGuiCol_Text),2,0,2);
            if (!ImGui::IsPopupOpen("##region")) ImGui::SetTooltip("%s",under->name.c_str());
            if (ImGui::IsMouseDoubleClicked(0)) go(x,z);
            else if (ImGui::IsMouseReleased(0) && !ImGui::IsMouseDragging(0)) toggle(*under);
        }
    }
    void toggle(Region& r) { if (r.state==Away) { r.held=true; ask(r); } else if (r.state==Here) { r.held=false; if (!follow || distance(r,UI->CurrentView().m_Camera.GetPosition())>=reach) take(r); } }
    void go(float x,float z) {
        // Onto the ground when it is here, else above everything
        Fvector p,n,from={x,400,z};
        auto& camera=UI->CurrentView().m_Camera;
        Fvector turn=camera.GetHPB();
        const bool found=hit(from,Fvector().set(0,-1,0),p,n);
        turn.y=-.35f; turn.z=0;
        camera.Set(turn,Fvector().set(x,found?p.y+12:60,z));
        looked=found;
        UI->RedrawScene();
    }
public:
    static Regions& get() { static Regions one; return one; }
    ~Regions() { { std::lock_guard<std::mutex> lock(guard); leave=true; } wake.notify_all(); if (worker.joinable()) worker.join(); }
    const std::string& level() { if (!opened) load(); return home; }
    // Plants of a region, null while it is being read
    const std::vector<std::unique_ptr<Species>>* plants(const std::string& name,bool& broken) {
        if (!opened) load();
        for (auto& r:list) if (r->name==name) {
            if (r->studied) return &r->plants;
            broken=r->broken;
            r->study_=true;
            if (r->state==Away && !r->broken) r->state=Wanted;
            return nullptr;
        }
        broken=true;
        return nullptr;
    }
    std::vector<std::string> names(bool land=false) { if (!opened) load(); std::vector<std::string> out; for (auto& r:list) if (!r->room && r->land==land) out.push_back(r->name); return out; }
    fs::path levels() { if (!opened) load(); return folder; }
    // What is on the scene comes from the disk once more
    void again() { for (auto& r:list) if (r->state==Here) { take(*r); ask(*r); } UI->RedrawScene(); }
    void fly(float x,float z) { if (!opened) load(); go(x,z); }
    bool arrived() const { return looked; }
    static IRenderVisual* still(const std::string& name,const std::string& texture,bool holes,const std::vector<Fvector>& p,const std::vector<Fvector>& n,const std::vector<Fvector2>& t,const std::vector<u16>& faces) {
        Region r;
        r.name=name;
        Piece one;
        one.texture=texture; one.holes=holes; one.faces=faces;
        one.shape=true;
        one.box.invalidate();
        for (size_t i=0;i<p.size();++i) { one.points.push_back({p[i],n[i],t[i]}); one.box.modify(p[i]); }
        make(r,one,0);
        return one.visual;
    }
    void render(int priority,bool strict) {
        if (!visible || priority>1) return;
        CFrustum view;
        view.CreateFromMatrix(EDevice->mFullTransform,FRUSTUM_P_LRTB|FRUSTUM_P_FAR);
        for (auto& r:list) if (r->state==Here || r->state==Making) for (auto& p:r->pieces) {
            if (!p.visual || p.shape) continue;
            u32 mask=0xff;
            if (view.testAABB(&p.box.min.x,mask)==fcvNone) continue;
            RImplementation.model_Render(p.visual,Fidentity,priority,strict,1.f);
        }
        // Trees one sort after another, the small ones far away are not seen anyway
        const auto eye=EDevice->vCameraPosition;
        for (auto& r:list) if (r->state==Here) for (auto& s:r->stands) {
            auto* v=r->pieces[s.piece].visual;
            if (!v || s.center.distance_to_sqr(eye)>_sqr(s.radius*70)) continue;
            u32 mask=0xff;
            if (view.testSphere(s.center,s.radius,mask)==fcvNone) continue;
            RImplementation.model_Render(v,s.m,priority,strict,1.f);
        }
    }
    bool hit(const Fvector& from,const Fvector& along,Fvector& place,Fvector& normal,bool everything=false) const {
        float best=1e9f;
        for (auto& r:list) if (r->state==Here || r->state==Making) for (auto& p:r->pieces) {
            if (p.shape || p.soft && !everything) continue;
            Fbox box=p.box;
            box.grow(.01f);
            Fvector at;
            if (!box.contains(from) && (!box.Pick2(from,along,at) || at.distance_to(from)>best)) continue;
            for (size_t k=0;k+2<p.faces.size();k+=3) {
                const auto &a=p.points[p.faces[k]].p,&b=p.points[p.faces[k+1]].p,&c=p.points[p.faces[k+2]].p;
                Fvector u,v,h,s,q;
                u.sub(b,a); v.sub(c,a);
                h.crossproduct(along,v);
                const float det=u.dotproduct(h);
                if (fabsf(det)<1e-9f) continue;
                s.sub(from,a);
                const float x=s.dotproduct(h)/det;
                if (x<0 || x>1) continue;
                q.crossproduct(s,u);
                const float y=along.dotproduct(q)/det;
                if (y<0 || x+y>1) continue;
                const float t=v.dotproduct(q)/det;
                if (t<=1e-3f || t>=best) continue;
                best=t;
                normal.crossproduct(u,v);
                normal.normalize_safe();
                if (normal.dotproduct(along)>0) normal.invert();
            }
        }
        if (best>=1e9f) return false;
        place.mad(from,along,best);
        return true;
    }
    void draw() {
        if (!Project::get().world()) return;
        if (!opened) load();
        step();
        if (auto* beside=ImGui::FindWindowByName("Library")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Regions")) {
            if (home.empty()) ImGui::TextDisabled("The whole world is not prepared");
            else {
                ImGui::Checkbox("Around the camera",&follow);
                ImGui::SameLine(); ImGui::SetNextItemWidth(140); ImGui::SliderFloat("##reach",&reach,50,1200,"%.0f m");
                ImGui::SameLine(); if (ImGui::Checkbox("Shown",&visible)) UI->RedrawScene();
                ImGui::SameLine(); if (ImGui::Button("Take all away")) { follow=false; for (auto& r:list) { r->held=false; if (r->state==Here) take(*r); else if (r->state==Wanted) r->state=Away; } UI->RedrawScene(); }
                ImGui::SameLine();
                if (!note.empty()) ImGui::TextUnformatted(note.c_str());
                else ImGui::TextDisabled("A click brings a region or takes it away, a double click flies there");
                auto size=ImGui::GetContentRegionAvail();
                size.y-=2;
                if (size.x>60 && size.y>40) map(size);
            }
        }
        ImGui::End();
    }
    // {} all; {"load":[names]} {"unload":[names]} {"around":true|false,"reach":m} {"go":[x,z]}
    Bridge::Task serve(const Json& a) {
        if (!Project::get().world()) return [](Json&,std::string& error) { error="This project does not stand on the big world"; return true; };
        if (!opened) load();
        if (a.value("show",Json(false))==Json(true)) front=true;
        auto each=[&](const char* key,const std::function<void(Region&)>& f) { if (a.contains(key) && a[key].is_array()) for (auto& n:a[key]) for (auto& r:list) if (n.is_string() && r->name==n.get<std::string>()) f(*r); };
        if (a.contains("around") && a["around"].is_boolean()) follow=a["around"].get<bool>();
        if (a.contains("reach") && a["reach"].is_number()) reach=std::clamp(a["reach"].get<float>(),50.f,1200.f);
        each("load",[this](Region& r) { r.held=true; ask(r); });
        each("unload",[this](Region& r) { r.held=false; if (r.state==Here) take(r); });
        const bool flies=a.contains("go") && a["go"].is_array() && a["go"].size()==2 && a["go"][0].is_number() && a["go"][1].is_number();
        const float x=flies?a["go"][0].get<float>():0,z=flies?a["go"][1].get<float>():0;
        if (flies) go(x,z);
        return [this,flies,x,z,until=GetTickCount64()+60000,frames=0](Json& reply,std::string&) mutable {
            if (++frames<3) return false;
            const bool busy=std::any_of(list.begin(),list.end(),[](auto& r) { return r->state!=Away && r->state!=Here; });
            if (busy && GetTickCount64()<until) return false;
            if (flies && !looked) go(x,z);
            reply={{"level",home},{"regions",Json::array()}};
            for (auto& r:list) if (!r->room) reply["regions"].push_back({{"name",r->name},{"here",r->state==Here},{"walk",{r->walk.min.x,r->walk.min.y,r->walk.max.x,r->walk.max.y}},{"triangles",r->triangles}});
            return true;
        };
    }
};
inline Bridge::Task Bridge::regionsTask(const Json& args) { return Regions::get().serve(args); }
inline const bool regionsPanel=[] {
    drawPanels.push_back([] { Regions::get().draw(); });
    drawWorld=[](int priority,bool strict) { Regions::get().render(priority,strict); };
    pickWorld=[](const Fvector& from,const Fvector& along,Fvector& place,Fvector& normal) { return Regions::get().hit(from,along,place,normal); };
    worldLevel=[] { return Regions::get().level(); };
    return true;
}();
}
