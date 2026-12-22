// Load GAMMA's native modules in the same LuaJIT state used by xrGame.
#include <random>
#include <cctype>
extern "C" {
#include "luajit/lauxlib.h"
#include "luajit/lualib.h"
int luaopen_lfs(lua_State*);
extern const luaL_Reg funcs[]; // AXR lmodule/marshal.c
}
namespace GammaLuaModules {
#include "GammaMonolithLibs.inl"

// package.path uses the OS filesystem. Mounted GAMMA modules only exist
// under $game_scripts$. Return a chunk and let require cache its result.
static int searchMountedLua(lua_State* L)
{
    size_t length=0;
    const char* name=luaL_checklstring(L,1,&length);
    string_path path;
    if (!length || length>sizeof(path)-sizeof("\\init.lua") || name[0]=='.' || name[length-1]=='.')
        return 0;
    for (size_t i=0;i<length;++i) {
        const unsigned char c=name[i];
        if(c=='.' && (i==0 || name[i-1]=='.'))return 0;
        if(!(c>='a' && c<='z') && !(c>='A' && c<='Z') && !(c>='0' && c<='9') &&
            c!='_' && c!='-' && c!='.')return 0;
        path[i]=c=='.'?'\\':char(c);
    }
    for (const char* ext : {".lua","\\init.lua"}) {
        strcpy_s(path+length,sizeof(path)-length,ext);
        if(!xr_FS || !FS.path_exist("$game_scripts$"))return 0;
        if(strlen(FS.get_path("$game_scripts$")->m_Path)+strlen(path)>=sizeof(path))return 0;
        IReader* file=FS.r_open("$game_scripts$",path);
        if(!file)continue;
        string_path chunk;
        xr_sprintf(chunk,"@%s",path);
        const int status=luaL_loadbufferx(L,file->length()?static_cast<const char*>(file->pointer()):"",
            file->length(),chunk,"t");
        FS.r_close(file);
        if(status)return lua_error(L);
        if(wcsstr(GetCommandLineW(),L"--gre-gamma-world"))Msg("* GRE GAMMA require %s",path);
        return 1;
    }
    return 0;
}

}

extern "C" SCRIPT_API void GammaOpenLuaExtensions(lua_State* L)
{
    const int top=lua_gettop(L);
    lua_getglobal(L,"package");
    lua_getfield(L,-1,"loaders");
    for(int i=int(lua_objlen(L,-1));i>=2;--i){
        lua_rawgeti(L,-1,i);
        lua_rawseti(L,-2,i+1);
    }
    lua_pushcfunction(L,GammaLuaModules::searchMountedLua);
    lua_rawseti(L,-2,2);
    lua_pop(L,2);
    luaopen_bit(L);
    GammaLuaModules::open_string(L);
    GammaLuaModules::open_table(L);
    luaopen_lfs(L);
    // AXR's LuaFileSystem publishes a global. require() must return that
    // very table, including after a subsequent require in a different script.
    lua_getfield(L,LUA_REGISTRYINDEX,"_LOADED");
    lua_getglobal(L,"lfs");
    lua_setfield(L,-2,"lfs");
    lua_pop(L,1);
    luaL_register(L,"marshal",funcs);
    static const luaL_Reg extension[]={{nullptr,nullptr}};
    luaL_register(L,"lua_extensions",extension);
    // Match Monolith's non-debug startup before any profile scripts run.
    lua_getglobal(L,"os");
    for(const char* name:{"execute","rename","remove","exit"}){
        lua_pushnil(L);
        lua_setfield(L,-2,name);
    }
    lua_pop(L,1);
    lua_getglobal(L,"io");
    lua_pushnil(L);
    lua_setfield(L,-2,"popen");
    lua_settop(L,top);
}
