#pragma once
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unordered_map>
#include <vector>


#include "GammaWeatherFields.h"

namespace GammaSDK {

inline constexpr size_t firstWeather = 0x10000;
inline constexpr size_t saveWeather = firstWeather + std::size(presets);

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
