#pragma once
// Pictures of models and textures for the library. The editor draws them itself on the processor: no scene and no running
// game are needed, and a picture once made stays in the folder of the project.
#include <DirectXTex.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace GammaSDK {
class Thumbnails {
public:
    static constexpr int Side=128;
    using Bytes=std::vector<u8>;
    struct Mesh {
        std::vector<float> points; // place, normal, u, v
        std::vector<u16> faces;
        std::string texture,shader;
        bool holes=false;
    };
private:
    struct Job {
        std::string key;
        std::filesystem::path file; // where the picture lies or will lie
        std::vector<Mesh> meshes;   // empty for a texture
        std::map<std::string,Bytes> textures;
        std::string sheet;          // an icon: the big picture and the place in it
        std::shared_ptr<Bytes> sheetBytes;
        int part[4]{};
        bool made=false;
    };
    struct Picture { IRHISurface* surface=nullptr; u32 used=0; bool asked=false; };
    std::unordered_map<std::string,Picture> pictures;
    std::pair<std::string,std::shared_ptr<Bytes>> lastSheet;
    std::deque<std::string> wanted;
    std::vector<Job> jobs;
    std::vector<std::pair<std::string,Bytes>> done;
    std::mutex guard;
    std::condition_variable wake;
    std::thread worker;
    std::atomic<int> waiting=0;
    bool leave=false;
    u32 frame=0;

public:
    static bool there(const char* root,const std::string& name) {
        string_path file;
        FS.update_path(file,root,name.c_str());
        return !!FS.exist(file);
    }
    inline static std::map<std::string,Bytes> given; // models that are not files
    static bool read(const char* root,const std::string& name,Bytes& out) {
        if (const auto it=given.find(name);it!=given.end()) { out=it->second; return true; }
        string_path file;
        FS.update_path(file,root,name.c_str());
        if (!FS.exist(file)) return false;
        auto* in=FS.r_open(file);
        if (!in) return false;
        const auto* p=static_cast<const u8*>(in->pointer());
        if (in->length()<200*1024*1024) out.assign(p,p+in->length());
        FS.r_close(in);
        return !out.empty();
    }
private:
    static void collect(IReader& in,std::vector<Mesh>& out,int depth=0) {
        if (auto* children=in.open_chunk(9)) {
            for (u32 i=0;depth<4;++i) {
                auto* child=children->open_chunk(i);
                if (!child) break;
                collect(*child,out,depth+1);
                child->close();
            }
            children->close();
            return;
        }
        Mesh mesh;
        if (!in.find_chunk(2)) return;
        string512 text;
        in.r_stringZ(text,sizeof(text));
        mesh.texture=text;
        in.r_stringZ(text,sizeof(text));
        const std::string shader=mesh.shader=text;
        for (const char* s:{"aref","trans","hair","glass","window","lod"}) mesh.holes|=shader.find(s)!=std::string::npos;
        const u32 room=in.find_chunk(3);
        if (room<8) return;
        in.r_u32();
        const u32 count=in.r_u32();
        if (!count || count>200000) return;
        const u32 stride=(room-8)/count;
        u32 place,uv;
        switch (stride) { // the kinds of skinned vertices are written in two ways, their sizes are always the same
            case 60: place=0; uv=48; break;
            case 64: place=4; uv=56; break;
            case 70: place=6; uv=62; break;
            case 76: place=8; uv=68; break;
            case 32: place=0; uv=24; break;
            default: return;
        }
        const auto* p=static_cast<const u8*>(in.pointer());
        mesh.points.resize(size_t(count)*8);
        for (u32 i=0;i<count;++i,p+=stride) {
            memcpy(&mesh.points[i*8],p+place,24);
            memcpy(&mesh.points[i*8+6],p+uv,8);
        }
        u32 from=0,size=0;
        if (in.find_chunk(6)>=28) { // the first record of a sliding window is the finest one
            in.advance(16);
            if (in.r_u32()) { from=in.r_u32(); size=in.r_u16()*3u; }
        }
        const u32 indices=in.find_chunk(4);
        if (indices<4) return;
        const u32 total=std::min(in.r_u32(),(indices-4)/2);
        if (!size || from+size>total) { from=0; size=total; }
        const auto* index=static_cast<const u16*>(in.pointer())+from;
        mesh.faces.assign(index,index+size/3*3);
        for (auto i:mesh.faces) if (i>=count) return;
        out.push_back(std::move(mesh));
    }

