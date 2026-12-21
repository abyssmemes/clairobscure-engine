#pragma once
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unordered_map>
#include <vector>


#include "GammaWeatherPreset.h"

namespace GammaSDK {

inline const char* fields[] = {
#define FIELD(name, ...) #name,
#include "../../engine/GammaWeather.inc"
#undef FIELD
};
static_assert(std::size(fields)==WeatherProfile::Count);
inline const char* presets[] = {"Morning","Drizzle","Storm","Sunset","Marsh"};
inline constexpr size_t firstWeather = 0x10000;
inline constexpr size_t saveWeather = firstWeather + std::size(presets);

inline void menu(){
    ImGui::MenuItem("Gamma Ray Weather",nullptr,&environment.visible);
}

inline void draw(){
    auto& state=environment;
    if(!state.visible)return;
    const bool active=state.selectScene();
    WeatherDraft unbound;
    auto& draft=active?*state.selected:unbound;
    ImGui::SetNextWindowSize(ImVec2(480,540),ImGuiCond_FirstUseEver);
    if(ImGui::Begin("Gamma Ray Weather",&state.visible)){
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
                if(ImGui::SliderInt(fields[i],&draft.profile.values[i],P::schema[i][0],P::schema[i][1],"%d",ImGuiSliderFlags_AlwaysClamp)) draft.enabled=true;
        };
        group("Sun and sky",P::Azimuth,P::Exposure);
        group("Camera",P::Exposure,P::Haze);
        group("Fog and shafts",P::Haze,P::Heading);
        group("Wind and particles",P::Heading,P::Wet);
        group("Surface and cloud layers",P::Wet,P::BeamX);
        group("Local atmosphere",P::BeamX,P::StartHour);
        group("Day cycle and fronts",P::StartHour,P::LampX);
        group("Local lights",P::LampX,P::Count);
        ImGui::EndDisabled();
    }
    ImGui::End();
}

inline void registerWeather(xr_vector<MacroNodeTypes>& commands){
    for(size_t i=0;i<std::size(presets);++i){
        xr_string label="Gamma Weather - ";
        label+=presets[i];
        commands.push_back({label,firstWeather+i,MacroType::eVoid});
    }
    commands.push_back({"Gamma Weather - Save profile",saveWeather,MacroType::eVoid});
}

inline bool weatherCommand(size_t id){
    if(id<firstWeather || id>saveWeather)return false;
    if(!environment.selectScene()){
        Msg("! Gamma SDK: weather requires a saved level");
        return true;
    }
    if(id==saveWeather)environment.save();
    else environment.apply(int(id-firstWeather));
    return true;
}

template<class Nodes,class Links>
void removeNode(Nodes& nodes,Links& links,int id){
    const auto it=std::find_if(nodes.begin(),nodes.end(),[&](auto* n){return int(n->NodeID)==id;});
    if(it==nodes.end())return;
    auto* victim=*it;
    nodes.erase(it);
    for(auto* node:nodes){
        for(auto* list:{&node->InNodes,&node->OutNodes})
            list->erase(std::remove(list->begin(),list->end(),victim),list->end());
    }
    auto touches=[&](int pin){return pin==int(victim->ContactLinkIn.ID) || pin==int(victim->ContactLinkOut.ID);};
    links.erase(std::remove_if(links.begin(),links.end(),[&](auto link){return touches(link.first)||touches(link.second);}),links.end());
    xr_delete(victim);
}

// Validate the entire reachable macro before executing any side effects.
template<class Nodes,class Execute>
void run(const Nodes& nodes,Execute execute){
    if(nodes.empty())return;
    std::unordered_map<INodeUnknown*,size_t> pending;
    std::vector<INodeUnknown*> order{nodes.front()};
    pending.emplace(nodes.front(),0);
    for(size_t i=0;i<order.size();++i){
        for(auto* next:order[i]->OutNodes){
            auto result=pending.emplace(next,0);
            if(result.second)order.push_back(next);
            ++result.first->second;
        }
    }
    const size_t total=order.size();
    order.clear();
    if(!pending[nodes.front()])order.push_back(nodes.front());
    for(size_t i=0;i<order.size();++i)
        for(auto* next:order[i]->OutNodes)
            if(!--pending[next])order.push_back(next);
    if(order.size()!=total){
        Msg("! Gamma SDK: cyclic macro");
        return;
    }
    for(auto* node:order)execute(static_cast<CNodeMacro*>(node));
}
}
