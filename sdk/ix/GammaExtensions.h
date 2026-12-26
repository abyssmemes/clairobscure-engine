#pragma once
// Extensions of the editor, as plugins of Godot: a folder with addon.json, switched on in the project. Its parts are optional:
//   main.lua   items of the Plugins menu, panels, tools for the MCP server and answers to what happens in the editor
//   nodes      nodes of blueprints, written as sdk/nodes/base.txt
//   gamedata   files for the game, they lie under the files of the project
// Folders are found in addons of the project and in sdk/extensions. A script works in its own Lua without files and
// processes of Windows. It asks the editor for the same operations that the MCP server has (GammaBridge.h), so the undo
// and the checks are the same. The author's guide is sdk/extensions/README.md.
#include "GammaBridge.h"
#include "GammaMods.h"
#include "GammaWorld.h"
#include "GammaNature.h"
#include "GammaLand.h"
#include "GammaHand.h"
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
LUA_API int luaJIT_setmode(lua_State* L,int which,int mode); // luajit.h is not among the headers of the editor
LUALIB_API void luaL_traceback(lua_State* L,lua_State* of,const char* words,int level);
}

namespace GammaSDK {
class Extensions {
    using Json=nlohmann::json;
    using Done=std::function<void(Json,std::string)>;
    struct Act { lua_State* co; int ref,given=0; bool begun=false; Bridge::Task task; ULONGLONG since=0; Done done; };
    struct Entry { std::string title,about; int ref; bool open=false,broken=false; };
    struct One {
        std::string id,name,about,author,version,problem;
        std::vector<std::string> needs;
        fs::path folder;
        bool own=false,on=false;
        lua_State* L=nullptr;
        std::vector<Entry> menu,panels,tools;
        std::vector<std::pair<std::string,int>> events;
        std::list<Act> acts;
        std::string wantedOp;
        Json wanted;
        bool asked=false;
        unsigned long long revision=0;
        fs::file_time_type written{};
    };
    std::list<One> all;
    std::vector<std::string> wishes; // what is switched on
    bool shown=false,front=false,again=false,quiet=false,wasPlaying=false,started=false;
    std::string wasLevel,note;
    ULONGLONG looked=0;
    char typed[64]{};
    static inline ULONGLONG until=0;
    static constexpr const char* key="clair.extension";

    static fs::path home() { std::error_code ec; return fs::current_path(ec)/"addons"; }
    static fs::path shipped() { string_path root; FS.update_path(root,"$gre_nodes$",""); return fs::path(root)/".."/"extensions"; }
    static bool identifier(const std::string& s) { return !s.empty() && s.size()<48 && s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos; }
    static bool put(const fs::path& to,const std::string& bytes) {
        std::error_code ec;
        fs::create_directories(to.parent_path(),ec);
        std::ofstream out(to,std::ios::binary|std::ios::trunc);
        out.write(bytes.data(),bytes.size());
        out.close();
        return bool(out);
    }
    // A path inside of a folder, never out of it
    static bool within(const fs::path& root,const std::string& path,fs::path& out) {
        std::error_code ec;
        const auto base=fs::weakly_canonical(root,ec);
        if (ec) return false;
        out=fs::weakly_canonical(base/fs::path(reinterpret_cast<const char8_t*>(path.c_str())),ec);
        if (ec) return false;
        const auto relative=out.lexically_relative(base);
        return !relative.empty() && *relative.begin()!=".." && !relative.is_absolute();
    }

