#pragma once
// Brushes of nature for the big world. A biome is what grows in one of its regions: its trees, bushes and reeds in their
// real shares, with their own wind. Plants are not objects of the scene but a layer of its own, as foliage of Unreal:
// thousands of them cost little. For the game the layer becomes one more region, made in a moment before the start.
#include "GammaWorld.h"

namespace GammaSDK {
class Nature {
    using Json=nlohmann::json;
    using Species=Regions::Species;
    struct Plant { std::string home,id; Fvector p; float turn=0,size=1; };
    struct Kind { const Species* s=nullptr; };
    std::vector<Plant> all;
    bool known=false,fresh=false,paint=false,front=false,stroke=false;
    std::string biome,before,note;
    std::set<std::string> off; // sorts that the author does not want
    float radius=12,trees=2.5f,bushes=5,reeds=0,smallest=.8f,largest=1.2f,spread=2.2f;
    Fvector last{};
    u32 seed=u32(GetTickCount());

    float chance() { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return float(seed%100000)/100000.f; }
    static fs::path file() { return fs::current_path()/"rawdata"/"levels"/"world"/"nature.txt"; }
    static fs::path output() { return fs::current_path()/"gamedata"/"levels"; }
    const Species* find(const std::string& home,const std::string& id,bool* waits=nullptr) const {
        bool broken=false;
        const auto* list=Regions::get().plants(home,broken);
        if (waits) *waits=!list && !broken;
        if (list) for (auto& s:*list) if (s->id==id) return s.get();
        return nullptr;
    }
    std::string pack() const {
        std::ostringstream out;
        out.setf(std::ios::fixed);
        out.precision(3);
        for (auto& p:all) out<<p.home<<' '<<p.id<<' '<<p.p.x<<' '<<p.p.y<<' '<<p.p.z<<' '<<p.turn<<' '<<p.size<<'\n';
        return out.str();
    }
    void unpack(const std::string& text) {
        all.clear();
        std::istringstream in(text);
        for (std::string line;std::getline(in,line);) { std::istringstream l(line); Plant p; if (l>>p.home>>p.id>>p.p.x>>p.p.y>>p.p.z>>p.turn>>p.size) all.push_back(p); }
        fresh=true;
        UI->RedrawScene();
    }
    void write() const {
        std::error_code ec;
        fs::create_directories(file().parent_path(),ec);
        std::ofstream(file(),std::ios::binary|std::ios::trunc)<<pack();
    }
    void read() { known=true; std::ifstream in(file(),std::ios::binary); if (in) unpack(std::string(std::istreambuf_iterator<char>(in),{})); biome="l01_escape"; }
    void finish() {
        const auto now=pack();
        if (now==before) return;
        history.edit(this,0,before,now,[this](const std::string& t) { unpack(t); write(); },false,History::Kind::Property);
        write();
        fresh=true;
    }
    // Points of a part in metres from the root of the plant
    static void points(const Species& s,const Regions::PlantPart& part,std::vector<Fvector>& p,std::vector<Fvector>& n,std::vector<Fvector2>& t,std::vector<u16>& f) {
        int normal=12,map=24;
        for (size_t e=0;e+8<=part.decl.size();e+=8) { u16 off; memcpy(&off,&part.decl[e+2],2); if (part.decl[e+6]==3) normal=off; else if (part.decl[e+6]==5 && !part.decl[e+7]) map=off; if (part.decl[e]==255) break; }
        p.resize(part.count); n.resize(part.count); t.resize(part.count);
        for (u32 i=0;i<part.count;++i) {
            const auto* q=&part.points[i*part.step];
            memcpy(&p[i],q,12);
            part.m.transform_tiny(p[i]);
            p[i].sub(s.base);
            n[i].set(q[normal+2]/127.5f-1,q[normal+1]/127.5f-1,q[normal]/127.5f-1);
            part.m.transform_dir(n[i]);
            n[i].normalize_safe();
            s16 uv[2];
            memcpy(uv,q+map,4);
            t[i].set(uv[0]/2048.f,uv[1]/2048.f);
        }
        f.resize(part.corners);
        memcpy(f.data(),part.faces.data(),f.size()*2);
    }
    static std::string title(const Species& s) { char b[64]; snprintf(b,sizeof(b),"%s, %.0f m",s.reed?"Reeds":s.high>4.5f?"Tree":"Bush",std::max(1.f,s.high)); return b; }
    static void prepare(Species& s) {
        if (!s.visuals.empty()) return;
        CMemoryWriter picture;
        picture.open_chunk(9);
        for (size_t i=0;i<s.parts.size();++i) {
            std::vector<Fvector> p,n;
            std::vector<Fvector2> t;
            std::vector<u16> f;
            points(s,s.parts[i],p,n,t,f);
            s.visuals.push_back(Regions::still(s.home+"_"+s.id+"_"+std::to_string(i),s.parts[i].texture,s.parts[i].holes,p,n,t,f));
            picture.open_chunk(u32(i));
            picture.open_chunk(2); picture.w_stringZ(s.parts[i].texture.c_str()); picture.w_stringZ(s.parts[i].holes?"def_shaders\\def_aref":"default"); picture.close_chunk();
            picture.open_chunk(3); picture.w_u32(0x112); picture.w_u32(u32(p.size())); for (size_t k=0;k<p.size();++k) { picture.w_fvector3(p[k]); picture.w_fvector3(n[k]); picture.w_fvector2(t[k]); } picture.close_chunk();
            picture.open_chunk(4); picture.w_u32(u32(f.size())); picture.w(f.data(),u32(f.size()*2)); picture.close_chunk();
            picture.close_chunk();
        }
        picture.close_chunk();
        const auto* b=static_cast<const u8*>(picture.pointer());
        Thumbnails::given[name(s)+".ogf"].assign(b,b+picture.size());
    }
    static std::string name(const Species& s) { return "clair_plant\\"+s.home+"_"+s.id; }
    static Fmatrix stand(const Plant& p) {
        const float c=cosf(p.turn)*p.size,s=sinf(p.turn)*p.size;
        Fmatrix m=Fidentity;
        m.i.set(c,0,-s); m.j.set(0,p.size,0); m.k.set(s,0,c); m.c.set(p.p);
        return m;
    }
    // Which sort grows here: the same ones stand together, with strangers between them
    const Species* choose(const std::vector<const Species*>& from,float x,float z) {
        if (from.empty()) return nullptr;
        float sum=0;
        for (auto* s:from) sum+=sqrtf(float(s->count));
        const float patch=.5f+.5f*sinf(x/31+sinf(z/47)*2)*cosf(z/37+sinf(x/53)*2);
        float t=(chance()<.6f?patch:chance())*sum*.9999f;
        for (auto* s:from) { t-=sqrtf(float(s->count)); if (t<0) return s; }
        return from.back();
    }
    int plant(const Fvector& at) {
        bool broken=false;
        const auto* list=Regions::get().plants(biome,broken);
        if (!list) return -1;
        std::vector<const Species*> high,low,wet;
        for (auto& s:*list) if (!off.count(s->id)) (s->reed?wet:s->high>4.5f?high:low).push_back(s.get());
        int done=0;
        const float area=PI*radius*radius/100;
        for (auto [from,dense]:{std::pair{&high,trees},{&low,bushes},{&wet,reeds}}) {
            const float want=area*dense;
            int n=int(want)+(chance()<want-floorf(want));
            if (from->empty()) continue;
            while (n-->0) {
                const float a=chance()*PI_MUL_2,r=radius*sqrtf(chance()),x=at.x+cosf(a)*r,z=at.z+sinf(a)*r;
                Fvector p,up;
                if (!Regions::get().hit(Fvector().set(x,at.y+40,z),Fvector().set(0,-1,0),p,up) || up.y<.8f || fabsf(p.y-at.y)>radius+6) continue;
                const auto* s=choose(*from,x,z);
                const float room=s->tall()?spread:s->high>4.5f?spread*.7f:spread*.4f;
                bool close=false;
                for (auto& o:all) if (fabsf(o.p.x-x)<room && fabsf(o.p.z-z)<room) { close=true; break; }
                if (close) continue;
                all.push_back({biome,s->id,Fvector().set(x,p.y-.12f,z),chance()*PI_MUL_2,smallest+(largest-smallest)*chance()});
                ++done;
            }
        }
        return done;
    }
    int erase(const Fvector& at) {
        const auto was=all.size();
        all.erase(std::remove_if(all.begin(),all.end(),[&](auto& p) { return _sqr(p.p.x-at.x)+_sqr(p.p.z-at.z)<radius*radius; }),all.end());
        return int(was-all.size());
    }

