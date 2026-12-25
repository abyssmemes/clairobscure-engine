#pragma once
#include "GammaIdentity.h"
#include "GammaPublication.h"
#include <map>
#include <set>
#include <fstream>
#include <sstream>

// Graphs of nodes. What nodes there are is written in sdk/nodes/base.txt and in rawdata/blueprints/nodes of a project.
namespace GammaSDK::BP {
using Json=nlohmann::json;
struct Port {
    std::string name,type,initial;
    bool out=false,wired=true;      // without a wire it is only a value in the node
    std::vector<std::string> choices;
    bool flow() const { return type=="flow"; }
};
struct Op {
    std::string id,group,title,words,about;
    std::vector<Port> pins;         // inputs first
    std::string run,is,on,take,when;
    std::vector<std::string> args;
    int of=0;
    bool event() const { return !on.empty() || !when.empty(); }
    bool step() const { return event() || !run.empty(); }
    int pin(const std::string& name,bool out) const {
        for (int i=0;i<int(pins.size());++i) if (pins[i].out==out && pins[i].name==name) return i;
        return -1;
    }
};
inline std::string trim(std::string s) {
    const auto a=s.find_first_not_of(" \t\r"),b=s.find_last_not_of(" \t\r");
    return a==std::string::npos?std::string():s.substr(a,b-a+1);
}
class Catalog {
    std::vector<std::unique_ptr<Op>> all;
    std::map<std::string,Op*> byId;
    static std::vector<std::string> split(const std::string& s,char by) {
        std::vector<std::string> out;
        std::string part;
        int depth=0;
        for (char c:s) {
            if (c=='(') ++depth;
            if (c==')') --depth;
            if (c==by && !depth) { out.push_back(trim(part)); part.clear(); }
            else part+=c;
        }
        if (!trim(part).empty()) out.push_back(trim(part));
        return out;
    }
    static Port port(std::string s,bool out) {
        Port p;
        p.out=out;
        if (s[0]=='>') { p.name=s; p.type="flow"; return p; }
        if (s[0]=='!') { p.wired=false; s.erase(0,1); }
        const auto eq=s.find('=');
        // the signs of a choice may hold "=" themselves
        if (eq!=std::string::npos && s.find('(')==std::string::npos) { p.initial=s.substr(eq+1); s.resize(eq); }
        const auto colon=s.find(':');
        p.name=s.substr(0,colon);
        p.type=colon==std::string::npos?p.name:s.substr(colon+1);
        if (p.type.compare(0,7,"choice(")==0) {
            p.choices=split(p.type.substr(7,p.type.size()-8),'|');
            p.type="choice";
            if (!p.choices.empty()) p.initial=p.choices[0];
        }
        if (p.initial.empty() && p.type=="number") p.initial="0";
        if (p.initial.empty() && p.type=="flag") p.initial="false";
        return p;
    }
    void read(const fs::path& path) {
        std::ifstream input(path);
        std::string line;
        Op* op=nullptr;
        while (std::getline(input,line)) {
            line=trim(line);
            if (line.empty() || line[0]=='#') continue;
            if (line[0]=='[') {
                const auto end=line.find(']');
                if (end==std::string::npos) continue;
                const auto id=line.substr(1,end-1);
                auto rest=line.substr(end+1);
                auto& slot=byId[id];
                if (!slot) { all.push_back(std::make_unique<Op>()); slot=all.back().get(); }
                *slot=Op{};     // a project may replace a node
                op=slot;
                op->id=id;
                const auto bar=rest.find('|');
                if (bar!=std::string::npos) { op->words=trim(rest.substr(bar+1)); rest.resize(bar); }
                const auto slash=rest.find('/');
                op->group=trim(rest.substr(0,slash));
                op->title=slash==std::string::npos?id:trim(rest.substr(slash+1));
                continue;
            }
            const auto colon=line.find(':');
            if (!op || colon==std::string::npos) continue;
            const auto key=line.substr(0,colon),value=trim(line.substr(colon+1));
            if (key=="about") op->about=value;
            else if (key=="in" || key=="out") { for (auto& s:split(value,',')) op->pins.push_back(port(s,key=="out")); }
            else if (key=="run") op->run=value;
            else if (key=="is") op->is=value;
            else if (key=="take") op->take=value;
            else if (key=="when") op->when=value;
            else if (key=="of") op->of=atoi(value.c_str());
            else if (key=="on") {
                const auto open=value.find('(');
                op->on=value.substr(0,open);
                if (open!=std::string::npos) op->args=split(value.substr(open+1,value.rfind(')')-open-1),',');
            }
        }
    }
    Catalog() {
        string_path root;
        FS.update_path(root,"$gre_nodes$","base.txt");
        read(root);
        std::error_code ec;
        for (fs::directory_iterator it(fs::current_path(ec)/"rawdata"/"blueprints"/"nodes",ec),end;!ec && it!=end;it.increment(ec))
            if (it->path().extension()==".txt") read(it->path());
        if (all.empty()) Msg("! GRE Blueprint: no nodes in %s",root);
    }
public:
    static Catalog& get() { static Catalog c; return c; }
    void more(const fs::path& file) { read(file); } // nodes of an extension
    const Op* find(const std::string& id) const { const auto it=byId.find(id); return it==byId.end()?nullptr:it->second; }
    const std::vector<std::unique_ptr<Op>>& ops() const { return all; }
};
struct Variable { std::string name,type,value; };
inline const std::vector<std::string> kinds={"world","person","beast","section","name"};
inline const std::vector<std::string> variableTypes={"number","flag","text","object","place"};
struct Node {
    int id;
    const Op* op;
    int x=0,y=0;
    std::map<std::string,std::string> values;
    std::string value(const std::string& name) const {
        const auto it=values.find(name);
        if (it!=values.end()) return it->second;
        const int i=op->pin(name,false);
        return i<0?std::string():op->pins[i].initial;
    }
    int pin(int index) const { return id*64+index; }
};
struct Edge {
    int from; std::string out; int to; std::string in;
    bool operator==(const Edge& e) const { return from==e.from && to==e.to && out==e.out && in==e.in; }
};
struct Graph {
    std::string guid,kind="world",name;
    int serial=0;
    std::vector<Variable> vars;
    std::map<int,Node> nodes;
    std::vector<Edge> edges;
    static constexpr int capacity=2000;
    static Graph create() {
        Graph g;
        char buf[40];
        const auto id=generate_guid();
        g.guid=generate_guid(id,buf,sizeof(buf));
        g.add("start",80,120);
        return g;
    }
    const Variable* variable(const std::string& wanted) const {
        for (auto& v:vars) if (v.name==wanted) return &v;
        return nullptr;
    }
    int add(const std::string& id,int x,int y) {
        const auto* op=Catalog::get().find(id);
        if (!op || nodes.size()>=capacity || serial>=10000000) return 0;
        ++serial;
        nodes.emplace(serial,Node{serial,op,x,y});
        return serial;
    }
    const Port* find(int pin) const {
        const auto it=nodes.find(pin/64);
        const int i=pin%64;
        return it==nodes.end() || i>=int(it->second.op->pins.size())?nullptr:&it->second.op->pins[i];
    }
    const Edge* into(int node,const std::string& in) const {
        for (auto& e:edges) if (e.to==node && e.in==in) return &e;
        return nullptr;
    }
    const Edge* outOf(int node,const std::string& out) const {
        for (auto& e:edges) if (e.from==node && e.out==out) return &e;
        return nullptr;
    }
    // Everything can be shown as text, and an object stands in for its place
    static bool fits(const std::string& from,const std::string& to) {
        return from==to || to=="text" && from!="flow" || to=="place" && from=="object";
    }
    bool leads(int from,int to) const {
        std::set<int> seen;
        std::vector<int> queue{from};
        while (!queue.empty()) {
            const int id=queue.back(); queue.pop_back();
            if (id==to) return true;
            if (!seen.insert(id).second) continue;
            for (auto& e:edges) if (e.from==id && e.out[0]!='>') queue.push_back(e.to);
        }
        return false;
    }
    // A new wire takes the place of the old one, as in Unreal
    bool connect(int a,int b) {
        auto *out=find(a),*in=find(b);
        if (!out || !in || out->out==in->out) return false;
        if (!out->out) { std::swap(a,b); std::swap(out,in); }
        if (!in->wired || !fits(out->type,in->type) || a/64==b/64 && !out->flow()) return false;
        if (!out->flow() && leads(b/64,a/64)) return false;
        const Edge e{a/64,out->name,b/64,in->name};
        const bool flow=out->flow();
        edges.erase(std::remove_if(edges.begin(),edges.end(),[&](const Edge& o){
            return flow?o.from==e.from && o.out==e.out:o.to==e.to && o.in==e.in;
        }),edges.end());
        edges.push_back(e);
        return true;
    }
    void erase(int id) {
        nodes.erase(id);
        edges.erase(std::remove_if(edges.begin(),edges.end(),[id](const Edge& e){ return e.from==id || e.to==id; }),edges.end());
    }
    static Json wire(const Edge& e) { return Json::array({e.from,e.out,e.to,e.in}); }
    static Json record(const Node& n) {
        Json v={{"id",n.id},{"op",n.op->id},{"x",n.x},{"y",n.y}};
        if (!n.values.empty()) v["values"]=n.values;
        return v;
    }
    std::string encode() const {
        Json list=Json::array(),wires=Json::array(),v=Json::array();
        for (auto& [id,n]:nodes) list.push_back(record(n));
        for (auto& e:edges) wires.push_back(wire(e));
        for (auto& x:vars) v.push_back({{"name",x.name},{"type",x.type},{"value",x.value}});
        return Json({{"format",2},{"id",guid},{"serial",serial},{"of",{{"kind",kind},{"name",name}}},
            {"vars",v},{"nodes",list},{"edges",wires}}).dump(1,'\t',false,Json::error_handler_t::replace)+"\n";
    }
    static bool number(const Json& v,int low,int high) { return v.is_number_integer() && v>=low && v<=high; }
    // move: numbers of pasted nodes become new ones
    bool take(const Json& list,const Json& wires,std::map<int,int>* move=nullptr,int shift=0) {
        if (!list.is_array() || !wires.is_array() || nodes.size()+list.size()>capacity) return false;
        for (auto& v:list) {
            if (!v.is_object() || !v.contains("op") || !v["op"].is_string() || !v.contains("id") || !number(v["id"],1,10000000)) return false;
            const auto* op=Catalog::get().find(v["op"].get<std::string>());
            if (!op) { Msg("! GRE Blueprint: no node %s",v["op"].get<std::string>().c_str()); return false; }
            int id=v["id"].get<int>();
            if (move) { (*move)[id]=++serial; id=serial; }
            if (id>serial) return false;
            Node n{id,op};
            if (v.contains("x") && number(v["x"],-1000000,1000000)) n.x=v["x"].get<int>()+shift;
            if (v.contains("y") && number(v["y"],-1000000,1000000)) n.y=v["y"].get<int>()+shift;
            if (v.contains("values") && v["values"].is_object()) for (auto& [key,value]:v["values"].items())
                if (op->pin(key,false)>=0) n.values[key]=value.is_string()?value.get<std::string>():value.dump();
            if (!nodes.emplace(id,std::move(n)).second) return false;
        }
        for (auto& e:wires) {
            if (!e.is_array() || e.size()!=4 || !e[0].is_number_integer() || !e[1].is_string() || !e[2].is_number_integer() || !e[3].is_string()) return false;
            int a=e[0].get<int>(),b=e[2].get<int>();
            if (move) { if (!move->count(a) || !move->count(b)) continue; a=move->at(a); b=move->at(b); }
            const auto x=nodes.find(a),y=nodes.find(b);
            if (x==nodes.end() || y==nodes.end()) return false;
            const int i=x->second.op->pin(e[1].get<std::string>(),true),j=y->second.op->pin(e[3].get<std::string>(),false);
            // a pin that is no more in the node loses only its wire
            if (i<0 || j<0 || !connect(x->second.pin(i),y->second.pin(j)))
                Msg("! GRE Blueprint: wire %d.%s - %d.%s is left out",a,e[1].get<std::string>().c_str(),b,e[3].get<std::string>().c_str());
        }
        return true;
    }
    static bool read(const fs::path& path,Graph& dst) {
        std::error_code ec;
        if (fs::file_size(path,ec)>4*1024*1024 || ec) return false;
        std::ifstream input(path,std::ios::binary);
        if (!input) return false;
        const auto j=Json::parse(input,nullptr,false);
        if (!j.is_object() || j.value("format",0)!=2 || !j.contains("id") || !j["id"].is_string() || !j.contains("serial") ||
            !number(j["serial"],0,10000000) || !j.contains("nodes") || !j.contains("edges")) return false;
        Graph g;
        g.guid=j["id"].get<std::string>();
        xrGUID uuid{};
        if (!parseId(uuid,g.guid.c_str()) || g.guid.size()!=36) return false;
        g.serial=j["serial"].get<int>();
        if (j.contains("of") && j["of"].is_object()) {
            g.kind=j["of"].value("kind","world");
            g.name=j["of"].value("name","");
            if (std::find(kinds.begin(),kinds.end(),g.kind)==kinds.end()) return false;
        }
        if (j.contains("vars") && j["vars"].is_array()) for (auto& v:j["vars"]) {
            if (!v.is_object()) return false;
            Variable x{v.value("name",""),v.value("type","number"),v.value("value","")};
            if (x.name.empty() || g.variable(x.name) || std::find(variableTypes.begin(),variableTypes.end(),x.type)==variableTypes.end()) return false;
            g.vars.push_back(x);
        }
        if (!g.take(j["nodes"],j["edges"])) return false;
        dst=std::move(g);
        return true;
    }
};
}