    // Values between Lua and JSON -------------------------------------------------------------------------------------
    static Json take(lua_State* L,int at,int deep=0) {
        if (at<0) at=lua_gettop(L)+1+at;
        switch (lua_type(L,at)) {
        case LUA_TBOOLEAN: return lua_toboolean(L,at)!=0;
        case LUA_TNUMBER: {
            const double v=lua_tonumber(L,at);
            if (!std::isfinite(v)) return nullptr;
            if (v==std::floor(v) && fabs(v)<9e15) return v<0?Json(int64_t(v)):Json(uint64_t(v));
            return v;
        }
        case LUA_TSTRING: { size_t n; const char* s=lua_tolstring(L,at,&n); return Bridge::utf8(s); }
        case LUA_TTABLE: break;
        default: return nullptr;
        }
        if (deep>24 || !lua_checkstack(L,4)) return nullptr;
        const int count=int(lua_objlen(L,at));
        if (count || deep) {
            lua_pushnil(L);
            const bool any=lua_next(L,at)!=0;
            if (any) lua_pop(L,2);
            if (count || !any) {
                Json out=Json::array();
                for (int i=1;i<=count;++i) { lua_rawgeti(L,at,i); out.push_back(take(L,-1,deep+1)); lua_pop(L,1); }
                return out;
            }
        }
        Json out=Json::object();
        lua_pushnil(L);
        while (lua_next(L,at)) {
            if (lua_type(L,-2)==LUA_TSTRING) out[Bridge::utf8(lua_tostring(L,-2))]=take(L,-1,deep+1);
            lua_pop(L,1);
        }
        return out;
    }
    static void give(lua_State* L,const Json& j) {
        lua_checkstack(L,6);
        if (j.is_boolean()) lua_pushboolean(L,j.get<bool>());
        else if (j.is_number()) lua_pushnumber(L,j.get<double>());
        else if (j.is_string()) { const auto& s=j.get_ref<const std::string&>(); lua_pushlstring(L,s.data(),s.size()); }
        else if (j.is_array()) { lua_newtable(L); int i=0; for (auto& v:j) { give(L,v); lua_rawseti(L,-2,++i); } }
        else if (j.is_object()) { lua_newtable(L); for (auto& [k,v]:j.items()) { lua_pushlstring(L,k.data(),k.size()); give(L,v); lua_rawset(L,-3); } }
        else lua_pushnil(L);
    }

    // What a script can call. An error of Lua jumps over C++, so nothing with a destructor may live when it is raised -
    static One& self(lua_State* L) {
        lua_getfield(L,LUA_REGISTRYINDEX,key);
        auto* one=static_cast<One*>(lua_touserdata(L,-1));
        lua_pop(L,1);
        return *one;
    }
    static const char* words(lua_State* L,int at) { return luaL_checkstring(L,at); }
    static int hold(lua_State* L,int at) { luaL_checktype(L,at,LUA_TFUNCTION); lua_pushvalue(L,at); return luaL_ref(L,LUA_REGISTRYINDEX); }
    template<std::vector<Entry> One::*list,bool described> static int entry(lua_State* L) {
        const char* title=words(L,1);
        const char* about=described?words(L,2):luaL_optstring(L,3,"");
        const int ref=hold(L,described?3:2);
        auto& entries=self(L).*list;
        for (auto& e:entries) if (e.title==title) { e.ref=ref; e.about=about; return 0; }
        entries.push_back({title,about,ref});
        return 0;
    }
    static int on(lua_State* L) { const char* what=words(L,1); const int ref=hold(L,2); self(L).events.push_back({what,ref}); return 0; }
    static int begin(lua_State* L) {
        const int ref=hold(L,1);
        auto& one=self(L);
        // The values after the function go to it
        get().act(one,ref,L,2,lua_gettop(L),{});
        luaL_unref(L,LUA_REGISTRYINDEX,ref);
        return 0;
    }
    static bool acting(lua_State* L) { auto& one=self(L); for (auto& a:one.acts) if (a.co==L) return true; return false; }
    static int run(lua_State* L) {
        words(L,1);
        if (!acting(L)) return luaL_error(L,"the editor is asked inside of an action: coe.start(function() ... end)");
        auto& one=self(L);
        one.wantedOp=lua_tostring(L,1);
        one.wanted=lua_istable(L,2)?take(L,2):Json::object();
        one.asked=true;
        return lua_yield(L,0);
    }
    static int log(lua_State* L) {
        std::string line;
        for (int i=1;i<=lua_gettop(L);++i) line+=(i>1?" ":"")+(lua_type(L,i)==LUA_TNIL?std::string("nil"):lua_isstring(L,i)?std::string(lua_tostring(L,i)):take(L,i).dump(-1,' ',false,Json::error_handler_t::replace));
        Msg("* %s: %s",self(L).id.c_str(),line.substr(0,1500).c_str());
        return 0;
    }
    static int chunk(lua_State* L) {
        const char* name=words(L,1);
        bool good;
        {
            fs::path file;
            std::string text;
            auto& one=self(L);
            good=within(one.folder,name,file) && file.extension()==".lua" && !(text=BP::contents(file)).empty() && text[0]!='\x1b';
            if (!good) lua_pushfstring(L,"no file %s in this extension",name);
            else good=!luaL_loadbuffer(L,text.data(),text.size(),("@"+one.id+"/"+name).c_str());
        }
        return good?1:lua_error(L);
    }
    static int readFile(lua_State* L) {
        const char* name=words(L,1);
        fs::path file;
        std::error_code ec;
        if (!within(fs::current_path(ec),name,file) || !fs::is_regular_file(file,ec) || fs::file_size(file,ec)>16*1024*1024) { lua_pushnil(L); return 1; }
        const auto text=BP::contents(file);
        lua_pushlstring(L,text.data(),text.size());
        return 1;
    }
    static int writeFile(lua_State* L) {
        const char* name=words(L,1);
        size_t n;
        const char* bytes=luaL_checklstring(L,2,&n);
        bool good;
        {
            fs::path file;
            std::error_code ec;
            const auto root=fs::weakly_canonical(fs::current_path(ec),ec);
            good=within(root,name,file);
            // Only what a project is made of. Programs, settings of the editor and the list of extensions stay
            const auto top=good?file.lexically_relative(root).begin()->string():std::string();
            good=good && (top=="gamedata" || top=="rawdata") && put(file,std::string(bytes,n));
            if (good) GameView::saved(file);
        }
        if (!good) return luaL_error(L,"%s can not be written, a script writes into gamedata and rawdata",name);
        return 0;
    }
    static int listFiles(lua_State* L) {
        const char* name=words(L,1);
        fs::path folder;
        std::error_code ec;
        lua_newtable(L);
        if (!within(fs::current_path(ec),name,folder)) return 1;
        int i=0;
        for (fs::directory_iterator it(folder,ec),end;!ec && it!=end;it.increment(ec)) {
            const auto s=it->path().filename().u8string();
            lua_pushlstring(L,reinterpret_cast<const char*>(s.data()),s.size());
            lua_rawseti(L,-2,++i);
        }
        return 1;
    }

