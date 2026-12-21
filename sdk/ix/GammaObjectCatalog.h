#pragma once
#include "../../engine/GammaObjectId.h"
#include "GammaIdentity.h"
#include <map>

namespace GammaSDK::Models {
using Path=std::filesystem::path;
using Key=std::pair<u64,u64>;
inline Key key(const xrGUID& id) {return {id.g[0],id.g[1]};}
inline std::map<Key,std::string> names;
inline std::map<std::string,xrGUID> ids;
inline bool ready=false;
inline void invalidate() {ready=false;}
inline std::string normalize(std::string name) {
    for (auto& c:name) c=c=='/'?'\\':char(std::tolower(static_cast<unsigned char>(c)));
    return name;
}
inline void index() {
    if (ready) return;
    names.clear();
    ids.clear();
    string_path dir;
    FS.update_path(dir,_objects_,"");
    const auto root=Path(dir).lexically_normal();
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(root,ec),end; !ec && it!=end; it.increment(ec)) {
        auto file=it->path();
        if (!it->is_regular_file(ec) || _wcsicmp(file.extension().c_str(),L".object")) continue;
        auto real=std::filesystem::canonical(file,ec);
        if (ec || _wcsicmp(real.c_str(),file.c_str())) continue;
        GUID raw;
        GammaObjectId::Header h;
        if (!GammaObjectId::inspect(file,raw,h) || raw==GUID{}) continue;
        xrGUID id;
        std::memcpy(&id,&raw,sizeof(raw));
        auto name=normalize(file.lexically_relative(root).replace_extension().string());
        ids.emplace(name,id);
        auto entry=names.emplace(key(id),name);
        if (!entry.second) {
            Msg("! GRE duplicate model identity: %s and %s",entry.first->second.c_str(),name.c_str());
            entry.first->second.clear();
        }
    }
    if (ec) {names.clear(); ids.clear(); Msg("! GRE model index incomplete");}
    ready=true;
}
inline bool resolve(const xrGUID& id,xr_string& ref) {
    index();
    auto it=names.find(key(id));
    if (it==names.end() || it->second.empty()) {
        Msg("! GRE missing or ambiguous model identity for %s",ref.c_str());
        return false;
    }
    ref=it->second.c_str();
    return true;
}
inline const xrGUID* lookup(const char* ref) {
    index();
    auto it=ids.find(normalize(ref));
    return it==ids.end()?nullptr:&it->second;
}
inline bool read(CInifile& ini,const char* section,xr_string& ref) {
    if (!ini.line_exist(section,"gamma_resource")) return true;
    xrGUID id;
    return parseId(id,ini.r_string(section,"gamma_resource")) && resolve(id,ref);
}
template<size_t N> inline bool read(IReader& stream,char (&ref)[N]) {
    const auto size=stream.find_chunk(GammaObjectId::chunk);
    if (!size) return true;
    xrGUID id;
    if (size!=sizeof(id)) return false;
    stream.r(&id,sizeof(id));
    xr_string name=ref;
    if (!resolve(id,name) || name.size()>=N) return false;
    std::memcpy(ref,name.c_str(),name.size()+1);
    return true;
}
// A placement may still be bound to the old in-memory IX mesh when a
// document is saved after an external move. Never change its ID to match
// whatever has subsequently occupied the original path.
inline const char* current(xrGUID& id,const char* ref) {
    index();
    if (id==xrGUID{}) {
        if (const auto* found=lookup(ref)) id=*found;
    }
    const auto it=names.find(key(id));
    return it!=names.end() && !it->second.empty()?it->second.c_str():ref;
}
inline void write(xrGUID& id,const char* ref,CInifile& ini,const char* section) {
    ini.w_string(section,"reference_name",current(id,ref));
    if (id!=xrGUID{}) {
        char buf[40];
        ini.w_string(section,"gamma_resource",generate_guid(id,buf,sizeof(buf)));
    }
}
inline void write(xrGUID& id,const char* ref,IWriter& stream) {
    stream.w_stringZ(current(id,ref));
    stream.close_chunk();
    if (id!=xrGUID{}) stream.w_chunk(GammaObjectId::chunk,&id,sizeof(id));
}
}
