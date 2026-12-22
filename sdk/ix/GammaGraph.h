#pragma once
#include "GammaIdentity.h"
#include "GammaPublication.h"
#include "GammaWeatherPreset.h"
#include <map>
#include <set>
#include <fstream>

namespace GammaSDK::BP {
// Pin keys are part of the format. Array order affects layout only.
// Pin ids in ImNodes are encoded per document, never exported as object IDs.
enum class Type { Flow, Number, Flag, Object };
struct Port { int key; const char* title; Type type; bool out; };
struct Op {
    const char* category;
    const char* id;
    const char* title;
    std::vector<Port> pins;
    const char* parameter=nullptr;
    int initial=0,low=0,high=0;
    const char* resource=nullptr;
    const Port* pin(int key) const {
        for (const auto& p:pins) if (p.key==key) return &p;
        return nullptr;
    }
};
inline const Port enter{1,"In",Type::Flow,false},next{2,"Next",Type::Flow,true};
inline const std::vector<Op> catalog={
    {"Flow","start","On start",{{2,"Start",Type::Flow,true}}},
    {"Flow","branch","Branch",{enter,{3,"Condition",Type::Flag,false},
        {2,"True",Type::Flow,true},{4,"False",Type::Flow,true}}},
    {"Values","number","Integer",{{2,"Value",Type::Number,true}},"Value",1,-86400,86400},
    {"Values","flag","Boolean",{{2,"Value",Type::Flag,true}},"Value",1,0,1},
    {"Values","less","Less than",{{1,"A",Type::Number,false},{3,"B",Type::Number,false},{2,"A < B",Type::Flag,true}}},
    {"Time","hour","Game hour",{{2,"Hour",Type::Number,true}}},
    {"Time","advance","Advance time",{enter,next,{3,"Minutes",Type::Number,false}},"Minutes",60,0,1440},
    {"Time","delay","Delay",{enter,next,{3,"Game seconds",Type::Number,false}},"Game seconds",30,1,86400},
    {"Variables","get","Get integer",{{2,"Value",Type::Number,true}},"Slot",1,1,64},
    {"Variables","set","Set integer",{enter,next,{3,"Value",Type::Number,false}},"Slot",1,1,64},
    {"Functions","function","Function",{{2,"Body",Type::Flow,true}},"Function",1,1,64},
    {"Functions","call","Call function",{enter,next},"Function",1,1,64},
    {"Objects","actor","Player",{{2,"Object",Type::Object,true}}},
    {"Objects","story","Story object",{{2,"Object",Type::Object,true}},"Story ID",1,0,65534},
    {"Objects","owner","Owner",{{1,"Item",Type::Object,false},{2,"Owner",Type::Object,true}}},
    {"Objects","alive","Is alive",{{1,"Object",Type::Object,false},{2,"Alive",Type::Flag,true}}},
    {"Objects","near","Enter radius",{enter,next,{3,"Object",Type::Object,false}},"Radius (m)",8,1,500,""},
#define WET_FIELD(name,label) \
    {WeatherProfile::name>=WeatherProfile::CycleWeather?"Weather":(WeatherProfile::name==WeatherProfile::Shafts||WeatherProfile::name>=WeatherProfile::ShaftMode)?"Sun shafts":WeatherProfile::name>=WeatherProfile::Occlusion?"Occlusion":(WeatherProfile::name>=WeatherProfile::EyeAdaptation||WeatherProfile::name==WeatherProfile::Exposure||WeatherProfile::name==WeatherProfile::Bloom)?"Camera":WeatherProfile::name>=WeatherProfile::ColorGrading?"Color grading":WeatherProfile::name>=WeatherProfile::ParallaxMaps?"Parallax":WeatherProfile::name>=WeatherProfile::DetailTextures?"Details":WeatherProfile::name>=WeatherProfile::WaterOptics?"Water":"Ground","surface_" #name,label,{enter,next,{3,"Value",Type::Number,false}}, \
        WeatherProfile::name==WeatherProfile::ShaftMode?"Mode":WeatherProfile::schema[WeatherProfile::name][1]==1?"Enabled":WeatherProfile::name==WeatherProfile::AoRadius?"Centimeters":WeatherProfile::name==WeatherProfile::Exposure?"EV / 100":(WeatherProfile::name==WeatherProfile::BrightMs||WeatherProfile::name==WeatherProfile::DarkMs)?"Milliseconds":(WeatherProfile::name==WeatherProfile::LutFirst||WeatherProfile::name==WeatherProfile::LutSecond)?"Index":(WeatherProfile::name==WeatherProfile::AoRange||WeatherProfile::name==WeatherProfile::DetailRange||WeatherProfile::name==WeatherProfile::ObjectRange||WeatherProfile::name==WeatherProfile::TerrainRange)?"Meters": \
        (WeatherProfile::name==WeatherProfile::ObjectSteps||WeatherProfile::name==WeatherProfile::TerrainSteps)?"Steps": \
        (WeatherProfile::name==WeatherProfile::ObjectHeight||WeatherProfile::name==WeatherProfile::TerrainHeight)?"UV / 1000":"Percent", \
        WeatherProfile::schema[WeatherProfile::name][1]==1?1:WeatherProfile::schema[WeatherProfile::name][2], \
        WeatherProfile::schema[WeatherProfile::name][0],WeatherProfile::schema[WeatherProfile::name][1]},
    WET_FIELD(Shafts,"Sun shaft strength")
    WET_FIELD(Exposure,"Exposure compensation")
    WET_FIELD(Bloom,"Bloom strength")
#include "../../engine/GammaWetFields.inc"
#undef WET_FIELD
    {"Weather","weather_cycle","Set weather cycle",{enter,next,{4,"Unavailable",Type::Flow,true}},"Immediate",0,0,1,"default_clear"},
    {"Surfaces","reset_surface","Restore surface settings",{enter,next}},
    {"Effects","sound","Play 3D sound",{enter,next,{3,"Object",Type::Object,false}},nullptr,0,0,0,"anomaly\\electra_blast1"},
    {"Effects","particle","Play particles",{enter,next,{3,"Object",Type::Object,false}},nullptr,0,0,0,"anomaly2\\electra2_blast"}
};
struct Node {
    int id;
    const Op* op;
    int x,y,value;
    std::string reference;
    float pos[3]{};
    bool area() const { return !strcmp(op->id,"near"); }
    int pin(int key) const { return id*16+key; }
};
using Edge=std::pair<int,int>;
using Json=nlohmann::json;
struct Graph {
    std::string guid;
    int serial=0;
    std::map<int,Node> nodes;
    std::vector<Edge> edges;
    static constexpr int capacity=512;
    static const Op* lookup(const std::string& id) {
        for (const auto& op:catalog) if (op.id==id) return &op;
        return nullptr;
    }
    static Graph create() {
        Graph graph;
        char buf[40];
        auto id=generate_guid();
        graph.guid=generate_guid(id,buf,sizeof(buf));
        graph.add("start",48,96);
        return graph;
    }
    int add(const std::string& name,int x,int y) {
        const auto* op=lookup(name);
        if (!op || nodes.size()>=capacity || serial>=1000000) return 0;
        if (name=="start") for (auto& [i,n]:nodes) if (op==n.op) return 0;
        const int id=++serial;
        nodes.emplace(id,Node{id,op,x,y,op->initial,op->resource?op->resource:""});
        return id;
    }
    const Port* find(int id) const {
        const auto it=nodes.find(id/16);
        return it==nodes.end()?nullptr:it->second.op->pin(id%16);
    }
    bool path(int from,int to) const {
        std::set<int> seen;
        std::vector<int> queue{from};
        while (!queue.empty()) {
            int id=queue.back(); queue.pop_back();
            if (id==to) return true;
            if (!seen.insert(id).second) continue;
            for (auto [a,b]:edges) if (a/16==id) queue.push_back(b/16);
        }
        return false;
    }
    bool connect(int a,int b) {
        auto* out=find(a);
        auto* in=find(b);
        if (!out || !in || out->out==in->out || out->type!=in->type) return false;
        if (!out->out) std::swap(a,b);
        for (auto [src,dst]:edges)
            if (b==dst || (src==a && out->type==Type::Flow)) return false;
        if (path(b/16,a/16)) return false;
        edges.emplace_back(a,b);
        return true;
    }
    void erase(int id) {
        nodes.erase(id);
        edges.erase(std::remove_if(edges.begin(),edges.end(),[id](Edge e){
            return e.first/16==id || e.second/16==id;
        }),edges.end());
    }
    std::string encode() const {
        Json records=Json::array();
        for (auto& [id,n]:nodes) {
            Json v={{"id",id},{"op",n.op->id},{"x",n.x},{"y",n.y},{"value",n.value}};
            if (n.op->resource) v["ref"]=n.reference;
            if (n.area()) v["origin"]={n.pos[0],n.pos[1],n.pos[2]};
            records.push_back(std::move(v));
        }
        return Json({{"format",1},{"id",guid},{"serial",serial},{"nodes",records},{"edges",edges}}).dump(2)+"\n";
    }
    static bool read(const fs::path& path,Graph& dst) {
        std::error_code ec;
        if (fs::file_size(path,ec)>1024*1024 || ec) return false;
        std::ifstream input(path,std::ios::binary);
        if (!input) return false;
        auto j=Json::parse(input,nullptr,false);
        if (!j.is_object() || j.size()!=5 || j["format"]!=1 || !j["id"].is_string() ||
            !j["serial"].is_number_integer() || j["serial"]<0 || j["serial"]>1000000 ||
            !j["nodes"].is_array() || j["nodes"].size()>capacity ||
            !j["edges"].is_array() || j["edges"].size()>capacity*3) return false;
        Graph g;
        g.guid=j["id"].get<std::string>();
        xrGUID uuid{};
        if (!parseId(uuid,g.guid.c_str()) || g.guid.size()!=36) return false;
        g.serial=j["serial"].get<int>();
        for (auto& v:j["nodes"]) {
            if (!v.is_object() || !v["op"].is_string()) return false;
            auto op=lookup(v["op"].get<std::string>());
            if (!op || v.size()!=5+(op->resource?1:0)+(!strcmp(op->id,"near")?1:0)) return false;
            for (auto key:{"id","x","y","value"})
                if (!v[key].is_number_integer() || v[key]<-1000000 || v[key]>1000000) return false;
            int id=v["id"].get<int>(),value=v["value"].get<int>();
            if (id<=0 || id>g.serial || value<op->low || value>op->high ||
                !g.nodes.emplace(id,Node{id,op,v["x"].get<int>(),v["y"].get<int>(),value}).second) return false;
            auto& node=g.nodes.at(id);
            if (op->resource) {
                if (!v["ref"].is_string()) return false;
                node.reference=v["ref"].get<std::string>();
                if (node.reference.size()>127) return false;
            }
            if (node.area()) {
                if (!v["origin"].is_array() || v["origin"].size()!=3) return false;
                int index=0;
                for (auto& axis:v["origin"]) {
                    if (!axis.is_number() || axis< -1000000 || axis>1000000) return false;
                    node.pos[index++]=axis.get<float>();
                }
            }
        }
        for (auto& e:j["edges"]) {
            if (!e.is_array() || e.size()!=2) return false;
            for (auto& pin:e) if (!pin.is_number_integer() || pin<1 || pin>16000015) return false;
            if (!g.connect(e[0].get<int>(),e[1].get<int>())) return false;
        }
        dst=std::move(g);
        return true;
    }
};
}