    // The parts of a panel --------------------------------------------------------------------------------------------
    static inline bool drawing=false;
    static void inPanel(lua_State* L) { if (!drawing) luaL_error(L,"ui works only while a panel is drawn"); }
    static int uiText(lua_State* L) { inPanel(L); const char* s=words(L,1); ImGui::PushTextWrapPos(0); if (lua_toboolean(L,2)) ImGui::TextDisabled("%s",s); else ImGui::TextUnformatted(s); ImGui::PopTextWrapPos(); return 0; }
    static int uiButton(lua_State* L) {
        inPanel(L);
        const char* title=words(L,1);
        if (!lua_isnoneornil(L,2)) luaL_checktype(L,2,LUA_TFUNCTION);
        const bool hit=ImGui::Button(title);
        if (hit && lua_isfunction(L,2)) { const int ref=hold(L,2); get().act(self(L),ref,L,3,lua_gettop(L),{}); luaL_unref(L,LUA_REGISTRYINDEX,ref); }
        lua_pushboolean(L,hit);
        return 1;
    }
    static int uiInput(lua_State* L) {
        inPanel(L);
        const char* title=words(L,1);
        char value[1024];
        strncpy_s(value,luaL_optstring(L,2,""),_TRUNCATE);
        const bool edited=ImGui::InputText(title,value,sizeof(value));
        lua_pushstring(L,value);
        lua_pushboolean(L,edited);
        return 2;
    }
    static int uiNumber(lua_State* L) {
        inPanel(L);
        const char* title=words(L,1);
        float value=float(luaL_optnumber(L,2,0));
        const float low=float(luaL_optnumber(L,3,0)),high=float(luaL_optnumber(L,4,0)),step=float(luaL_optnumber(L,5,high>low?(high-low)/200:.1f));
        const bool edited=ImGui::DragFloat(title,&value,step,low,high,step>=1?"%.0f":"%.2f",ImGuiSliderFlags_AlwaysClamp);
        lua_pushnumber(L,step>=1?roundf(value):value);
        lua_pushboolean(L,edited);
        return 2;
    }
    static int uiCheck(lua_State* L) {
        inPanel(L);
        const char* title=words(L,1);
        bool value=lua_toboolean(L,2)!=0;
        const bool edited=ImGui::Checkbox(title,&value);
        lua_pushboolean(L,value);
        lua_pushboolean(L,edited);
        return 2;
    }
    // choose(title,{"one","two"},"one") gives the chosen one
    static int uiChoose(lua_State* L) {
        inPanel(L);
        const char* title=words(L,1);
        luaL_checktype(L,2,LUA_TTABLE);
        lua_settop(L,3);
        const char* now=lua_isstring(L,3)?lua_tostring(L,3):"";
        int picked=0;
        if (ImGui::BeginCombo(title,now)) {
            const int count=int(lua_objlen(L,2));
            for (int i=1;i<=count;++i) {
                lua_rawgeti(L,2,i);
                if (lua_isstring(L,-1)) {
                    ImGui::PushID(i);
                    const char* s=lua_tostring(L,-1);
                    if (ImGui::Selectable(*s?s:" ",!strcmp(s,now))) picked=i;
                    ImGui::PopID();
                }
                lua_pop(L,1);
            }
            ImGui::EndCombo();
        }
        if (picked) lua_rawgeti(L,2,picked); else lua_pushvalue(L,3);
        lua_pushboolean(L,picked!=0);
        return 2;
    }
    static int uiLine(lua_State* L) { inPanel(L); ImGui::SameLine(); return 0; }
    static int uiRule(lua_State* L) { inPanel(L); const char* s=luaL_optstring(L,1,""); if (*s) ImGui::SeparatorText(s); else ImGui::Separator(); return 0; }
    static int uiHint(lua_State* L) { inPanel(L); const char* s=words(L,1); if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",s); return 0; }

    // Life of a script ------------------------------------------------------------------------------------------------
    static void watch(lua_State* L,lua_Debug*) { if (GetTickCount64()>until) luaL_error(L,"the script works too long without a pause"); }
    static void library(lua_State* L,lua_CFunction open) { lua_pushcfunction(L,open); lua_call(L,0,0); }
    static int open(lua_State* L) { // in a protected call
        library(L,luaopen_base); library(L,luaopen_table); library(L,luaopen_string); library(L,luaopen_math); library(L,luaopen_bit);
        for (const char* gone:{"dofile","loadfile","load","loadstring","newproxy","getfenv","setfenv"}) { lua_pushnil(L); lua_setglobal(L,gone); }
        lua_getglobal(L,"string"); lua_pushnil(L); lua_setfield(L,-2,"dump"); lua_pop(L,1);
        static const luaL_Reg coe[]={{"menu",entry<&One::menu,false>},{"panel",entry<&One::panels,false>},{"tool",entry<&One::tools,true>},{"on",on},{"start",begin},
            {"run",run},{"log",log},{"chunk",chunk},{"read",readFile},{"write",writeFile},{"files",listFiles},{nullptr,nullptr}};
        static const luaL_Reg ui[]={{"text",uiText},{"button",uiButton},{"input",uiInput},{"number",uiNumber},{"check",uiCheck},{"choose",uiChoose},
            {"same_line",uiLine},{"separator",uiRule},{"hint",uiHint},{nullptr,nullptr}};
        for (auto& [name,list]:{std::pair<const char*,const luaL_Reg*>{"coe",coe},{"ui",ui}}) {
            lua_newtable(L);
            for (auto* f=list;f->name;++f) { lua_pushcfunction(L,f->func); lua_setfield(L,-2,f->name); }
            lua_setglobal(L,name);
        }
        lua_pushcfunction(L,log); lua_setglobal(L,"print");
        // coe.<operation>{...} is any operation of the editor, a refusal is an error with its words
        static const char* prelude="local run, chunk = coe.run, coe.chunk\n"
            "function coe.include(file) return chunk(file)() end\n"
            "function coe.wait(seconds) run('wait', {seconds = seconds or 0}) end\n"
            "setmetatable(coe, {__index = function(_, op) return function(args) local r, e = run(op, args) if e then error(e, 2) end return r end end})\n";
        if (luaL_loadstring(L,prelude)) return lua_error(L);
        lua_call(L,0,0);
        return 0;
    }
    void act(One& one,int ref,lua_State* from,int first,int last,Done done) {
        if (one.acts.size()>=32) { if (done) done({},"The extension is busy"); return; }
        Act a{};
        a.co=lua_newthread(one.L);
        a.ref=luaL_ref(one.L,LUA_REGISTRYINDEX);
        lua_rawgeti(a.co,LUA_REGISTRYINDEX,ref);
        if (from) for (int i=first;i<=last;++i) { lua_pushvalue(from,i); lua_xmove(from,a.co,1); ++a.given; }
        a.done=std::move(done);
        one.acts.push_back(std::move(a));
    }
    void act(One& one,int ref,const Json& value,Done done) {
        const auto before=one.acts.size();
        act(one,ref,nullptr,0,-1,std::move(done));
        if (one.acts.size()==before || value.is_null()) return;
        give(one.acts.back().co,value);
        one.acts.back().given=1;
    }
    void fault(One& one,const std::string& text) {
        one.problem=text;
        Msg("! Extension %s: %s",one.id.c_str(),text.c_str());
    }
    void close(One& one) {
        for (auto& a:one.acts) if (a.done) a.done({},"The extension was closed");
        one.acts.clear();
        if (one.L) lua_close(one.L);
        one.L=nullptr;
        one.menu.clear(); one.tools.clear(); one.events.clear(); one.asked=false;
    }
    static fs::file_time_type age(const One& one) {
        fs::file_time_type last{};
        std::error_code ec;
        for (fs::recursive_directory_iterator it(one.folder,fs::directory_options::skip_permission_denied,ec),end;!ec && it!=end;it.increment(ec)) {
            const auto type=it->path().extension();
            if (it.depth()==0 && it->path().filename()=="gamedata") { it.disable_recursion_pending(); continue; }
            std::error_code bad;
            if (type==".lua" || type==".txt" || type==".json") if (const auto t=it->last_write_time(bad);!bad) last=std::max(last,t);
        }
        return last;
    }
    void begin(One& one) {
        close(one);
        one.problem.clear();
        one.written=age(one);
        one.revision=history.revision;
        std::map<std::string,bool> opened;
        for (auto& p:one.panels) opened[p.title]=p.open;
        kept[one.id]=opened;
        one.panels.clear();
        for (auto& n:one.needs) if (std::none_of(all.begin(),all.end(),[&](auto& o){ return o.id==n && o.on; })) { fault(one,"It needs the extension "+n); return; }
        std::error_code ec;
        for (fs::directory_iterator it(one.folder/"nodes",ec),end;!ec && it!=end;it.increment(ec)) if (it->path().extension()==".txt") BP::Catalog::get().more(it->path());
        const auto text=BP::contents(one.folder/"main.lua");
        if (text.empty()) return; // only nodes or files of the game
        one.L=luaL_newstate();
        if (!one.L) { fault(one,"No memory for its script"); return; }
        luaJIT_setmode(one.L,0,0); // the watch on time does not see compiled code
        lua_pushlightuserdata(one.L,&one);
        lua_setfield(one.L,LUA_REGISTRYINDEX,key);
        until=GetTickCount64()+5000;
        if (lua_cpcall(one.L,[](lua_State* L){ return open(L); },nullptr) || text[0]=='\x1b' || luaL_loadbuffer(one.L,text.data(),text.size(),("@"+one.id+"/main.lua").c_str())) {
            const char* why=lua_tostring(one.L,-1);
            fault(one,why?why:"main.lua can not be read");
            close(one);
            return;
        }
        lua_sethook(one.L,watch,LUA_MASKCOUNT,20000);
        const int ref=luaL_ref(one.L,LUA_REGISTRYINDEX);
        act(one,ref,nullptr,0,-1,{});
        luaL_unref(one.L,LUA_REGISTRYINDEX,ref);
    }
    std::map<std::string,std::map<std::string,bool>> kept; // which panels stood open before a script was read anew
    // One step of every action. The operations run here, between two frames, one after another
    void step(One& one) {
        for (auto it=one.acts.begin();it!=one.acts.end();) {
            auto& a=*it;
            int count=a.given;
            if (a.begun) {
                Json reply;
                std::string error;
                if (!a.task) error="There is no operation '"+one.wantedOp+"'";
                else if (!a.task(reply,error)) {
                    if (GetTickCount64()-a.since<120000) { ++it; continue; }
                    error="The editor did not finish in two minutes";
                }
                a.task=nullptr;
                if (error.empty()) { if (reply.is_null()) lua_pushboolean(a.co,1); else give(a.co,reply); count=1; }
                else { lua_pushnil(a.co); lua_pushlstring(a.co,error.data(),error.size()); count=2; }
            }
            a.begun=true;
            one.asked=false;
            until=GetTickCount64()+5000;
            const int result=lua_resume(a.co,count);
            if (result==LUA_YIELD && one.asked) {
                a.since=GetTickCount64();
                if (one.wantedOp=="wait") {
                    const auto s=one.wanted.find("seconds");
                    a.task=[end=a.since+ULONGLONG(1000*std::clamp(s!=one.wanted.end() && s->is_number()?s->get<double>():0.,0.,60.))](Json&,std::string&){ return GetTickCount64()>=end; };
                } else a.task=Bridge::start(one.wantedOp,one.wanted);
                ++it;
                continue;
            }
            auto done=std::move(a.done);
            Json answer;
            std::string error;
            if (!result) {
                if (lua_gettop(a.co)) answer=take(a.co,1);
                if (std::none_of(one.panels.begin(),one.panels.end(),[](auto& p){ return p.broken; })) one.problem.clear(); // it works again
            }
            else {
                const char* why=result==LUA_YIELD?"coroutine.yield without coroutine.resume":lua_tostring(a.co,-1);
                error=why?why:"an error without words";
                luaL_traceback(one.L,a.co,nullptr,0);
                const std::string way=lua_tostring(one.L,-1)?lua_tostring(one.L,-1):"";
                lua_pop(one.L,1);
                fault(one,error);
                if (!way.empty()) Msg("%s",way.c_str());
            }
            luaL_unref(one.L,LUA_REGISTRYINDEX,a.ref);
            it=one.acts.erase(it);
            if (done) done(std::move(answer),error);
        }
        for (auto& p:one.panels) if (auto& was=kept[one.id];was.count(p.title)) { p.open=was[p.title]; was.erase(p.title); }
    }
    void tell(const std::string& what,const Json& value) {
        for (auto& one:all) if (one.L) for (size_t i=0;i<one.events.size();++i) if (one.events[i].first==what) act(one,one.events[i].second,value,{});
    }

    // Which there are ---------------------------------------------------------------------------------------------------
    void scan() {
        std::list<One> found;
        for (bool own:{true,false}) {
            const auto root=own?home():shipped();
            std::error_code ec;
            for (fs::directory_iterator it(root,ec),end;!ec && it!=end;it.increment(ec)) {
                std::error_code bad;
                if (!it->is_directory(bad)) continue;
                const auto id=it->path().filename().string();
                if (!identifier(id) || std::any_of(found.begin(),found.end(),[&](auto& o){ return o.id==id; })) continue;
                const auto text=BP::contents(it->path()/"addon.json");
                if (text.empty()) continue;
                One one;
                one.id=one.name=id;
                one.folder=fs::weakly_canonical(it->path(),bad);
                one.own=own;
                const auto j=Json::parse(text,nullptr,false);
                if (!j.is_object()) one.problem="addon.json can not be read";
                else {
                    auto str=[&](const char* k,std::string& to) { if (j.contains(k) && j[k].is_string()) to=j[k].get<std::string>(); };
                    str("name",one.name); str("about",one.about); str("author",one.author); str("version",one.version);
                    if (j.contains("needs") && j["needs"].is_array()) for (auto& n:j["needs"]) if (n.is_string()) one.needs.push_back(n.get<std::string>());
                }
                found.push_back(std::move(one));
            }
        }
        for (auto& one:all) { // what was open stays open
            std::map<std::string,bool> opened;
            for (auto& p:one.panels) opened[p.title]=p.open;
            close(one);
            for (auto& f:found) if (f.id==one.id) for (auto& [title,open]:opened) f.panels.push_back({title,"",0,open});
        }
        all=std::move(found);
        // What another one needs comes first
        std::vector<std::string> path;
        std::function<void(One&)> up=[&](One& one) {
            if (one.on || !one.problem.empty() || std::find(path.begin(),path.end(),one.id)!=path.end()) return;
            path.push_back(one.id);
            for (auto& n:one.needs) if (auto* other=find(n)) up(*other);
            one.on=true;
            begin(one);
            path.pop_back();
        };
        for (auto& id:wishes) if (auto* one=find(id)) up(*one);
    }
    One* find(const std::string& id) { for (auto& one:all) if (one.id==id) return &one; return nullptr; }
    void turn(const std::string& id,bool on) {
        const auto at=std::find(wishes.begin(),wishes.end(),id);
        if (on && at==wishes.end()) wishes.push_back(id);
        if (!on && at!=wishes.end()) wishes.erase(at);
        if (!put(home()/"enabled.json",Json(wishes).dump())) note="The list can not be written";
        again=true;
    }
    bool create(const std::string& id) {
        if (!identifier(id)) { note="A name of small Latin letters, digits, _ and -"; return false; }
        if (find(id)) { note="There is one with this name"; return false; }
        const auto folder=home()/id;
        const Json about={{"name",id},{"about","What it does"},{"author",""},{"version","1.0"},{"needs",Json::array()}};
        const bool good=put(folder/"addon.json",about.dump(1,'\t')+"\n") && put(folder/"main.lua",
            "-- The guide is sdk/extensions/README.md. The script is read anew after every save.\n"
            "local name = \"\"\n\n"
            "coe.menu(\"Say how many objects there are\", function()\n\tprint(coe.find{}.total)\nend)\n\n"
            "coe.panel(\""+id+"\", function()\n\tname = ui.input(\"Name\", name)\n\tui.button(\"Select\", function()\n"
            "\t\tlocal ids = {}\n\t\tfor i, o in ipairs(coe.find{text = name, limit = 200}.objects) do ids[i] = o.id end\n"
            "\t\tcoe.select{ids = ids, focus = true}\n\tend)\nend)\n");
        if (!good) { note="The folder can not be written"; return false; }
        turn(id,true);
        return true;
    }
    static void middle(ImVec2 size) { ImGui::SetNextWindowSize(size,ImGuiCond_FirstUseEver); ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),ImGuiCond_FirstUseEver,ImVec2(.5f,.5f)); }
    static void show(const fs::path& folder) { ShellExecuteW(nullptr,L"open",folder.wstring().c_str(),nullptr,nullptr,SW_SHOWNORMAL); }

