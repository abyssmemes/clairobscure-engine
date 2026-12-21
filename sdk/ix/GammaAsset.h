#pragma once
#include <filesystem>

namespace GammaSDK {
namespace fs=std::filesystem;
struct Asset {
    virtual ~Asset() = default;
    virtual void unbind() {}
    virtual bool dirty() = 0;
    virtual bool save() = 0;
    virtual void inspect() = 0;
    virtual void tools() = 0;
    virtual void center() {}
    virtual const char* compilerShader() const { return nullptr; }
    virtual bool verifyEdit() = 0;

    void draw() {
        if (ImGui::Begin("Asset")) inspect();
        ImGui::End();
    }
};

// Publish only a complete native resource. An absent target is create-only.
inline bool publish(const fs::path& file, const void* bytes, size_t length, const fs::file_time_type* expected) {
    auto pending=file;
    pending+=L".writing";
    FILE* out=nullptr;
    if (_wfopen_s(&out,pending.c_str(),L"wbx")) return false;
    const bool written=fwrite(bytes,1,length,out)==length;
    const bool closed=fclose(out)==0;
    std::error_code ec;
    DWORD flags=MOVEFILE_WRITE_THROUGH;
    if (expected) flags|=MOVEFILE_REPLACE_EXISTING;
    if (!written || !closed || (expected && fs::last_write_time(file,ec)!=*expected) || ec ||
        !MoveFileExW(pending.c_str(),file.c_str(),flags)) {
        DeleteFileW(pending.c_str());
        return false;
    }
    return true;
}
}
