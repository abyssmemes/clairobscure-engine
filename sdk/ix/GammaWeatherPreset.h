#pragma once
#include "GammaPublication.h"
#include <algorithm>
#include <map>

namespace GammaSDK {
#include "../../engine/GammaWeatherProfile.inl"

inline constexpr const char* shaftModes[]={"Renderer settings","Screen space","Volumetric","Combined"};
static_assert(std::size(shaftModes)==WeatherProfile::schema[WeatherProfile::ShaftMode][1]+1);

inline bool sdkTestFolder(const fs::path& dir) {
    const auto leaf=dir.filename().wstring();
    return dir.parent_path().filename()=="gre-check-sdk" && leaf.size()==16 &&
        leaf.substr(0,4)==L"run-" && leaf.find_first_not_of(L"0123456789abcdef",4)==std::wstring::npos;
}
struct WeatherDraft {
    WeatherProfile profile,baseline;
    fs::path file;
    fs::file_time_type stamp{};
    bool exists=false,enabled=false,invalid=false;

    bool importFrom(const fs::path& source) {
        WeatherProfile next;
        if (_wcsicmp(source.extension().c_str(),L".grw") || !next.read(source.c_str())) return false;
        profile=next;
        enabled=true;
        return true;
    }
    bool load(const fs::path& path) {
        std::error_code ec;
        WeatherDraft next;
        next.file=path;
        next.exists=fs::exists(path,ec);
        if (ec) return false;
        if (next.exists) {
            next.stamp=fs::last_write_time(path,ec);
            if (ec || !next.importFrom(path)) return false;
        } else next.profile.preset(0);
        next.baseline=next.profile;
        *this=next;
        return true;
    }
    bool modified() const {
        return enabled && (!exists || memcmp(profile.values,baseline.values,sizeof(profile.values)));
    }
    bool encode(int (&data)[WeatherProfile::words]) const {
        data[0]=WeatherProfile::magic;
        for (int i=0;i<WeatherProfile::Count;++i) {
            const int value=profile.values[i];
            if (value<WeatherProfile::schema[i][0] || value>WeatherProfile::schema[i][1]) return false;
            data[i+1]=value;
        }
        return true;
    }
    bool write(const fs::path& path,bool scene) {
        int data[WeatherProfile::words];
        if (invalid || path.empty() || _wcsicmp(path.extension().c_str(),L".grw") || !encode(data)) return false;
        std::error_code ec;
        auto time=stamp;
        bool replace=exists;
        if (!scene) {
            if (!_wcsicmp(path.lexically_normal().c_str(),file.lexically_normal().c_str())) return false;
            replace=fs::exists(path,ec);
            if (ec) return false;
            if (replace) {
                if (exists && fs::equivalent(file,path,ec)) return false;
                if (ec) return false;
                time=fs::last_write_time(path,ec);
                if (ec) return false;
            }
        }
        if (!publish(path,data,sizeof(data),replace?&time:nullptr)) return false;
        if (scene) {
            stamp=fs::last_write_time(path,ec);
            if (ec) return false;
            baseline=profile;
            exists=enabled=true;
        }
        return true;
    }
};
struct Environment {
    std::string lastLevel;
    std::map<fs::path,WeatherDraft> drafts;
    WeatherDraft* selected=nullptr;

