// Read the level before the legacy loader creates any visuals or materials.
// Retain the geometry reader until the last stream is decoded or cancelled.
#include "GammaGeometry12.h"
#include "GammaDetail12.h"
#include <memory>
#include <unordered_map>
#include "../../xrEngine/Environment.h"
#include "../../xrEngine/GammaPlay.h"
namespace GammaPostR4 {
extern "C" int __cdecl GammaHorizonOptionsV1(const int*,unsigned,char*,unsigned);
}
namespace GammaFrame12 {
bool drawLevel12();
static std::unique_ptr<GammaDetail12::Field> plants;
GammaDetail12::Field* groundCover(){return plants.get();}
static void releaseCover(){
    plants.reset();
    if(GammaPlayActive)GammaPlayActive->coverDraws=GammaPlayActive->coverInstances=0;
}
static GammaLevel12::Bytes contents(IReader* data){
    if(!data||data->length()<=0||data->tell()<0||data->tell()>data->length())return {};
    return {static_cast<const u8*>(data->pointer())-data->tell(),size_t(data->length())};
}
// The locator's mount table belongs to the loading thread. Hand only owned
// file paths and the exact storage ranges to the DDS worker.
static void prepareImages(){
    for(unsigned id=1;id<materials();id++){
        auto* name=textureName(id);
        if(!name||!*name)continue;
        string_path file;sprintf_s(file,"%s.dds",name);
        string_path resolved;
        const auto* entry=FS.exist(resolved,"$level$",file);
        if(!entry)entry=FS.exist(resolved,"$game_textures$",file);
        if(!entry)continue;
        const char* source=nullptr;
        unsigned offset=0;
        if(entry->vfs==~0u)source=entry->real_file_path.size()?entry->real_file_path.c_str():resolved;
        else if(entry->vfs<FS.m_archives.size()){
            const auto& archive=FS.m_archives[entry->vfs];
            if(entry->ptr<=archive.size&&entry->size_compressed<=archive.size-entry->ptr){
                source=archive.path.c_str();
                offset=entry->ptr;
            }
        }
        if(source)stageTexture(id,source,offset,entry->size_real,entry->size_compressed);
    }
    const auto mode=controls();
    if(mode.distance)startTextures(mode.detail);
}
static std::shared_ptr<IReader> openGeometry(){
    auto* file=FS.r_open("$level$","level.geom");
    if(!file)return {};
    return {file,[](IReader* reader){FS.r_close(reader);}};
}
static void editLevel(GammaLevel12::Level& level,const GammaLevel12::Layout& layout){
    auto* host=GammaPlayActive;
    if(!host)return;
    host->appliedVisuals=host->rejectedVisuals=0;
    if(!host->visualCount)return;
    const char* folder=FS.get_path("$level$")->m_Add;
    if(!folder)return;
    std::unordered_map<unsigned,const GammaPlay::VisualEdit*> pending;
    for(unsigned i=0;i<host->visualCount;++i){
        const auto& edit=host->visuals[i];
        const auto n=strlen(edit.level);
        if(!_strnicmp(folder,edit.level,n)&&(!folder[n]||!strcmp(folder+n,"\\")||!strcmp(folder+n,"/")))
            pending.emplace(edit.id,&edit);
    }
    std::unordered_map<uint64_t,unsigned> available;
    if(!pending.empty()){
        for(unsigned i=1;i<level.materials.size();++i)
            available.emplace(level.materialStamp(i),i);
    }
    for(size_t i=0;i<level.meshes.size()&&!pending.empty();++i){
        const auto it=pending.find(level.sources[i].id);
        if(it==pending.end())continue;
        const auto& edit=*it->second;
        if(edit.stamp!=level.stamp(i,layout))continue;
        auto& part=level.meshes[i];
        if(edit.materialStamp){
            const auto mat=available.find(edit.materialStamp);
            if(mat==available.end())continue;
            part.shader=mat->second;
            part.kind=(part.kind&1u)|GammaLevel12::Level::renderFlags(level.materials[part.shader].shader);
        }
        if(edit.hidden)part.length=0;
        else GammaLevel12::Level::place(part,edit.pose,true);
        ++host->appliedVisuals;
        pending.erase(it);
    }
    host->rejectedVisuals=unsigned(pending.size());
    for(const auto& p:pending)Msg("! GRE: visual %u does not match level %s",p.first,folder);
}
static bool prepareLevel(IReader* fs){
    auto file=openGeometry();
    if(!file)return false;
    GammaLevel12::Layout layout;
    GammaLevel12::Level level;
    const bool ok=layout.parse(contents(file.get()))&&level.parse(contents(fs),layout,false);
    if(ok&&FS.exist("$level$","level.details")){
        if(auto* details=FS.r_open("$level$","level.details")){
            auto field=std::make_unique<GammaDetail12::Field>();
            if(field->init(contents(details),layout,level)){
                Msg("* GRE cover: %u species, %u slots, %u terrain triangles",unsigned(field->species.size()),unsigned(field->slots.size()),unsigned(field->triangles.size()));
                plants=std::move(field);
            }else Msg("! GRE cover: unsupported field or no terrain");
            FS.r_close(details);
        }
    }
    if(!ok){Msg("! GRE: unsupported static level data, using compatibility renderer");return false;}
    editLevel(level,layout);
    if(controls().distance)stageGeometry(std::move(file),std::move(layout));
    for(unsigned i=0;i<level.materials.size();++i){
        const auto& mat=level.materials[i];
        material(i,mat.shader.c_str(),mat.texture.c_str());
    }
    if(plants)plants->bind();
    prepareImages();
    for(const auto& m:level.meshes)if(m.length)mesh(m);
    Msg("* GRE Frame12: decoded %u static meshes and %u materials before legacy visual creation",
        unsigned(level.meshes.size()),unsigned(level.materials.size()));
    return true;
}
void loadSky(){
    for(int j=0;j<2;j++){
        auto* active=g_pGamePersistent->Environment().Current[j];
        if(!active||!active->sky_texture_name.size())continue;
        string_path skyName;sprintf_s(skyName,"%s.dds",active->sky_texture_name.c_str());
        if(auto* image=FS.r_open("$game_textures$",skyName)){
            skyTexture(j,(const unsigned char*)image->pointer(),image->length());
            FS.r_close(image);
        }
    }
}
bool loadLevel(){
    // A new driver after a resize needs a fresh source. Initial loading
    // already started the decoder from the metadata reader.
    if(!geometryQueued()){
        auto file=openGeometry();
        GammaLevel12::Layout layout;
        if(!file||!layout.parse(contents(file.get())))return false;
        stageGeometry(std::move(file),std::move(layout));
    }
    loadSky();
    return true;
}
}