    // Worker ------------------------------------------------------------------------------------------------------------
public:
    struct Image { int w=0,h=0; Bytes rgba; };
    static Image decode(const Bytes& bytes,size_t most=256) {
        using namespace DirectX;
        Image out;
        TexMetadata info;
        ScratchImage all,plain;
        if (FAILED(LoadFromDDSMemory(bytes.data(),bytes.size(),DDS_FLAGS_NONE,&info,all))) return out;
        size_t mip=0;
        while (mip+1<info.mipLevels && (info.width>>mip)>most) ++mip;
        const auto* from=all.GetImage(mip,0,0);
        if (!from) return out;
        if (IsCompressed(from->format)) {
            if (FAILED(Decompress(*from,DXGI_FORMAT_R8G8B8A8_UNORM,plain))) return out;
            from=plain.GetImage(0,0,0);
        } else if (from->format!=DXGI_FORMAT_R8G8B8A8_UNORM) {
            if (FAILED(Convert(*from,DXGI_FORMAT_R8G8B8A8_UNORM,TEX_FILTER_DEFAULT,TEX_THRESHOLD_DEFAULT,plain))) return out;
            from=plain.GetImage(0,0,0);
        }
        out.w=int(from->width); out.h=int(from->height);
        out.rgba.resize(size_t(out.w)*out.h*4);
        for (int y=0;y<out.h;++y) memcpy(&out.rgba[size_t(y)*out.w*4],from->pixels+y*from->rowPitch,size_t(out.w)*4);
        return out;
    }
private:
    static Bytes shrink(const std::vector<float>& big,int from) { // premultiplied floats to plain bytes
        Bytes out(Side*Side*4);
        const int k=from/Side;
        for (int y=0;y<Side;++y) for (int x=0;x<Side;++x) {
            float sum[4]{};
            for (int j=0;j<k;++j) for (int i=0;i<k;++i) for (int c=0;c<4;++c) sum[c]+=big[(size_t(y*k+j)*from+x*k+i)*4+c];
            auto* to=&out[(size_t(y)*Side+x)*4];
            for (int c=0;c<3;++c) to[c]=u8(std::clamp(sum[3]>0?sum[c]/sum[3]:0.f,0.f,255.f));
            to[3]=u8(sum[3]/(k*k)*255);
        }
        return out;
    }
    static Bytes flat(const Image& image) {
        constexpr int Big=Side*2;
        std::vector<float> big(Big*Big*4);
        const float side=float(std::max(image.w,image.h));
        const float left=(side-image.w)*.5f,top=(side-image.h)*.5f;
        for (int y=0;y<Big;++y) for (int x=0;x<Big;++x) {
            const int u=int((x+.5f)/Big*side-left),v=int((y+.5f)/Big*side-top);
            if (u<0 || v<0 || u>=image.w || v>=image.h) continue;
            auto* to=&big[(size_t(y)*Big+x)*4];
            for (int c=0;c<3;++c) to[c]=image.rgba[(size_t(v)*image.w+u)*4+c];
            to[3]=1;
        }
        return shrink(big,Big);
    }
    static Bytes draw(const Job& job) {
        constexpr int Big=Side*2;
        std::map<std::string,Image> images;
        for (auto& [name,bytes]:job.textures) images[name]=decode(bytes);
        if (job.meshes.empty()) return images.empty() || !images.begin()->second.w?Bytes():flat(images.begin()->second);
        float low[3]{1e9f,1e9f,1e9f},high[3]{-1e9f,-1e9f,-1e9f};
        for (auto& m:job.meshes) for (size_t i=0;i<m.points.size();i+=8) for (int c=0;c<3;++c) {
            low[c]=std::min(low[c],m.points[i+c]); high[c]=std::max(high[c],m.points[i+c]);
        }
        // From the front and a little above; a long thing is seen from its side
        const bool side=high[2]-low[2]>(high[0]-low[0])*1.3f;
        Fvector eye,right,up;
        if (side) eye.set(1,.45f,.55f); else eye.set(.55f,.45f,1);
        eye.normalize();
        right.set(-eye.z,0,eye.x); right.normalize(); // the left-handed space: the viewer looks along -eye
        up.crossproduct(eye,right);
        if (up.y<0) up.invert();
        float a[2]{1e9f,1e9f},b[2]{-1e9f,-1e9f};
        auto turn=[&](const float* p,float* to) {
            to[0]=p[0]*right.x+p[1]*right.y+p[2]*right.z;
            to[1]=-(p[0]*up.x+p[1]*up.y+p[2]*up.z);
            to[2]=p[0]*eye.x+p[1]*eye.y+p[2]*eye.z;
        };
        for (auto& m:job.meshes) for (size_t i=0;i<m.points.size();i+=8) {
            float s[3]; turn(&m.points[i],s);
            for (int c=0;c<2;++c) { a[c]=std::min(a[c],s[c]); b[c]=std::max(b[c],s[c]); }
        }
        const float wide=std::max(b[0]-a[0],b[1]-a[1]);
        if (!(wide>1e-5f) || wide>1e6f) return {};
        const float k=Big*.94f/wide,ox=Big*.5f-(a[0]+b[0])*.5f*k,oy=Big*.5f-(a[1]+b[1])*.5f*k;
        std::vector<float> color(Big*Big*4),depth(Big*Big,-1e9f);
        Fvector light; light.set(eye.x+right.x*-.5f,eye.y+.7f,eye.z+right.z*-.5f); light.normalize();
        for (auto& m:job.meshes) {
            const auto found=images.find(m.texture);
            const Image* image=found!=images.end() && found->second.w?&found->second:nullptr;
            for (size_t f=0;f+2<m.faces.size();f+=3) {
                float s[3][3],shade[3]; const float* v[3];
                for (int i=0;i<3;++i) {
                    v[i]=&m.points[size_t(m.faces[f+i])*8];
                    turn(v[i],s[i]);
                    s[i][0]=s[i][0]*k+ox; s[i][1]=s[i][1]*k+oy;
                    shade[i]=.42f+.75f*std::max(0.f,v[i][3]*light.x+v[i][4]*light.y+v[i][5]*light.z);
                }
                const float area=(s[1][0]-s[0][0])*(s[2][1]-s[0][1])-(s[2][0]-s[0][0])*(s[1][1]-s[0][1]);
                if (fabsf(area)<1e-6f) continue;
                const int x0=std::max(0,int(std::min({s[0][0],s[1][0],s[2][0]}))),x1=std::min(Big-1,int(std::max({s[0][0],s[1][0],s[2][0]}))+1);
                const int y0=std::max(0,int(std::min({s[0][1],s[1][1],s[2][1]}))),y1=std::min(Big-1,int(std::max({s[0][1],s[1][1],s[2][1]}))+1);
                for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x) {
                    const float px=x+.5f,py=y+.5f;
                    const float w1=((px-s[0][0])*(s[2][1]-s[0][1])-(s[2][0]-s[0][0])*(py-s[0][1]))/area;
                    const float w2=((s[1][0]-s[0][0])*(py-s[0][1])-(px-s[0][0])*(s[1][1]-s[0][1]))/area;
                    const float w0=1-w1-w2;
                    if (w0<0 || w1<0 || w2<0) continue;
                    const float z=w0*s[0][2]+w1*s[1][2]+w2*s[2][2];
                    auto& near_=depth[size_t(y)*Big+x];
                    if (z<=near_) continue;
                    float rgb[3]{150,150,150};
                    if (image) {
                        const float u=w0*v[0][6]+w1*v[1][6]+w2*v[2][6],t=w0*v[0][7]+w1*v[1][7]+w2*v[2][7];
                        const int tx=std::min(image->w-1,int((u-floorf(u))*image->w)),ty=std::min(image->h-1,int((t-floorf(t))*image->h));
                        const auto* from=&image->rgba[(size_t(std::max(ty,0))*image->w+std::max(tx,0))*4];
                        if (m.holes && from[3]<100) continue;
                        for (int c=0;c<3;++c) rgb[c]=from[c];
                    }
                    near_=z;
                    const float bright=w0*shade[0]+w1*shade[1]+w2*shade[2];
                    auto* to=&color[(size_t(y)*Big+x)*4];
                    for (int c=0;c<3;++c) to[c]=std::min(255.f,rgb[c]*bright*1.35f+6);
                    to[3]=1;
                }
            }
        }
        return shrink(color,Big);
    }
    // Icons lie in sheets of 8192 dots, so only the needed place is unpacked
    struct Sheet { std::string name; DirectX::ScratchImage image; };
    static Bytes cut(const Job& job,Sheet& sheet) {
        using namespace DirectX;
        if (sheet.name!=job.sheet) {
            sheet.name=job.sheet;
            sheet.image.Release();
            TexMetadata info;
            if (FAILED(LoadFromDDSMemory(job.sheetBytes->data(),job.sheetBytes->size(),DDS_FLAGS_NONE,&info,sheet.image))) return {};
        }
        const auto* from=sheet.image.GetImage(0,0,0);
        if (!from) return {};
        const int left=job.part[0]&~3,top=job.part[1]&~3;
        const int right=std::min((job.part[0]+job.part[2]+3)&~3,int(from->width)),bottom=std::min((job.part[1]+job.part[3]+3)&~3,int(from->height));
        if (left<0 || top<0 || right<=left || bottom<=top) return {};
        const bool packed=IsCompressed(from->format);
        DirectX::Image piece=*from;
        piece.width=right-left; piece.height=bottom-top;
        const size_t bits=BitsPerPixel(from->format);
        piece.pixels+=packed?top/4*from->rowPitch+left/4*(bits*2):top*from->rowPitch+left*(bits/8);
        piece.slicePitch=packed?(piece.height+3)/4*piece.rowPitch:piece.height*piece.rowPitch;
        ScratchImage plain;
        if (packed?FAILED(Decompress(piece,DXGI_FORMAT_R8G8B8A8_UNORM,plain)):
            from->format!=DXGI_FORMAT_R8G8B8A8_UNORM && FAILED(Convert(piece,DXGI_FORMAT_R8G8B8A8_UNORM,TEX_FILTER_DEFAULT,TEX_THRESHOLD_DEFAULT,plain))) return {};
        const auto& got=plain.GetImageCount()?*plain.GetImage(0,0,0):piece;
        // Smooth and with the clear edges of the icon
        constexpr int Big=Side*2;
        std::vector<float> big(Big*Big*4);
        const float side=float(std::max(job.part[2],job.part[3])),dx=(side-job.part[2])*.5f,dy=(side-job.part[3])*.5f;
        for (int y=0;y<Big;++y) for (int x=0;x<Big;++x) {
            const float u=(x+.5f)/Big*side-dx,v=(y+.5f)/Big*side-dy;
            if (u<0 || v<0 || u>=job.part[2] || v>=job.part[3]) continue;
            const float fu=u-.5f+job.part[0]-left,fv=v-.5f+job.part[1]-top;
            const int iu=int(floorf(fu)),iv=int(floorf(fv));
            auto* to=&big[(size_t(y)*Big+x)*4];
            for (int j=0;j<2;++j) for (int i=0;i<2;++i) {
                const float weight=(i?fu-iu:1-fu+iu)*(j?fv-iv:1-fv+iv);
                const auto* p=got.pixels+std::clamp(iv+j,0,int(got.height)-1)*got.rowPitch+std::clamp(iu+i,0,int(got.width)-1)*4;
                const float a=p[3]/255.f*weight;
                for (int c=0;c<3;++c) to[c]+=p[c]*a;
                to[3]+=a;
            }
        }
        return shrink(big,Big);
    }
    static Bytes load(const std::filesystem::path& file) {
        DirectX::ScratchImage image;
        if (FAILED(DirectX::LoadFromWICFile(file.c_str(),DirectX::WIC_FLAGS_FORCE_RGB|DirectX::WIC_FLAGS_IGNORE_SRGB,nullptr,image))) return {};
        const auto* from=image.GetImage(0,0,0);
        if (from->width!=Side || from->height!=Side || from->format!=DXGI_FORMAT_R8G8B8A8_UNORM) return {};
        Bytes out(Side*Side*4);
        for (int y=0;y<Side;++y) memcpy(&out[size_t(y)*Side*4],from->pixels+y*from->rowPitch,Side*4);
        return out;
    }
    static void keep(const std::filesystem::path& file,Bytes& pixels) {
        const DirectX::Image image{Side,Side,DXGI_FORMAT_R8G8B8A8_UNORM,Side*4,Side*Side*4,pixels.data()};
        DirectX::SaveToWICFile(image,DirectX::WIC_FLAGS_FORCE_SRGB,DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG),file.c_str());
    }
    void work() {
        CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
        Sheet sheet;
        for (;;) {
            Job job;
            {
                std::unique_lock lock(guard);
                wake.wait(lock,[&]{ return leave || !jobs.empty(); });
                if (leave) break;
                job=std::move(jobs.back());
                jobs.pop_back();
            }
            Bytes pixels;
            try {
                pixels=job.made?load(job.file):job.sheet.empty()?draw(job):cut(job,sheet);
                if (!job.made && !pixels.empty()) keep(job.file,pixels);
            } catch (...) { pixels.clear(); }
            {
                std::lock_guard lock(guard);
                done.emplace_back(std::move(job.key),std::move(pixels));
            }
            --waiting;
        }
        CoUninitialize();
    }

    // Main thread -------------------------------------------------------------------------------------------------------
    static std::filesystem::path place(const std::string& key,const char* root,const std::string& name) {
        string_path file;
        FS.update_path(file,root,name.c_str());
        const auto sum=std::hash<std::string>()(key+"|"+std::to_string(FS.get_file_age(file)));
        char text[32];
        snprintf(text,sizeof(text),"%016llx.png",static_cast<unsigned long long>(sum));
        return std::filesystem::current_path()/"cache"/"library"/text;
    }
    bool prepare(const std::string& key) { // "m:" a model, "t:" a texture, "a:" a place in a sheet: name|x|y|w|h
        const bool model=key[0]=='m',icon=key[0]=='a';
        const auto base=key.substr(2,icon?key.find('|')-2:std::string::npos);
        const auto name=base+(model?".ogf":".dds");
        const char* root=model?_game_meshes_:_game_textures_;
        Job job;
        job.key=key;
        job.file=place(key,root,name);
        std::error_code ec;
        job.made=std::filesystem::exists(job.file,ec);
        if (!job.made) {
            std::filesystem::create_directories(job.file.parent_path(),ec);
            if (icon) {
                if (lastSheet.first!=base) {
                    lastSheet={base,std::make_shared<Bytes>()};
                    if (!read(root,name,*lastSheet.second)) return false;
                }
                if (lastSheet.second->empty()) return false;
                job.sheet=base;
                job.sheetBytes=lastSheet.second;
                sscanf_s(key.c_str()+key.find('|'),"|%d|%d|%d|%d",job.part,job.part+1,job.part+2,job.part+3);
            }
            Bytes bytes;
            if (!icon && !read(root,name,bytes)) return false;
            if (icon) ;
            else if (!model) job.textures[base]=std::move(bytes);
            else {
                IReader in(bytes.data(),u32(bytes.size()));
                collect(in,job.meshes);
                if (job.meshes.empty()) return false;
                for (auto& m:job.meshes) if (!job.textures.count(m.texture)) {
                    Bytes dds;
                    if (read(_game_textures_,m.texture+".dds",dds)) job.textures.emplace(m.texture,std::move(dds));
                }
            }
        }
        ++waiting;
        { std::lock_guard lock(guard); jobs.push_back(std::move(job)); }
        if (!worker.joinable()) worker=std::thread([this]{ work(); });
        wake.notify_one();
        return true;
    }