    // --- the layer as a region of the game
    struct Out {
        std::string b;
        void raw(const void* p,size_t n) { b.append(static_cast<const char*>(p),n); }
        template<class T> void put(const T& v) { raw(&v,sizeof(v)); }
        void chunk(u32 id,const std::string& s) { put(id); put(u32(s.size())); b+=s; }
    };
    struct Box { float v[6]={1e9f,1e9f,1e9f,-1e9f,-1e9f,-1e9f}; void add(const float* p) { for (int k=0;k<3;++k) { v[k]=std::min(v[k],p[k]); v[k+3]=std::max(v[k+3],p[k]); } } void add(const Box& o) { add(o.v); add(o.v+3); } };
    static std::string head(int type,u32 shader,const Box& box) {
        Out h;
        h.put(u8(4)); h.put(u8(type)); h.put(u16(shader));
        h.raw(box.v,24);
        const float c[3]={(box.v[0]+box.v[3])/2,(box.v[1]+box.v[4])/2,(box.v[2]+box.v[5])/2};
        h.raw(c,12);
        h.put(sqrtf(_sqr(box.v[3]-c[0])+_sqr(box.v[4]-c[1])+_sqr(box.v[5]-c[2])));
        Out o;
        o.chunk(1,h.b);
        return o.b;
    }
public:
    static Nature& get() { static Nature one; if (!one.known) one.read(); return one; }
    static bool clear() {
        std::error_code ec;
        const auto home=Regions::get().level();
        fs::remove_all(output()/"own_nature",ec);
        fs::remove(output()/home/"world.ltx",ec);
        return true;
    }
    // false while the regions of the plants are still being read
    bool bake(std::string& error) {
        const auto home=Regions::get().level();
        if (home.empty()) return true;
        if (all.empty()) return clear();
        const auto to=output()/"own_nature";
        std::error_code ec;
        if (!fresh && fs::exists(to/"level.cform",ec) && fs::exists(output()/home/"world.ltx",ec) && fs::last_write_time(to/"level.cform",ec)>=fs::last_write_time(file(),ec)) return true;
        bool waits=false;
        for (auto& p:all) { bool w=false; find(p.home,p.id,&w); waits|=w; }
        if (waits) { Regions::get().step(); return false; }
        const auto from=GetTickCount64();
        Fvector offset{};
        { Box b; for (auto& p:all) b.add(&p.p.x); offset.set(floorf((b.v[0]+b.v[3])/2),0,floorf((b.v[2]+b.v[5])/2)); }
        std::vector<std::string> shaders={""},visuals;
        std::vector<Box> boxes;
        auto shader=[&](const std::string& s) { const auto it=std::find(shaders.begin(),shaders.end(),s); if (it!=shaders.end()) return u32(it-shaders.begin()); shaders.push_back(s); return u32(shaders.size()-1); };
        struct Buffer { Regions::PlantPart const* look; std::string data; u32 count=0; };
        std::vector<Buffer> vb;
        std::string faces;
        u32 corners=0;
        struct Place { u32 v,first,count,start,corners; };
        std::map<const Regions::PlantPart*,Place> stored;
        std::vector<Fvector> verts;
        struct Tri { u32 v[3],m; };
        std::vector<Tri> tris;
        const u32 wood=PGMLib->GetMaterialID("materials\\tree_trunk");
        std::map<std::pair<int,int>,std::vector<u32>> cells;
        auto add=[&](std::string s,const Box& b) { visuals.push_back(std::move(s)); boxes.push_back(b); return u32(visuals.size()-1); };
        int gone=0;
        for (auto& plant:all) {
            const auto* s=find(plant.home,plant.id);
            if (!s) { ++gone; continue; }
            const float c=cosf(plant.turn)*plant.size,n=sinf(plant.turn)*plant.size;
            const Fvector at=Fvector().sub(plant.p,offset);
            auto move=[&](const float* p,float* o) { const float a=p[0]-s->base.x,b=p[1]-s->base.y,e=p[2]-s->base.z; o[0]=a*c+e*n+at.x; o[1]=b*plant.size+at.y; o[2]=-a*n+e*c+at.z; };
            auto turned=[&](const float* b) { Box r; for (int k=0;k<8;++k) { const float p[3]={b[k&1?3:0],b[k&2?4:1],b[k&4?5:2]}; float o[3]; move(p,o); r.add(o); } return r; };
            Out kids;
            kids.put(u32(s->parts.size()));
            for (auto& part:s->parts) {
                auto it=stored.find(&part);
                if (it==stored.end()) {
                    size_t v=0;
                    while (v<vb.size() && !(vb[v].look->decl==part.decl && vb[v].count+part.count<65500)) ++v;
                    if (v==vb.size()) vb.push_back({&part});
                    it=stored.emplace(&part,Place{u32(v),vb[v].count,part.count,corners,part.corners}).first;
                    vb[v].data.append(reinterpret_cast<const char*>(part.points.data()),part.points.size());
                    vb[v].count+=part.count;
                    faces.append(reinterpret_cast<const char*>(part.faces.data()),part.faces.size());
                    corners+=part.corners;
                }
                const auto& g=it->second;
                float m[16];
                memcpy(m,&part.m,64);
                for (int r=0;r<3;++r) { const float a=m[r*4],e=m[r*4+2]; m[r*4]=a*c+e*n; m[r*4+1]*=plant.size; m[r*4+2]=-a*n+e*c; }
                float o[3];
                move(reinterpret_cast<const float*>(&part.m)+12,o);
                memcpy(m+12,o,12);
                const auto box=turned(part.box);
                Out mesh,tree;
                for (u32 k:{g.v,g.first,g.count,0u,g.start,g.corners}) mesh.put(k);
                tree.raw(m,64); tree.raw(part.light,40);
                Out all_;
                all_.b=head(7,shader(part.shader),box);
                all_.chunk(21,mesh.b); all_.chunk(12,tree.b);
                kids.put(add(std::move(all_.b),box));
            }
            auto lod=s->lod;
            for (int q=0;q<32;++q) { float p[3],o[3]; memcpy(p,&lod[q*28],12); move(p,o); memcpy(&lod[q*28],o,12); }
            const auto box=turned(s->box);
            Out one;
            one.b=head(6,shader(s->lodShader),box);
            one.chunk(10,kids.b);
            one.chunk(11,std::string(lod.begin(),lod.end()));
            cells[{int(floorf(at.x/128)),int(floorf(at.z/128))}].push_back(add(std::move(one.b),box));
            if (s->tall() || s->high>8) {
                const u32 b=u32(verts.size());
                const float r=(s->tall()?.32f:.18f)*plant.size;
                for (int k=0;k<5;++k) { const float a=k/5.f*PI_MUL_2; for (float y:{-.5f,5.f}) verts.push_back(Fvector().set(at.x+cosf(a)*r,at.y+y,at.z+sinf(a)*r)); }
                for (u32 k=0;k<5;++k) { const u32 a=b+k*2,e=b+(k+1)%5*2; tris.push_back({{a,a+1,e},wood}); tris.push_back({{e,a+1,e+1},wood}); }
            }
        }
        if (visuals.empty()) return clear();
        if (tris.empty()) { // the engine wants something solid in every region
            const auto p=Fvector().sub(all[0].p,offset);
            for (auto [x,z]:{std::pair{0.f,0.f},{0.f,.1f},{.1f,0.f}}) verts.push_back(Fvector().set(p.x+x,p.y-3,p.z+z));
            tris.push_back({{0,1,2},wood});
        }
        std::vector<u32> tops;
        Box whole;
        auto group=[&](const std::vector<u32>& list) { Box b; Out k; k.put(u32(list.size())); for (u32 i:list) { b.add(boxes[i]); k.put(i); } Out o; o.b=head(1,0,b); o.chunk(10,k.b); whole=b; return add(std::move(o.b),b); };
        for (auto& [cell,list]:cells) tops.push_back(group(list));
        const u32 root=group(tops);
        // The mark of the version comes from a region that the game has already
        std::string mark;
        for (auto& one:fs::directory_iterator(Regions::get().levels(),ec)) if (!mark.size()) { std::ifstream in(one.path()/"level",std::ios::binary); u32 h[2]{}; if (in.read(reinterpret_cast<char*>(h),8) && h[0]==1 && h[1]<64) { std::string data(h[1],0); in.read(data.data(),h[1]); Out o; o.chunk(1,data); mark=o.b; } }
        if (mark.empty()) { error="The world is not prepared"; return true; }
        fs::create_directories(to,ec);
        auto save=[&](const char* file,const std::string& s) { std::ofstream out(to/file,std::ios::binary|std::ios::trunc); out.write(s.data(),std::streamsize(s.size())); if (!out) error="The plants can not be written"; };
        {
            Out o,names,list,sector,inside;
            o.b=mark;
            names.put(u32(shaders.size()));
            for (auto& s:shaders) names.raw(s.c_str(),s.size()+1);
            o.chunk(2,names.b);
            for (u32 i=0;i<visuals.size();++i) list.chunk(i,visuals[i]);
            o.chunk(3,list.b);
            for (u32 id:{4u,6u,7u}) o.chunk(id,"");
            Out r; r.put(root);
            inside.chunk(1,""); inside.chunk(2,r.b);
            sector.chunk(0,inside.b);
            o.chunk(8,sector.b);
            save("level",o.b);
        }
        {
            Out o,v,i,empty;
            o.b=mark;
            v.put(u32(vb.size()));
            for (auto& b:vb) { v.raw(b.look->decl.data(),b.look->decl.size()); v.put(b.count); v.b+=b.data; }
            o.chunk(9,v.b);
            i.put(u32(1)); i.put(corners); i.b+=faces;
            o.chunk(10,i.b);
            save("level.geom",o.b);
            Out x;
            x.b=mark;
            empty.put(u32(0));
            x.chunk(9,empty.b); x.chunk(10,empty.b);
            save("level.geomx",x.b);
        }
        Box solid;
        {
            for (auto& p:verts) solid.add(&p.x);
            Out o;
            o.put(u32(4)); o.put(u32(verts.size())); o.put(u32(tris.size()));
            o.raw(solid.v,24);
            o.raw(verts.data(),verts.size()*sizeof(Fvector));
            o.raw(tris.data(),tris.size()*sizeof(Tri));
            save("level.cform",o.b);
        }
        fs::create_directories(output()/home,ec);
        auto text=BP::contents(Regions::get().levels()/home/"world.ltx");
        char part[700];
        snprintf(part,sizeof(part),"\r\n[own_nature]\r\noffset = %.3f, %.3f, %.3f\r\nbounds_min = %.3f, %.3f, %.3f\r\nbounds_max = %.3f, %.3f, %.3f\r\nwalk = %.3f, %.3f, %.3f, %.3f\r\nvertices = %u\r\ntriangles = %u\r\nsectors = 1\r\noutdoor = 0\r\n",
            offset.x,offset.y,offset.z,solid.v[0],solid.v[1],solid.v[2],solid.v[3],solid.v[4],solid.v[5],whole.v[0],whole.v[2],whole.v[3],whole.v[5],u32(verts.size()),u32(tris.size()));
        std::ofstream list(output()/home/"world.ltx",std::ios::binary|std::ios::trunc);
        list<<text<<part;
        list.close();
        if (!list) error="The list of regions can not be written";
        fresh=!error.empty();
        Msg("GRE nature: %d plants, %d sorts of parts, %d without their region, %d ms",int(all.size()),int(stored.size()),gone,int(GetTickCount64()-from));
        return true;
    }
    void render(int priority,bool strict) {
        if (all.empty()) return;
        CFrustum view;
        view.CreateFromMatrix(EDevice->mFullTransform,FRUSTUM_P_LRTB|FRUSTUM_P_FAR);
        const auto eye=EDevice->vCameraPosition;
        std::string home,id;
        const Species* s=nullptr;
        for (auto& p:all) {
            if (p.p.distance_to_sqr(eye)>_sqr(700.f)) continue;
            if (p.home!=home || p.id!=id) { s=find(p.home,p.id); home=p.home; id=p.id; if (s) prepare(const_cast<Species&>(*s)); }
            if (!s) continue;
            const float r=(s->high+s->wide)*p.size;
            u32 mask=0xff;
            const Fvector c=Fvector().set(p.p.x,p.p.y+s->high*.5f*p.size,p.p.z);
            if (view.testSphere(const_cast<Fvector&>(c),r,mask)==fcvNone) continue;
            const auto m=stand(p);
            for (auto* v:s->visuals) if (v) RImplementation.model_Render(v,m,priority,strict,1.f);
        }
    }
    // A clear window over the scene takes the left button while the brush is on. With Shift the editor flies as always
    void brush() {
        const auto& io=ImGui::GetIO();
        if (!paint || !sceneShown || !sceneShown() || UI->IsPlayInEditor()) { paint=paint && UI->ViewID==0; return; }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { paint=false; return; }
        if (io.KeyShift || ImGui::IsMouseDown(1) || ImGui::IsMouseDown(2)) return;
        Ivector2 at;
        const bool over=Placer::under(at);
        if (!over && !stroke) return;
        const auto& r=MainForm->GetRenderForm()->GetRect();
        ImGui::SetNextWindowPos(ImVec2(float(r.left),float(r.top)));
        ImGui::SetNextWindowSize(ImVec2(float(r.right),float(r.bottom)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
        if (ImGui::Begin("##brush",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing)) {
            ImGui::InvisibleButton("##area",ImVec2(std::max(1.f,float(r.right)),std::max(1.f,float(r.bottom))));
            const bool held=ImGui::IsItemActive();
            if (ImGui::IsItemHovered() && io.MouseWheel) radius=std::clamp(radius*powf(1.15f,io.MouseWheel),1.f,80.f);
            Fvector from,along,p,n;
            UI->CurrentView().m_Camera.MouseRayFromPoint(from,along,at);
            if (Regions::get().hit(from,along,p,n)) {
                const bool wipes=io.KeyCtrl;
                if (held) {
                    if (!stroke) { stroke=true; before=pack(); last.set(1e9f,0,0); }
                    if (p.distance_to(last)>radius*.6f) { last=p; if (wipes) erase(p); else if (plant(p)<0) note="Reading what grows there"; else note.clear(); UI->RedrawScene(); }
                }
                ImVec2 line[49];
                int count=0;
                for (int k=0;k<48;++k) {
                    const float a=k/48.f*PI_MUL_2;
                    Fvector q=Fvector().set(p.x+cosf(a)*radius,p.y+.3f,p.z+sinf(a)*radius);
                    Fvector4 o;
                    EDevice->mFullTransform.transform(o,Fvector4().set(q.x,q.y,q.z,1));
                    Fvector s;
                    EDevice->mFullTransform.transform(s,q);
                    if (s.z<=0 || s.z>=1) continue;
                    line[count++]=ImVec2(r.left+(s.x*.5f+.5f)*r.right,r.top+(.5f-s.y*.5f)*r.bottom);
                }
                if (count>2) ImGui::GetWindowDrawList()->AddPolyline(line,count,wipes?IM_COL32(230,110,90,255):IM_COL32(120,210,130,255),count==48?ImDrawFlags_Closed:0,2.5f);
            }
            if (stroke && !held) { stroke=false; finish(); }
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
    void draw() {
        if (!Project::get().world()) return;
        if (auto* beside=ImGui::FindWindowByName("Library")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Nature")) {
            if (ImGui::Checkbox("Paint",&paint) && paint) note.clear();
            ImGui::SameLine(); ImGui::SetNextItemWidth(190);
            if (ImGui::BeginCombo("##biome",biome.c_str(),ImGuiComboFlags_HeightLarge)) { for (auto& n:Regions::get().names()) if (ImGui::Selectable(n.c_str(),n==biome)) { biome=n; off.clear(); } ImGui::EndCombo(); }
            auto slide=[](const char* name,float& v,float a,float b,const char* f) { ImGui::SameLine(); ImGui::SetNextItemWidth(130); ImGui::SliderFloat(name,&v,a,b,f); };
            slide("##radius",radius,1,80,"radius %.0f m");
            slide("##trees",trees,0,8,"trees %.1f");
            slide("##bushes",bushes,0,20,"bushes %.1f");
            slide("##reeds",reeds,0,40,"reeds %.1f");
            slide("##spread",spread,.5f,12,"apart %.1f m");
            ImGui::SameLine();
            if (!note.empty()) ImGui::TextUnformatted(note.c_str());
            else ImGui::TextDisabled("%d plants. Numbers are for 100 m2. Ctrl wipes, the wheel changes the radius, Shift flies",int(all.size()));
            bool broken=false;
            const auto* list=Regions::get().plants(biome,broken);
            if (!list) ImGui::TextDisabled(broken?"This region is not here":"Reading what grows there");
            else if (ImGui::BeginChild("##sorts")) {
                if (note=="Reading what grows there") note.clear();
                const float tile=96,wide=tile+8;
                const int columns=std::max(1,int(ImGui::GetContentRegionAvail().x/wide));
                int at=0,made=0;
                for (auto& s:*list) {
                    if (s->visuals.empty() && ++made>1) continue; // one in a frame
                    prepare(*s);
                    if (at++%columns) ImGui::SameLine();
                    ImGui::PushID(s->id.c_str());
                    const auto p=ImGui::GetCursorScreenPos();
                    ImGui::InvisibleButton("##one",ImVec2(tile,tile+22));
                    const bool on=!off.count(s->id);
                    if (ImGui::IsItemClicked()) { if (on) off.insert(s->id); else off.erase(s->id); }
                    if (ImGui::IsItemClicked(1)) { for (auto& o:*list) if (o->reed==s->reed) off.insert(o->id); off.erase(s->id); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("A click switches it, the right button leaves only this one");
                    auto* draw=ImGui::GetWindowDrawList();
                    draw->AddRectFilled(p,ImVec2(p.x+tile,p.y+tile+22),ImGui::GetColorU32(on?ImGuiCol_HeaderActive:ImGuiCol_FrameBg),4);
                    if (auto* view=Thumbnails::get().find("m:"+name(*s))) draw->AddImage(view,ImVec2(p.x+3,p.y+3),ImVec2(p.x+tile-3,p.y+tile-3),ImVec2(0,0),ImVec2(1,1),on?IM_COL32_WHITE:IM_COL32(255,255,255,90));
                    draw->AddText(ImVec2(p.x+5,p.y+tile+2),ImGui::GetColorU32(on?ImGuiCol_Text:ImGuiCol_TextDisabled),title(*s).c_str());
                    ImGui::PopID();
                }
                ImGui::EndChild();
            } else ImGui::EndChild();
        }
        ImGui::End();
        brush();
    }
    // {} what there is; {"biome":name} its sorts; {"plant":[x,z]} or {"wipe":[x,z]} with radius, trees, bushes, reeds, apart
    Bridge::Task serve(const Json& a) {
        if (!Project::get().world()) return [](Json&,std::string& error) { error="This project does not stand on the big world"; return true; };
        if (a.value("show",Json(false))==Json(true)) front=true;
        if (a.contains("biome") && a["biome"].is_string()) {
            const auto wanted=a["biome"].get<std::string>();
            const auto names=Regions::get().names();
            if (std::find(names.begin(),names.end(),wanted)==names.end()) return [names](Json&,std::string& error) { error="No such biome. There are"; for (auto& n:names) error+=" "+n; return true; };
            if (wanted!=biome) off.clear();
            biome=wanted;
        }
        auto number=[&](const char* k,float& v,float lo,float hi) { if (a.contains(k) && a[k].is_number()) v=std::clamp(a[k].get<float>(),lo,hi); };
        number("radius",radius,1,80); number("trees",trees,0,8); number("bushes",bushes,0,20); number("reeds",reeds,0,40); number("apart",spread,.5f,12);
        auto point=[&](const char* k,Fvector& p) { if (!a.contains(k) || !a[k].is_array() || a[k].size()!=2 || !a[k][0].is_number() || !a[k][1].is_number()) return false; p.set(a[k][0].get<float>(),0,a[k][1].get<float>()); return true; };
        Fvector grow{},wipe{};
        const bool grows=point("plant",grow),wipes=point("wipe",wipe);
        return [this,grow,wipe,grows,wipes,until=GetTickCount64()+90000](Json& reply,std::string& error) mutable {
            bool broken=false;
            const auto* list=Regions::get().plants(biome,broken);
            if (!list && !broken && GetTickCount64()<until) return false;
            if (!list) { error="This region can not be read"; return true; }
            if (wipes || grows) {
                Fvector& at=wipes?wipe:grow;
                Fvector p,n;
                if (!Regions::get().hit(Fvector().set(at.x,400,at.z),Fvector().set(0,-1,0),p,n)) { error="There is no ground here. Bring the region first with editor_regions"; return true; }
                before=pack();
                const int done=wipes?erase(p):plant(p);
                finish();
                UI->RedrawScene();
                reply={{wipes?"wiped":"planted",done},{"plants",all.size()}};
                return true;
            }
            reply={{"biome",biome},{"plants",all.size()},{"sorts",Json::array()}};
            for (auto& s:*list) reply["sorts"].push_back({{"what",title(*s)},{"in_region",s->count}});
            return true;
        };
    }
};
inline Bridge::Task Bridge::natureTask(const Json& args) { return Nature::get().serve(args); }
inline const bool naturePanel=[] {
    drawPanels.push_back([] { if (Project::get().world()) Nature::get().draw(); });
    drawWorld=[](int priority,bool strict) { if (!Project::get().world()) return; Regions::get().render(priority,strict); Nature::get().render(priority,strict); };
    worldReady=[](std::string& error) { return Nature::get().bake(error); };
    return true;
}();
}
