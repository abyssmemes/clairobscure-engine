#pragma once
#include <filesystem>
#include <functional>
#include <vector>
namespace GammaSDK {
inline std::vector<std::function<void()>> drawPanels; // windows of the files that stand above the workspace
inline std::set<const void*> panelOwners; // their changes are undone without a change of the page
inline std::function<void()> extensionMenu,fileMenu;
inline std::function<std::vector<std::filesystem::path>()> extensionLayers; // files for the game of the extensions that are on
inline std::function<void(int priority,bool strict)> drawWorld; // ground and houses of the big world, GammaWorld.h
inline std::function<bool(const Fvector& from,const Fvector& along,Fvector& place,Fvector& normal)> pickWorld;
inline std::function<std::string()> worldLevel; // what the game calls it
inline std::function<bool(std::string& error)> worldReady; // layers of the world made by the author are written for the game, false: ask again
inline std::function<void()> drawInScene; // marks of the panels over the scene, such as the lights of a timeline
inline std::function<void()> beforeSceneSave; // a scene goes to the disk as the author left it, without the look of a timeline
namespace fs=std::filesystem;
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
