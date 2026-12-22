#pragma once
#include "GammaWeatherPreset.h"
#include "GammaHistory.h"

namespace GammaSDK {
inline const char* fields[] = {
#define FIELD(name, ...) #name,
#include "../../engine/GammaWeather.inc"
#undef FIELD
};
static_assert(std::size(fields)==WeatherProfile::Count);
inline const char* presets[] = {"Morning","Drizzle","Storm","Sunset","Marsh"};
inline void drawWeatherProperties(){
    auto& state=environment;

    const bool active=state.selectScene();
    WeatherDraft unbound;
    auto& draft=active?*state.selected:unbound;
    const auto before=std::make_pair(draft.profile,draft.enabled);

    {
        ImGui::BeginDisabled(!active || draft.invalid);
        if(ImGui::BeginCombo("Preset","Select preset")){
            for(int i=0;i<int(std::size(presets));++i)
                if(ImGui::Selectable(presets[i]))state.apply(i);
            ImGui::EndCombo();
        }
        if(ImGui::Button("Import preset")) {
            xr_string name;
            if(EFS.GetOpenName("$gre_presets$",name,false,nullptr,-1,"*.grw") && !draft.importFrom(name.c_str()))
                Msg("! GRE: rejected weather preset");
        }
        ImGui::SameLine();
        if(ImGui::Button("Export preset")) {
            xr_string name;
            if(EFS.GetSaveName("$gre_presets$",name,nullptr,-1,"*.grw")) {
                fs::path target=name.c_str();
                if(target.extension().empty()) target+=L".grw";
                if(!draft.write(target,false)) Msg("! GRE: could not export weather preset");
            }
        }
        if(ImGui::Button("Save profile"))state.save();
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!active);
        ImGui::SameLine();
        if(ImGui::Button("Reload") && !draft.load(draft.file))
            Msg("! Gamma SDK: cannot read weather profile");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!active || draft.invalid);
        using P=WeatherProfile;
        auto group=[&](const char* label,int first,int end){
            if(!ImGui::CollapsingHeader(label))return;
            for(int i=first;i<end;++i)
                if(ImGui::SliderInt(fields[i],&draft.profile.values[i],P::schema[i][0],P::schema[i][1],i==P::Exposure?"%d / 100 EV":i==P::Bloom?"%d%%":"%d",ImGuiSliderFlags_AlwaysClamp)) draft.enabled=true;
        };
        auto& values=draft.profile.values;
        bool useCycle=values[P::CycleWeather]!=0;
        if(ImGui::Checkbox("Use level weather cycle",&useCycle)){
            values[P::CycleWeather]=useCycle;
            draft.enabled=true;
        }
        if(useCycle){
            auto adjust=[&](const char* name,int i){
                if(ImGui::SliderInt(name,&values[i],P::schema[i][0],P::schema[i][1],"%d%%",ImGuiSliderFlags_AlwaysClamp))
                    draft.enabled=true;
            };
            adjust("Precipitation",P::CycleRain);
            adjust("Fog density",P::CycleFog);
            adjust("Night brightness adjustment",P::NightLight);
        }else group("Sun and sky",P::Azimuth,P::Exposure);
        group("Camera",P::Exposure,P::Haze);
        if(!useCycle)group("Fog",P::Haze,P::Shafts);
        if(ImGui::CollapsingHeader("Sun shafts")){
            auto& v=draft.profile.values;
            if(ImGui::Combo("Mode##shafts",&v[P::ShaftMode],shaftModes,IM_ARRAYSIZE(shaftModes)))draft.enabled=true;
            auto slider=[&](const char* label,int key){
                if(ImGui::SliderInt(label,&v[key],P::schema[key][0],P::schema[key][1],"%d%%",ImGuiSliderFlags_AlwaysClamp))draft.enabled=true;
            };
            if(!useCycle)slider("Strength##shafts",P::Shafts);
            ImGui::BeginDisabled(v[P::ShaftMode]!=1 && v[P::ShaftMode]!=3);
            slider("Screen length",P::ShaftLength);
            slider("Screen radius",P::ShaftRadius);
            ImGui::EndDisabled();
        }
        if(!useCycle){
            group("Wind and particles",P::Heading,P::Wet);
            group("Surface and cloud layers",P::Wet,P::BeamX);
        }else group("Particles",P::Leaves,P::Wet);
        group("Local atmosphere",P::BeamX,P::StartHour);
        if(!useCycle)group("Day cycle and fronts",P::StartHour,P::LampX);
        group("Local lights",P::LampX,P::WetMaterials);
        auto surfaceGroup=[&](const char* title,const char* toggle,int first,int end){
            if(!ImGui::CollapsingHeader(title))return;
            if(first==P::WetMaterials && ImGui::Button("Wet surfaces preset")){
                draft.profile.wetPreset();
                draft.enabled=true;
            }
            bool use=values[first]!=0;
            if(ImGui::Checkbox(toggle,&use)){
                values[first]=use;
                draft.enabled=true;
            }
            ImGui::BeginDisabled(!use);
            static constexpr const char* labels[]={
#define WET_FIELD(name,label) label,
#include "../../engine/GammaWetFields.inc"
#undef WET_FIELD
            };
            static_assert(std::size(labels)==P::Count-P::WetMaterials);
            auto units=[](int i){
                if(i==P::AoRadius)return "%d cm";
                if(i==P::AoRange||i==P::ObjectRange||i==P::TerrainRange||i==P::DetailRange)return "%d m";
                if(i==P::BrightMs||i==P::DarkMs)return "%d ms";
                if(i==P::LutFirst||i==P::LutSecond)return "%d";
                if(i==P::ObjectSteps||i==P::TerrainSteps)return "%d";
                if(i==P::ObjectHeight||i==P::TerrainHeight)return "%d / 1000 UV";
                return "%d%%";
            };
            for(int i=first+1;i<end;++i)
                if(ImGui::SliderInt(labels[i-P::WetMaterials],&values[i],P::schema[i][0],P::schema[i][1],units(i),ImGuiSliderFlags_AlwaysClamp))draft.enabled=true;
            ImGui::EndDisabled();
        };
        surfaceGroup("Wet materials","Override surface settings",P::WetMaterials,P::WaterOptics);
        surfaceGroup("Water","Override water optics",P::WaterOptics,P::DetailTextures);
        surfaceGroup("Object detail textures","Override object details",P::DetailTextures,P::ParallaxMaps);
        surfaceGroup("Parallax mapping","Override parallax settings",P::ParallaxMaps,P::ColorGrading);
        surfaceGroup("Color grading","Override color grading",P::ColorGrading,P::EyeAdaptation);
        surfaceGroup("Eye adaptation","Override R4 eye adaptation",P::EyeAdaptation,P::Occlusion);
        surfaceGroup("Occlusion","Override R4 occlusion",P::Occlusion,P::ShaftMode);
        ImGui::EndDisabled();
    }
    if (active && !draft.invalid && (before.second!=draft.enabled ||
        memcmp(before.first.values,draft.profile.values,sizeof(draft.profile.values)))) {
        history.edit(&draft,0,before,std::make_pair(draft.profile,draft.enabled),[target=&draft](const auto& edit){
            target->profile=edit.first;
            target->enabled=edit.second;
        },ImGui::IsAnyItemActive(),History::Kind::Environment);
    }
}

}
