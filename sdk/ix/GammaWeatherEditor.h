#pragma once
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unordered_map>
#include <vector>


namespace GammaSDK {
#include "../../engine/GammaWeatherProfile.inl"

inline const char* fields[] = {
#define FIELD(name, ...) #name,
#include "../../engine/GammaWeather.inc"
#undef FIELD
};
static_assert(std::size(fields)==WeatherProfile::Count);
inline const char* presets[] = {"Morning","Drizzle","Storm","Sunset","Marsh"};
inline constexpr size_t firstWeather = 0x10000;
inline constexpr size_t saveWeather = firstWeather + std::size(presets);

struct Environment {
    WeatherProfile profile;
    bool visible=false;
    std::filesystem::path file;
    Environment(){profile.preset(0);}

    bool selectScene(){
        auto* name=LTools->m_LastFileName.c_str();
        std::filesystem::path next;
        if(name && *name){
            // LevelEditor converts map paths to Windows-1251 on load.
            const int n=MultiByteToWideChar(1251,0,name,-1,nullptr,0);
            if(n>1){
                std::wstring decoded(n,L'\0');
                MultiByteToWideChar(1251,0,name,-1,decoded.data(),n);
                decoded.resize(n-1);
                next=decoded;
                if(_wcsicmp(next.extension().c_str(),L".level")==0)
                    next.replace_extension(L".grw");
                else next.clear();
            }
        }
        if(next!=file){
            file=next;
            profile.preset(0);
            if(!file.empty() && GetFileAttributesW(file.c_str())!=INVALID_FILE_ATTRIBUTES && !profile.read(file.c_str()))
                Msg("! Gamma SDK: invalid weather profile");
        }
        return !file.empty();
    }
    void save(){
        if(!selectScene())return;
        auto pending=file;
        pending+=L".writing";
        FILE* out=nullptr;
        if(_wfopen_s(&out,pending.c_str(),L"wbx")){
            Msg("! Gamma SDK: cannot create weather profile");
            return;
        }
        const unsigned signature=0x33575247;
        const bool written=fwrite(&signature,sizeof signature,1,out)==1 &&
            fwrite(profile.values,sizeof profile.values,1,out)==1;
        const bool closed=fclose(out)==0;
        WeatherProfile check;
        if(!written || !closed || !check.read(pending.c_str()) ||
           memcmp(check.values,profile.values,sizeof profile.values) ||
           !MoveFileExW(pending.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
            DeleteFileW(pending.c_str());
            Msg("! Gamma SDK: cannot publish weather profile");
        }
    }
};
inline Environment environment;

inline void menu(){
    ImGui::MenuItem("Gamma Ray Weather",nullptr,&environment.visible);
}

inline void draw(){
    auto& state=environment;
    if(!state.visible)return;
    const bool active=state.selectScene();
    ImGui::SetNextWindowSize(ImVec2(480,540),ImGuiCond_FirstUseEver);
    if(ImGui::Begin("Gamma Ray Weather",&state.visible)){
        ImGui::BeginDisabled(!active);
        if(ImGui::BeginCombo("Preset","Select preset")){
            for(int i=0;i<int(std::size(presets));++i)
                if(ImGui::Selectable(presets[i]))state.profile.preset(i);
            ImGui::EndCombo();
        }
        if(ImGui::Button("Save profile"))state.save();
        ImGui::SameLine();
        if(ImGui::Button("Reload") && !state.profile.read(state.file.c_str()))
            Msg("! Gamma SDK: cannot read weather profile");
        using P=WeatherProfile;
        auto group=[&](const char* label,int first,int end){
            if(!ImGui::CollapsingHeader(label))return;
            for(int i=first;i<end;++i)
                ImGui::SliderInt(fields[i],&state.profile.values[i],P::schema[i][0],P::schema[i][1],"%d",ImGuiSliderFlags_AlwaysClamp);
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
    else environment.profile.preset(int(id-firstWeather));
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
