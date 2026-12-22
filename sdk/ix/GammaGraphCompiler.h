#pragma once
#include "GammaGraph.h"

namespace GammaSDK::BP {
// Emit only known operations and validated integer constants. Source names
// and labels are never evaluated. Each Lua block carries its source ID.
class Compiler {
    const Graph& g;
    std::map<int,int> inputs,outputs;
    std::set<int> used;
    std::map<int,int> functions;
    bool checkCalls() const {
        // Expand only control edges. Reject indirect recursive calls as well.
        std::map<int,int> states,cost;
        std::function<bool(int)> visit=[&](int id) {
            int& state=states[id];
            if (state==1) return fail(id,"recursive function call");
            if (state==2) return true;
            state=1;
            auto& n=g.nodes.at(id);
            int steps=1,tail=0;
            if (!strcmp(n.op->id,"call")) {
                auto it=functions.find(n.value);
                if (it==functions.end()) return fail(id,"undefined function");
                if (!visit(it->second)) return false;
                steps+=cost[it->second];
            }
            for (auto& pin:n.op->pins) if (pin.out && pin.type==Type::Flow) {
                auto it=outputs.find(n.pin(pin.key));
                if (it==outputs.end()) continue;
                if (!visit(it->second/16)) return false;
                tail=(std::max)(tail,cost[it->second/16]);
            }
            // An acyclic function DAG can still double its work at every call depth.
            if (steps+tail>4096) return fail(id,"event exceeds 4096 actions");
            cost[id]=steps+tail;
            state=2;
            return true;
        };
        for (auto& [id,n]:g.nodes) if (!visit(id)) return false;
        return true;
    }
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
        if (op=="actor") return "level.gamma_id(0)";
        if (op=="story") return "story("+std::to_string(n.value)+")";
        if (op=="owner" || op=="alive") {
            auto target=value(n.pin(1));
            if (target.empty() || target.size()>1200) return {};
            return (op=="owner"?"level.gamma_owner(":"alive(")+target+")";
        }
        if (op=="hour") return "level.get_time_hours()";
        if (op=="get") return "(vars[key..'v"+std::to_string(n.value)+"'] or 0)";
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
        if (it==outputs.end()) return "return finish(f,stack)";
        return "return f["+std::to_string(it->second/16)+"](stack)";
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
        for (const auto& [id,n]:g.nodes)
            if (!strcmp(n.op->id,"function") && !functions.emplace(n.value,id).second)
                return fail(id,"duplicate function");
        if (!checkCalls()) return false;
        auto semantic=g;
        semantic.serial=0;
        for (auto& [id,n]:semantic.nodes) n.x=n.y=0;
        std::sort(semantic.edges.begin(),semantic.edges.end());
        const auto bytes=semantic.encode();
        const auto revision=std::to_string(crc32(bytes.data(),bytes.size()));
        emit("do local f={} local key='gre1:"+g.guid+":'");
        for (const auto& [id,n]:g.nodes) {
            const std::string op=n.op->id;
            if (op=="start") {
                if (start) return fail(id,"duplicate start");
                start=id;
            } else if (op=="function") {
                if (!outputs.count(n.pin(2))) return fail(id,"missing function body");
            } else if (!n.op->pin(1) || n.op->pin(1)->type!=Type::Flow) continue;
            else if (!inputs.count(n.pin(1))) return fail(id,"unconnected flow");
            used.insert(id);
            emit("f["+std::to_string(id)+"]=function(stack,skip)",id);
            emit("if stops and not skip and pause(f,key,"+std::to_string(id)+",stack) then return end");
            if (op=="branch") {
                auto test=value(n.pin(3));
                if (test.empty()) return fail(id,"missing boolean or comparison operand");
                emit("if "+test+" then "+call(n.pin(2))+" else "+call(n.pin(4))+" end",id);
            } else if (op=="weather_cycle") {
                const auto& ref=n.reference;
                if(ref.empty() || ref.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
                    return fail(id,"invalid weather cycle");
                auto quoted=Json(ref).dump();
                // Leave active weather effects in charge. AXR reports an unknown
                // cycle by keeping CurrentWeatherName unchanged.
                emit("if level.is_wfx_playing() then "+call(n.pin(4))+" end",id);
                emit("level.set_weather("+quoted+","+(n.value?"true":"false")+")",id);
                emit("if level.get_weather()~="+quoted+" then "+call(n.pin(4))+" end",id);
                emit("assert(level.gamma_set_surface('CycleWeather',1))",id);
                emit(call(n.pin(2)));
            } else if (n.op->resource) {
                const auto object=value(n.pin(3));
                if (object.empty()) return fail(id,"missing object");
                const auto& ref=n.reference;
                if (ref.empty() || ref.front()=='\\' || ref.back()=='\\' || ref.find("\\\\")!=std::string::npos ||
                    ref.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_ -\\")!=std::string::npos)
                    return fail(id,"invalid resource reference");
                const auto quoted=Json(ref).dump();
                if (op=="near") {
                    if (ref.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=std::string::npos)
                        return fail(id,"invalid region");
                    auto p=Json::array({n.pos[0],n.pos[1],n.pos[2]}).dump();
                    emit("if not inside(key,f,"+std::to_string(id)+",stack,"+object+","+quoted+","+
                        p.substr(1,p.size()-2)+","+std::to_string(n.value)+") then return end",id);
                } else if (op=="particle") {
                    if (!RImplementation.PSLibrary.FindPED(ref.c_str()) && !RImplementation.PSLibrary.FindPGD(ref.c_str()))
                        return fail(id,"unknown particle effect");
                    emit("particles("+object+","+quoted+")",id);
                } else emit("sound("+object+","+quoted+")",id);
                emit(call(n.pin(2)));
            } else if (op=="set") {
                auto number=value(n.pin(3));
                if (number.empty()) return fail(id,"missing integer");
                emit("vars[key..'v"+std::to_string(n.value)+"']="+number,id);
                emit(call(n.pin(2)));
            } else if (op=="call") {
                auto it=outputs.find(n.pin(2));
                if (it!=outputs.end()) emit("stack='"+std::to_string(it->second/16)+":'..stack");
                emit("return f["+std::to_string(functions.at(n.value))+"](stack)",id);
            } else if (op=="reset_surface") {
                emit("level.gamma_reset_surface()",id);
                emit(call(n.pin(2)));
            } else if (op=="advance" || op=="delay" || op.rfind("surface_",0)==0) {
                auto parameter=value(n.pin(3));
                if (parameter.empty()) parameter=std::to_string(n.value);
                else {
                    auto& src=g.nodes.at(inputs.at(n.pin(3))/16);
                    if (std::string(src.op->id)=="number" &&
                        (src.value<n.op->low || src.value>n.op->high)) return fail(id,"out of range");
                }
                if (op.rfind("surface_",0)==0) {
                    emit("assert(level.gamma_set_surface('"+op.substr(8)+"',"+parameter+"),'invalid surface parameter')",id);
                    emit(call(n.pin(2)));
                } else if (op=="advance") {
                    emit("advance("+parameter+")",id);
                    emit(call(n.pin(2)));
                } else {
                    if (!outputs.count(n.pin(2))) return fail(id,"delay needs a continuation");
                    emit("return delay(key,f,"+std::to_string(outputs.at(n.pin(2))/16)+",stack,"+parameter+")",id);
                }
            } else if (op=="start" || op=="function") emit(call(n.pin(2)));
            else return fail(id,"unknown action");
            emit("end");
        }
        if (!start) return fail(0,"missing start");
        for (auto& [id,n]:g.nodes) if (!used.count(id)) return fail(id,"unused value");
        emit("entries[#entries+1]=function() launch(key,'"+revision+"',f,"+std::to_string(start)+") end end");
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
local vars
local stops
local pending={}
local paused
local stepping
local cursor=1
local function pause(f,key,id,stack)
    if paused then
        pending[#pending+1]=function() f[id](stack) end
        return true
    end
    local uuid=key:sub(6,41)
    if not stepping and not stops[uuid..":"..id] then return false end
    stepping=false
    local data={uuid,id}
    for i=1,64 do
        local value=vars[key.."v"..i]
        if value~=nil then data[#data+1]=i.."="..value end
    end
    paused=function() return f[id](stack,true) end
    gre_emit("gre_break",table.concat(data," "))
    return true
end
local function pump()
    while not paused and #pending>0 do
        local next_event=table.remove(pending,1)
        next_event()
    end
    while not paused and cursor<=#entries do
        local i=cursor
        cursor=i+1
        entries[i]()
    end
end
function resume(step)
    local execute=assert(paused,"graph is not suspended")
    paused=nil
    stepping=step
    execute()
    pump()
end
local function advance(minutes)
    assert(minutes>=0 and minutes<=1440,"invalid game time advance")
    level.change_game_time(0,0,minutes)
end
local function finish(f,stack)
    if stack=="" then return end
    local addr,rest=stack:match("^(%d+):(.*)$")
    return f[tonumber(addr)](rest)
end
local function story(number)
    local entity=alife():story_object(number)
    if entity then return level.gamma_id(entity.id) end
end
local function object(handle)
    if not handle then return nil end
    local slot=level.gamma_slot(handle)
    if slot then return level.object_by_id(slot) end
end
local function alive(handle)
    local entity=object(handle)
    return entity~=nil and entity:alive()
end
local function particles(handle,path)
    local entity=object(handle)
    if not entity then return end
    local effect=particles_object(path)
    effect:play_at_pos(entity:position())
    level.add_call(function() return not effect:playing() end,function() effect:stop() end)
end
local function sound(handle,path)
    local entity=object(handle)
    if not entity then return end
    assert(getFS():exist("$game_sounds$",path..".ogg"),"unmounted Blueprint sound "..path)
    local sample=sound_object(path)
    sample:play_no_feedback(entity,sound_object.s3d,0,entity:position(),1)
end
local function inside(key,f,id,stack,handle,region,x,y,z,radius)
    if not handle then return false end
    local function near()
        if level.name()~=region then return false end
        local entity=object(handle)
        if not entity then return false end
        local p=entity:position()
        return (x-p.x)^2+(y-p.y)^2+(z-p.z)^2<=radius^2
    end
    if near() then return true end
    local record="@"..id.."/"..stack
    vars[key.."wait"]=record
    level.add_call(near,function()
        if vars[key.."wait"]~=record then return end
        vars[key.."wait"]=nil
        f[id](stack)
    end)
    return false
end
local function schedule(key,f,record)
    local node,rest=record:match("^@(%d+)/(.*)$")
    if node then
        vars[key.."wait"]=nil
        return f[tonumber(node)](rest)
    end
    local y,m,d,h,mi,s,ms,addr,stack=record:match("^(%d+)/(%d+)/(%d+)/(%d+)/(%d+)/(%d+)/(%d+)/(%d+)/(.*)$")
    local due=game.CTime()
    due:set(tonumber(y),tonumber(m),tonumber(d),tonumber(h),tonumber(mi),tonumber(s),tonumber(ms))
    local resume=assert(f[tonumber(addr)],"missing continuation")
    level.add_call(function() return game.get_game_time()>=due end,function()
        if vars[key.."wait"]~=record then return end
        vars[key.."wait"]=nil
        resume(stack)
    end)
end
local function delay(key,f,addr,stack,seconds)
    assert(seconds>=1 and seconds<=86400,"invalid delay")
    local span=game.CTime()
    span:setHMS(0,0,seconds)
    local due=game.get_game_time()+span
    local y,m,d,h,mi,s,ms=due:get(0,0,0,0,0,0,0)
    local record=table.concat({y,m,d,h,mi,s,ms,addr,stack},"/")
    vars[key.."wait"]=record
    schedule(key,f,record)
end
local function launch(key,version,f,entry)
    local prior=vars[key.."version"]
    if prior then
        assert(prior==version,"incompatible Blueprint "..key)
        local pending=vars[key.."wait"]
        if pending then schedule(key,f,pending) end
        return
    end
    vars[key.."version"]=version
    f[entry]("")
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
function start(breakpoints)
    if running then return 0 end
    vars=get_stored_vars()
    running=true
    stops=breakpoints
    pump()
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
