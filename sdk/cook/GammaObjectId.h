#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <objbase.h>
#pragma comment(lib,"ole32.lib")

namespace GammaObjectId {
constexpr std::uint32_t chunk=0xf90c;
constexpr std::uint32_t body=0x7777;
struct Header { std::uint32_t type,size; };
static_assert(sizeof(Header)==8 && sizeof(GUID)==16);

// Read only headers. IX and Forge both store editable mesh chunks inside
// one body. A missing GUID is valid for objects produced outside GRE.
inline bool inspect(const std::filesystem::path& path,GUID& id,Header& root) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if (!file) return false;
    const auto size=std::streamoff(file.tellg());
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(&root),8) || root.type!=body || root.size!=size-8) return false;
    id={};
    for (auto left=root.size;left;) {
        Header h;
        if (left<8 || !file.read(reinterpret_cast<char*>(&h),8) || h.size>left-8) return false;
        left-=8+h.size;
        if (h.type==chunk) {
            if (h.size!=sizeof(id) || id!=GUID{} ||
                !file.read(reinterpret_cast<char*>(&id),sizeof(id)) || id==GUID{}) return false;
        } else file.seekg(h.size,std::ios::cur);
    }
    return bool(file);
}
inline bool identify(const std::filesystem::path& path,GUID& id) {
    Header root;
    return inspect(path,id,root) && (id!=GUID{} || SUCCEEDED(CoCreateGuid(&id)));
}
// Only for unpublished new imports in the cooker's private workspace.
inline bool stampImport(const std::filesystem::path& path,const std::string& strip) {
    Header root;
    GUID id;
    if (!inspect(path,id,root) || id!=GUID{} || FAILED(CoCreateGuid(&id)) || strip.size()>255 || root.size>UINT32_MAX-288) return false;
    const Header h{chunk,sizeof(id)};
    std::fstream file(path,std::ios::binary|std::ios::in|std::ios::out);
    file.seekp(0,std::ios::end);
    file.write(reinterpret_cast<const char*>(&h),8);
    file.write(reinterpret_cast<const char*>(&id),sizeof(id));
    root.size+=24;
    if (!strip.empty()) {
        // XRF creates static multi-use trees without a LOD reference.
        // Bind their existing texture pair using the SDK's string field.
        const Header lod{0x0925,std::uint32_t(strip.size()+1)};
        file.write(reinterpret_cast<const char*>(&lod),8);
        file.write(strip.c_str(),lod.size);
        root.size+=8+lod.size;
    }
    file.seekp(0);
    file.write(reinterpret_cast<const char*>(&root),8);
    file.close();
    return bool(file);
}
}