    void menuItems() {
        if (ImGui::MenuItem("Extensions...")) shown=front=true;
        for (auto& one:all) {
            if (!one.on || (one.menu.empty() && one.panels.empty())) continue;
            ImGui::PushID(one.id.c_str());
            ImGui::SeparatorText(one.name.c_str());
            for (auto& m:one.menu) {
                if (ImGui::MenuItem(m.title.c_str())) act(one,m.ref,nullptr,{});
                if (!m.about.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s",m.about.c_str());
            }
            for (auto& p:one.panels) ImGui::MenuItem(p.title.c_str(),nullptr,&p.open);
            ImGui::PopID();
        }
        ImGui::Separator();
    }
    void draw() {
        for (auto& one:all) if (one.L) for (auto& p:one.panels) {
            if (!p.open) continue;
            middle(ImVec2(360,420));
            if (ImGui::Begin((p.title+"###extension-"+one.id+"-"+p.title).c_str(),&p.open)) {
                if (p.broken) ImGui::TextWrapped("%s",one.problem.c_str());
                else {
                    until=GetTickCount64()+2000;
                    drawing=true;
                    lua_rawgeti(one.L,LUA_REGISTRYINDEX,p.ref);
                    if (lua_pcall(one.L,0,0,0)) {
                        const char* why=lua_tostring(one.L,-1);
                        p.broken=true;
                        fault(one,why?why:"an error without words");
                        lua_settop(one.L,0);
                    }
                    drawing=false;
                }
            }
            ImGui::End();
        }
        if (!shown) return;
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        middle(ImVec2(560,460));
        if (ImGui::Begin("Extensions",&shown,ImGuiWindowFlags_NoDocking)) {
            ImGui::SetNextItemWidth(220);
            const bool enter=ImGui::InputTextWithHint("##new","new extension",typed,sizeof(typed),ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if ((ImGui::Button("Create") || enter) && (note.clear(),create(typed))) typed[0]=0;
            ImGui::SameLine();
            if (ImGui::Button("Folder")) { std::error_code ec; fs::create_directories(home(),ec); show(home()); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Put the folder of an extension here, then press Reload");
            ImGui::SameLine();
            if (ImGui::Button("Reload")) { note.clear(); again=true; }
            if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
            ImGui::Separator();
            if (all.empty()) ImGui::TextDisabled("There are none yet");
            std::string changed;
            bool to=false;
            for (auto& one:all) {
                ImGui::PushID(one.id.c_str());
                bool on=std::find(wishes.begin(),wishes.end(),one.id)!=wishes.end();
                if (ImGui::Checkbox("##on",&on)) { changed=one.id; to=on; }
                ImGui::SameLine();
                ImGui::TextUnformatted(one.name.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("%s%s%s",one.version.c_str(),one.author.empty()?"":"  ",one.author.c_str());
                ImGui::SameLine(ImGui::GetContentRegionMax().x-54);
                if (ImGui::SmallButton("Files")) show(one.folder);
                ImGui::Indent(34);
                if (!one.about.empty()) ImGui::TextWrapped("%s",one.about.c_str());
                if (!one.problem.empty()) { ImGui::PushStyleColor(ImGuiCol_Text,ink(ImVec4(1,.45f,.4f,1))); ImGui::TextWrapped("%s",one.problem.c_str()); ImGui::PopStyleColor(); }
                ImGui::Unindent(34);
                ImGui::Spacing();
                ImGui::PopID();
            }
            if (!changed.empty()) turn(changed,to);
        }
        ImGui::End();
    }
    // {} lists them, {on:id}, {off:id}, {new:id}, {reload:true}, {call:tool,args:{...}} runs a tool of an extension
    Bridge::Task serve(const Json& args) {
        auto str=[&](const char* k) { const auto it=args.find(k); return it!=args.end() && it->is_string()?it->get<std::string>():std::string(); };
        const auto fail=[](std::string why) { return Bridge::Task([why](Json&,std::string& error){ error=why; return true; }); };
        note.clear();
        if (const auto tool=str("call");!tool.empty()) {
            for (auto& one:all) for (auto& t:one.tools) if (t.title==tool) {
                struct Answer { bool ready=false; Json reply; std::string error; };
                auto answer=std::make_shared<Answer>();
                const auto it=args.find("args");
                act(one,t.ref,it!=args.end() && it->is_object()?*it:Json::object(),[answer](Json r,std::string e) { answer->ready=true; answer->reply=std::move(r); answer->error=std::move(e); });
                return [answer](Json& reply,std::string& error) {
                    if (!answer->ready) return false;
                    reply={{"answer",answer->reply}};
                    error=answer->error;
                    return true;
                };
            }
            return fail("No extension has the tool "+tool);
        }
        if (const auto id=str("new");!id.empty() && !create(id)) return fail(note);
        for (const char* k:{"on","off"}) if (const auto id=str(k);!id.empty()) { if (!find(id)) return fail("There is no extension "+id); turn(id,!strcmp(k,"on")); }
        if (const auto it=args.find("reload");it!=args.end()) again=true;
        if (const auto it=args.find("show");it!=args.end()) shown=front=true;
        if (const auto title=str("panel");!title.empty()) for (auto& one:all) for (auto& p:one.panels) if (p.title==title) p.open=true;
        return [this](Json& reply,std::string&) {
            if (again || std::any_of(all.begin(),all.end(),[](auto& o){ return o.L && !o.acts.empty() && !o.acts.front().begun; })) return false;
            auto list=Json::array();
            for (auto& one:all) {
                Json j={{"id",one.id},{"name",one.name},{"about",one.about},{"on",one.on},{"folder",one.folder.string()}};
                if (!one.problem.empty()) j["problem"]=one.problem;
                for (auto& p:one.panels) j["panels"].push_back(p.title);
                for (auto& m:one.menu) j["menu"].push_back(m.title);
                for (auto& t:one.tools) j["tools"].push_back({{"name",t.title},{"about",t.about}});
                list.push_back(std::move(j));
            }
            reply={{"extensions",std::move(list)}};
            return true;
        };
    }
public:
    static Extensions& get() { static Extensions one; return one; }
    void start() {
        started=true;
        const auto list=Json::parse(BP::contents(home()/"enabled.json"),nullptr,false);
        if (list.is_array()) for (auto& id:list) if (id.is_string()) wishes.push_back(id.get<std::string>());
        Bridge::more["extensions"]=[this](const Json& args) { return serve(args); };
        drawPanels.push_back([this] { draw(); });
        extensionMenu=[this] { menuItems(); };
        extensionLayers=[this] {
            std::vector<fs::path> out;
            std::error_code ec;
            for (auto& one:all) if (one.on && fs::is_directory(one.folder/"gamedata",ec)) out.push_back(one.folder/"gamedata");
            return out;
        };
        scan();
    }
    void pump() {
        if (!started) return;
        if (again) { again=false; scan(); }
        const auto now=GetTickCount64();
        if (now-looked>1000) { // a script saved in any editor of text is read anew
            looked=now;
            for (auto& one:all) if (one.on && one.acts.empty() && age(one)!=one.written) begin(one);
        }
        const char* region=Project::get().pending()?nullptr:Project::get().currentRegion();
        const bool settled=std::none_of(all.begin(),all.end(),[](auto& o){ return !o.acts.empty() && !o.acts.front().begun; });
        if (settled && region && wasLevel!=region) { wasLevel=region; tell("opened",wasLevel); }
        if (playing()!=wasPlaying) { wasPlaying=!wasPlaying; tell(wasPlaying?"play":"stop",nullptr); }
        bool working=false;
        for (auto& one:all) {
            if (!one.L) continue;
            // What a script changes itself is no news for it
            if (!one.acts.empty()) { step(one); one.revision=history.revision; }
            else if (one.revision!=history.revision) {
                one.revision=history.revision;
                for (size_t i=0;i<one.events.size();++i) if (one.events[i].first=="changed") act(one,one.events[i].second,nullptr,{});
            }
            for (auto& a:one.acts) working|=bool(a.task);
        }
        if (working!=quiet) IXQuietDialogs(quiet=working);
    }
    void close() { for (auto& one:all) close(one); all.clear(); started=false; drawPanels.clear(); extensionMenu=nullptr; Bridge::more.clear(); }
};
}