    bool selectScene() {
        auto* name=LTools->m_LastFileName.c_str();
        if (selected && name && lastLevel==name) return true;
        selected=nullptr;
        if (!name || !*name) return false;
        const int n=MultiByteToWideChar(1251,0,name,-1,nullptr,0);
        if (n<=1) return false;
        std::wstring decoded(n,L'\0');
        MultiByteToWideChar(1251,0,name,-1,decoded.data(),n);
        decoded.resize(n-1);
        std::error_code ec;
        auto key=fs::canonical(decoded,ec);
        if (ec || _wcsicmp(key.extension().c_str(),L".level")) return false;
        key.replace_extension(L".grw");
        auto [it,first]=drafts.try_emplace(key);
        auto& state=it->second;
        if (first && !state.load(key)) {
            state.file=key;
            state.invalid=true;
            Msg("! Gamma SDK: rejected weather profile");
        }
        lastLevel=name;
        selected=&state;
        return true;
    }
    void apply(int i) {
        if (selected && !selected->invalid) {
            selected->profile.preset(i);
            selected->enabled=true;
        }
    }
    void save() {
        if (selected && !selected->write(selected->file,true)) Msg("! Gamma SDK: cannot save weather");
    }
    bool verify(bool again) {
        if (!selectScene() || selected->invalid) return false;
        const auto* allowed=std::getenv("GRE_PRESET_CHECK");
        std::error_code ec;
        if (!allowed) return false;
        const auto folder=fs::canonical(allowed,ec);
        if (ec || folder!=fs::path(allowed) || !sdkTestFolder(folder)) return false;
        const auto sample=folder/"storm.grw";
        if (!again) {
            if (fs::exists(sample,ec) || ec) return false;
            apply(2);
            selected->profile.values[WeatherProfile::WaterOptics]=1;
            selected->profile.values[WeatherProfile::WaterWaves]=125;
            selected->profile.values[WeatherProfile::WaterRefraction]=72;
            selected->profile.values[WeatherProfile::WaterTurbidity]=132;
            selected->profile.values[WeatherProfile::WaterReflection]=94;
            selected->profile.values[WeatherProfile::DetailTextures]=1;
            selected->profile.values[WeatherProfile::DetailRange]=17;
            selected->profile.values[WeatherProfile::DetailColor]=84;
            selected->profile.values[WeatherProfile::DetailNormal]=65;
            selected->profile.values[WeatherProfile::DetailGloss]=39;
            selected->profile.values[WeatherProfile::ParallaxMaps]=1;
            selected->profile.values[WeatherProfile::ObjectSteps]=18;
            selected->profile.values[WeatherProfile::ObjectRange]=13;
            selected->profile.values[WeatherProfile::ObjectHeight]=28;
            selected->profile.values[WeatherProfile::ObjectAO]=51;
            selected->profile.values[WeatherProfile::TerrainSteps]=15;
            selected->profile.values[WeatherProfile::TerrainRange]=21;
            selected->profile.values[WeatherProfile::TerrainHeight]=42;
            selected->profile.values[WeatherProfile::ColorGrading]=1;
            selected->profile.values[WeatherProfile::LutStrength]=65;
            selected->profile.values[WeatherProfile::LutFirst]=2;
            selected->profile.values[WeatherProfile::LutSecond]=1;
            selected->profile.values[WeatherProfile::LutBlend]=37;
            selected->profile.values[WeatherProfile::EyeAdaptation]=1;
            selected->profile.values[WeatherProfile::Exposure]=25;
            selected->profile.values[WeatherProfile::Bloom]=48;
            selected->profile.values[WeatherProfile::Metering]=76;
            selected->profile.values[WeatherProfile::BrightMs]=410;
            selected->profile.values[WeatherProfile::DarkMs]=1650;
            selected->profile.values[WeatherProfile::Occlusion]=1;
            selected->profile.values[WeatherProfile::AoStrength]=83;
            selected->profile.values[WeatherProfile::AoRadius]=27;
            selected->profile.values[WeatherProfile::AoRange]=35;
            selected->profile.values[WeatherProfile::SunContact]=65;
            selected->profile.values[WeatherProfile::ShaftMode]=3;
            selected->profile.values[WeatherProfile::ShaftLength]=113;
            selected->profile.values[WeatherProfile::ShaftRadius]=96;
            selected->profile.values[WeatherProfile::CycleWeather]=1;
            selected->profile.values[WeatherProfile::CycleRain]=65;
            selected->profile.values[WeatherProfile::CycleFog]=82;
            selected->profile.values[WeatherProfile::NightLight]=-40;
            selected->profile.wetPreset();
            selected->profile.values[WeatherProfile::PuddleGloss]=58;
            selected->profile.values[WeatherProfile::PuddleRipples]=84;
            selected->profile.values[WeatherProfile::ObjectGloss]=67;
            selected->profile.values[WeatherProfile::ObjectDrops]=42;
            selected->profile.values[WeatherProfile::ObjectRunoff]=81;
            selected->profile.values[WeatherProfile::SSRStrength]=85;
            selected->profile.values[WeatherProfile::SSRResolution]=75;
            selected->profile.values[WeatherProfile::SSRBlur]=17;
            selected->profile.values[WeatherProfile::SSRHistory]=62;
            selected->profile.values[WeatherProfile::Mist]=173;
            if (!selected->write(sample,false)) return false;
        }
        apply(0);
        if (!selected->importFrom(sample) || selected->profile.values[WeatherProfile::Mist]!=173 ||
            !selected->profile.values[WeatherProfile::WetMaterials] || selected->profile.values[WeatherProfile::PuddleGloss]!=58 ||
            selected->profile.values[WeatherProfile::PuddleRipples]!=84 ||
            selected->profile.values[WeatherProfile::ObjectGloss]!=67 || selected->profile.values[WeatherProfile::ObjectDrops]!=42 ||
            selected->profile.values[WeatherProfile::ObjectRunoff]!=81 ||
            selected->profile.values[WeatherProfile::SSRStrength]!=85 || selected->profile.values[WeatherProfile::SSRResolution]!=75 ||
            selected->profile.values[WeatherProfile::SSRBlur]!=17 || selected->profile.values[WeatherProfile::SSRHistory]!=62 ||
            !selected->profile.values[WeatherProfile::WaterOptics] || selected->profile.values[WeatherProfile::WaterWaves]!=125 ||
            selected->profile.values[WeatherProfile::WaterRefraction]!=72 || selected->profile.values[WeatherProfile::WaterTurbidity]!=132 ||
            selected->profile.values[WeatherProfile::WaterReflection]!=94 ||
            selected->profile.values[WeatherProfile::DetailTextures]!=1 ||
            selected->profile.values[WeatherProfile::DetailRange]!=17 ||
            selected->profile.values[WeatherProfile::DetailColor]!=84 ||
            selected->profile.values[WeatherProfile::DetailNormal]!=65 ||
            selected->profile.values[WeatherProfile::DetailGloss]!=39 ||
            selected->profile.values[WeatherProfile::ParallaxMaps]!=1 ||
            selected->profile.values[WeatherProfile::ObjectSteps]!=18 ||
            selected->profile.values[WeatherProfile::ObjectRange]!=13 ||
            selected->profile.values[WeatherProfile::ObjectHeight]!=28 ||
            selected->profile.values[WeatherProfile::ObjectAO]!=51 ||
            selected->profile.values[WeatherProfile::TerrainSteps]!=15 ||
            selected->profile.values[WeatherProfile::TerrainRange]!=21 ||
            selected->profile.values[WeatherProfile::TerrainHeight]!=42 ||
            selected->profile.values[WeatherProfile::ColorGrading]!=1 || selected->profile.values[WeatherProfile::LutStrength]!=65 ||
            selected->profile.values[WeatherProfile::LutFirst]!=2 || selected->profile.values[WeatherProfile::LutSecond]!=1 ||
            selected->profile.values[WeatherProfile::LutBlend]!=37 ||
            selected->profile.values[WeatherProfile::EyeAdaptation]!=1 || selected->profile.values[WeatherProfile::Exposure]!=25 ||
            selected->profile.values[WeatherProfile::Bloom]!=48 || selected->profile.values[WeatherProfile::Metering]!=76 ||
            selected->profile.values[WeatherProfile::BrightMs]!=410 || selected->profile.values[WeatherProfile::DarkMs]!=1650 ||
            selected->profile.values[WeatherProfile::Occlusion]!=1 || selected->profile.values[WeatherProfile::AoStrength]!=83 ||
            selected->profile.values[WeatherProfile::AoRadius]!=27 || selected->profile.values[WeatherProfile::AoRange]!=35 ||
            selected->profile.values[WeatherProfile::SunContact]!=65 || selected->profile.values[WeatherProfile::ShaftMode]!=3 ||
            selected->profile.values[WeatherProfile::ShaftLength]!=113 || selected->profile.values[WeatherProfile::ShaftRadius]!=96 ||
            selected->profile.values[WeatherProfile::CycleWeather]!=1 || selected->profile.values[WeatherProfile::CycleRain]!=65 ||
            selected->profile.values[WeatherProfile::CycleFog]!=82 || selected->profile.values[WeatherProfile::NightLight]!=-40) return false;
        selected->profile.values[WeatherProfile::CycleWeather]=0;
        const auto original=selected->profile;
        if (selected->importFrom(folder/"invalid.grw") ||
            memcmp(original.values,selected->profile.values,sizeof(original.values))) return false;
        if (again) selected->profile.values[WeatherProfile::Mist]=111;
        return true;
    }
    bool canQuit() {
        for (auto& item:drafts) {
            auto& state=item.second;
            if (!state.modified()) continue;
            int action=ELog.DlgMsg(mtConfirmation,mbYes|mbNo|mbCancel,"Save weather for %s?",item.first.stem().string().c_str());
            if (action==mrYes) {
                if (!state.write(state.file,true)) return false;
            } else if (action!=mrNo) return false;
        }
        return true;
    }
};
inline Environment environment;
}