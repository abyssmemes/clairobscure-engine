#pragma once
#include "GammaGraph.h"

namespace GammaSDK::BP {
// Emit only known operations and validated integer constants. Source names
// and labels are never evaluated. Each Lua block carries its source ID.
class Compiler {
    const Graph& g;
    std::map<int,int> inputs,outputs;
    std::set<int> used;
    std::string& lua;
    int line;
    bool fail(int id,const char* why) const {
        Msg("! GRE Blueprint %s node %d: %s",g.guid.c_str(),id,why);
        return false;
    }
    void emit(const std::string& code,int id=0) {
        if (id) Msg("GRE Blueprint %s node %d line %d",g.guid.c_str(),id,line);
        lua+=code;
        if (id) lua+=" -- "+g.guid+" "+std::to_string(id);
        lua+='\n';
        ++line;
    }
    std::string value(int pin) {
        auto it=inputs.find(pin);
        if (it==inputs.end()) return {};
        const auto& n=g.nodes.at(it->second/16);
        used.insert(n.id);
        const std::string op=n.op->id;
        if (op=="hour") return "level.get_time_hours()";
        if (op=="number") return std::to_string(n.value);
        if (op=="flag") return n.value?"true":"false";
        if (op=="less") {
            auto a=value(n.pin(1)),b=value(n.pin(3));
            if (!a.empty() && !b.empty()) return "("+a+" < "+b+")";
        }
        return {};
    }
    std::string call(int pin) const {
        auto it=outputs.find(pin);
        if (it==outputs.end()) return "return";
        return "return f["+std::to_string(it->second/16)+"]()";
    }
public:
    Compiler(const Graph& graph,std::string& result):g(graph),lua(result),
        line(1+int(std::count(result.begin(),result.end(),'\n'))) {}
    bool compile() {
        int start=0;
        for (auto [src,dst]:g.edges) {
            inputs[dst]=src;
            if (g.find(src)->type==Type::Flow) outputs[src]=dst;
        }
        emit("do local f={}");
        for (const auto& [id,n]:g.nodes) {
            const std::string op=n.op->id;
            if (op=="start") {
                if (start) return fail(id,"duplicate start");
                start=id;
            } else if (!n.op->pin(1) || n.op->pin(1)->type!=Type::Flow) continue;
            else if (!inputs.count(n.pin(1))) return fail(id,"unconnected flow");
            used.insert(id);
            emit("f["+std::to_string(id)+"]=function()",id);
            if (op=="branch") {
                auto test=value(n.pin(3));
                if (test.empty()) return fail(id,"missing boolean or comparison operand");
                emit("if "+test+" then "+call(n.pin(2))+" else "+call(n.pin(4))+" end",id);
            } else if (op=="advance" || op=="delay") {
                auto parameter=value(n.pin(3));
                if (parameter.empty()) parameter=std::to_string(n.value);
                else {
                    auto& src=g.nodes.at(inputs.at(n.pin(3))/16);
                    if (std::string(src.op->id)=="number" &&
                        (src.value<n.op->low || src.value>n.op->high)) return fail(id,"out of range");
                }
                if (op=="advance") {
                    emit("advance("+parameter+")",id);
                    emit(call(n.pin(2)));
                } else {
                    if (!outputs.count(n.pin(2))) return fail(id,"delay needs a continuation");
                    emit("local due=time_global()+1000*math.max(1,"+parameter+")",id);
                    emit("level.add_call(function() return time_global()>=due end,function() "+
                        call(n.pin(2))+" end)");
                }
            } else if (op=="start") emit(call(n.pin(2)));
            else return fail(id,"unknown action");
            emit("end");
        }
        if (!start) return fail(0,"missing start");
        for (auto& [id,n]:g.nodes) if (!used.count(id)) return fail(id,"unused value");
        emit("entries[#entries+1]=f["+std::to_string(start)+"] end");
        return true;
    }
};
inline bool build(unsigned& count) {
    count=0;
    std::error_code ec;
    const auto root=fs::current_path(ec);
    if (ec) return false;
    const auto dir=root/"rawdata"/"blueprints";
    const auto script=root/"gamedata"/"scripts"/"gre_blueprints.script";
    if (fs::weakly_canonical(dir,ec)!=dir || ec || fs::weakly_canonical(script,ec)!=script || ec) return false;
    std::set<fs::path> sources;
    if (fs::exists(dir,ec)) {
        for (fs::directory_iterator it(dir,ec),end;!ec && it!=end;it.increment(ec)) {
            auto& path=it->path();
            if (path.extension()!=".grbp") continue;
            if (fs::canonical(path,ec)!=path || ec || !it->is_regular_file(ec) || ec) return false;
            sources.insert(path);
        }
    }
    if (ec) return false;
    const std::string header="-- Gamma Ray Blueprints v1, generated from rawdata/blueprints";
    std::string output=header+R"BP(
local entries={}
local running=false
local function advance(minutes)
    level.change_game_time(0,0,minutes)
end
)BP";
    std::set<std::string> ids;
    for (const auto& path:sources) {
        Graph g;
        if (!Graph::read(path,g) || !ids.insert(g.guid).second || !Compiler(g,output).compile()) {
            Msg("! GRE Blueprint compilation failed: %s",path.string().c_str());
            return false;
        }
        if (output.size()>4*1024*1024) return false;
    }
    output+=R"BP(
function start()
    if running then return 0 end
    running=true
    for i=1,#entries do entries[i]() end
    return #entries
end
)BP";
    fs::file_time_type stamp{};
    const bool exists=fs::exists(script,ec);
    if (ec) return false;
    if (exists) {
        stamp=fs::last_write_time(script,ec);
        if (ec || fs::file_size(script,ec)>5*1024*1024 || ec) return false;
        std::ifstream prior(script,std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(prior)),{});
        if (prior.bad() || contents.compare(0,header.size()+1,header+"\n")!=0) {
            Msg("! GRE Blueprint output path already in use");
            return false;
        }
        if (contents==output) {count=unsigned(ids.size());return true;}
    } else if (sources.empty()) return true;
    fs::create_directories(script.parent_path(),ec);
    if (ec || !publish(script,output.data(),output.size(),exists?&stamp:nullptr)) return false;
    count=unsigned(ids.size());
    Msg("GRE Blueprint build: %u graphs",count);
    return true;
}
}