public:
    static Thumbnails& get() { static Thumbnails one; return one; }
    ~Thumbnails() { stop(); }
    void stop() {
        { std::lock_guard lock(guard); leave=true; }
        wake.notify_all();
        if (worker.joinable()) worker.join();
    }
    // Once per frame. A few things are read at a time, so the editor never waits for pictures.
    void tick() {
        ++frame;
        decltype(done) ready;
        { std::lock_guard lock(guard); ready.swap(done); }
        for (auto& [key,pixels]:ready) {
            auto& p=pictures[key];
            if (pixels.empty()) continue;
            for (size_t i=0;i<pixels.size();i+=4) std::swap(pixels[i],pixels[i+2]); // the format of the editor is blue first
            RHITextureDesc desc(Side,Side,ERHI_FORMAT::R8G8B8A8_UNORM);
            desc.BindFlags=ERHI_BIND_FLAG::SHADER_RESOURCE;
            RHISubResource part{};
            part.Width=part.Height=Side;
            part.TextureFormat=desc.Format;
            part.RowPitch=Side*4;
            part.Data=pixels.data();
            p.surface=GRHI->CreateTexture2D(desc,part);
        }
        const auto from=GetTickCount64();
        while (!wanted.empty() && waiting<4 && GetTickCount64()-from<6) {
            const auto key=wanted.back(); // what was asked last is on the screen now
            wanted.pop_back();
            if (!prepare(key)) Msg("! GRE library: no picture for %s",key.c_str());
        }
        if (wanted.size()>200) {
            for (size_t i=0;i<100;++i) pictures.erase(wanted[i]);
            wanted.erase(wanted.begin(),wanted.begin()+100);
        }
        if (pictures.size()>1500 && !(frame%60)) for (auto it=pictures.begin();it!=pictures.end();) {
            if (it->second.surface && frame-it->second.used>600) { it->second.surface->Release(); it=pictures.erase(it); }
            else ++it;
        }
    }
    void forget(const std::string& key) {
        const auto it=pictures.find(key);
        if (it==pictures.end()) return;
        if (it->second.surface) it->second.surface->Release();
        pictures.erase(it);
    }
    void* find(const std::string& key) {
        auto& p=pictures[key];
        p.used=frame;
        if (!p.asked) { p.asked=true; wanted.push_back(key); }
        auto* view=p.surface?p.surface->GetShaderResourceView():nullptr;
        return view?view->GetRawSRV():nullptr;
    }
    // A model with a body can lie in the world as a thing of its own
    // The picture of a model by its pieces, and the material of its first bone
    static std::vector<Mesh> parts(const std::string& name,std::string& material) {
        Bytes bytes;
        std::vector<Mesh> out;
        if (!read(_game_meshes_,name+".ogf",bytes)) return out;
        IReader in(bytes.data(),u32(bytes.size()));
        collect(in,out);
        if (auto* bones=in.open_chunk(16)) {
            string256 text;
            bones->r_u32();
            bones->r_stringZ(text,sizeof(text));
            if (text[0]) material=text;
            bones->close();
        }
        return out;
    }
    static bool solid(const std::string& name) {
        Bytes bytes;
        if (!read(_game_meshes_,name+".ogf",bytes)) return false;
        IReader in(bytes.data(),u32(bytes.size()));
        auto* bones=in.open_chunk(16);
        if (!bones) return false;
        bool found=false;
        while (!found && bones->elapsed()>116+112) {
            const u32 version=bones->r_u32();
            string256 text;
            bones->r_stringZ(text,sizeof(text));
            const u16 type=bones->r_u16(),flags=bones->r_u16();
            found=type && type<4 && !(flags&4);
            bones->advance(108+112+(version?4:0));
        }
        bones->close();
        return found;
    }
};
}
