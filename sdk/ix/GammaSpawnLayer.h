#pragma once
#include <vector>
#include <string>
#include <filesystem>

namespace GammaSDK {
// IX writes a newer spawn packet than CoP. A geometry edit must not
// silently migrate every imported entity. Compare the native writer's
// normalized state after load with its state just before Save.
class SpawnLayer {
    std::string loaded;
    std::vector<u8> baseline;
    static bool state(ESceneToolBase* tool,xrGUID& guid,CMemoryWriter& data) {
        if (!tool || !tool->IsEnabled() || !tool->can_use_inifile() || tool->SaveFileCount()!=1) return false;
        CInifile ini("",false,false,false);
        tool->SaveLTX(ini,0);
        guid.SaveLTX(ini,"guid","guid");
        // Validity, transform invalidation and selection change on the first
        // viewport update, with no change to the underlying entity.
        constexpr u32 transient=CCustomObject::flRT_Valid | CCustomObject::flRT_UpdateTransform |
            CCustomObject::flRT_Selected | CCustomObject::flRT_SelectedLast;
        for (auto& section:ini.sections()) for (auto& item:section.Data)
            if (item.first && !strcmp(*item.first,"rt_flags") && item.second)
                item.second=std::to_string(std::strtoul(*item.second,nullptr,10)&~transient).c_str();
        ini.save_as(data,false);
        return data.size()>0;
    }
public:
    void remember(ESceneToolBase* tool,xrGUID& guid,const char* path) {
        loaded.clear();
        baseline.clear();
        CMemoryWriter bytes;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path,ec) || !state(tool,guid,bytes)) return;
        const auto* begin=static_cast<const u8*>(bytes.pointer());
        baseline.assign(begin,begin+bytes.size());
        loaded=path;
        Msg("GRE spawn layer: loaded %u bytes",bytes.size());
    }
    bool preserve(ESceneToolBase* tool,xrGUID& guid,const char* path) {
        if (loaded.empty() || _stricmp(path,loaded.c_str())) return false;
        CMemoryWriter bytes;
        std::error_code ec;
        if (std::filesystem::is_regular_file(path,ec) && state(tool,guid,bytes)) {
            const auto* start=static_cast<const u8*>(bytes.pointer());
            const auto diff=std::mismatch(baseline.begin(),baseline.end(),start,start+bytes.size());
            if (diff.first==baseline.end() && diff.second==start+bytes.size()) {
                Msg("GRE retained original spawn layer");
                return true;
            }
            if (strstr(Core.Params,"-gamma-verify-tabs")) {
                const int pos=int(diff.second-start);
                std::string text((const char*)start,bytes.size());
                Msg("GRE spawn layer changed at %d, current %u bytes, around %.96s",pos,bytes.size(),
                    text.c_str()+(std::max)(0,pos-48));
            }
        }
        loaded.clear();
        return false;
    }
};
inline SpawnLayer originalSpawn;
}
