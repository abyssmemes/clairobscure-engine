#pragma once
#include <fstream>
#include "GammaPrefab.h"
#include "GammaPublication.h"

namespace GammaSDK::Prefab {
unsigned reload(const ObjectList& targets);
constexpr u32 sourceChunk=0xf90b;
inline fs::file_time_type revision(const fs::path& path) {
    std::error_code ec;
    auto time=fs::last_write_time(path,ec);
    return ec?fs::file_time_type{}:time;
}
inline fs::path library() {
    string_path root;
    FS.update_path(root,_groups_,"");
    return fs::path(root);
}
inline bool local(const fs::path& root,const fs::path& path,fs::path& relative) {
    std::error_code ec;
    relative=fs::relative(path,root,ec);
    if (ec || relative.empty() || relative.has_root_path() ||
        *relative.begin()==".." || _wcsicmp(relative.extension().c_str(),L".group")) return false;
    return true;
}
// GRE group files begin with the root placement chunk, used here as the
// template identity. Reading the header avoids instantiating an asset to find it.
inline xrGUID identity(const fs::path& path) {
    std::ifstream file(path,std::ios::binary);
    u32 header[2]{};
    xrGUID id{};
    if (!file.read(reinterpret_cast<char*>(header),sizeof(header)) ||
        header[0]!=placementChunk || header[1]!=sizeof(id) ||
        !file.read(reinterpret_cast<char*>(&id),sizeof(id))) return {};
    return id;
}
inline bool resolve(const xrGUID& id,xr_string& reference) {
    if (key(id)==Key{}) return true;
    const auto root=library();
    fs::path rel;
    const auto wanted=(root/reference.c_str()).replace_extension(".group");
    if (!local(root,wanted,rel)) return false;
    if (identity(wanted)==id) return true;
    fs::path found;
    std::error_code ec;
    for (fs::recursive_directory_iterator iter(root,ec),end; !ec && iter!=end; iter.increment(ec)) {
        const auto& path=iter->path();
        if (_wcsicmp(path.extension().c_str(),L".group") || !iter->is_regular_file(ec)) continue;
        if (!local(root,path,rel) || identity(path)!=id) continue;
        if (!found.empty()) return false;
        found=rel;
    }
    if (ec || found.empty()) return false;
    reference=found.replace_extension().string().c_str();
    return true;
}
inline void source(CInifile& ini,const char* section,xrGUID& id) {
    id={};
    if (ini.line_exist(section,"gamma_source_g0") && ini.line_exist(section,"gamma_source_g1"))
        id.LoadLTX(ini,section,"gamma_source");
}
}
