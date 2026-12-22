// Isolated ABI check against the linked xrScripts. No game VM is running here.
#include <cstdio>
extern "C" {
#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
__declspec(dllimport) void GammaOpenLuaExtensions(lua_State*);
}

int main()
{
    lua_State* L=luaL_newstate();
    if(!L)return 1;
    luaL_openlibs(L);
    lua_pushliteral(L,"caller");
    const int top=lua_gettop(L);
    GammaOpenLuaExtensions(L);
    if(lua_gettop(L)!=top || !lua_isstring(L,-1)){lua_close(L);return 2;}
    const char* test=R"lua(
        assert(require("lua_extensions")==lua_extensions)
        assert(type(package.loaders[2])=="function")
        for _,name in ipairs({"..", ".util", "a..b", "a/b", "C:foo", "foo.", "a\000b"}) do
            assert(select("#",package.loaders[2](name))==0)
        end
        assert(not (os.execute or os.rename or os.remove or os.exit or io.popen))
        assert(type(os.time)=="function" and type(io.open)=="function")
        assert(require("lfs")==lfs and lfs.attributes(".", "mode")=="directory")
        assert(require("bit").band(6,3)==2)
        local m=require("marshal")
        local tab={answer=42, text="a\000b", flag=true}
        tab.ref=tab
        for _,t in ipairs({m.decode(m.encode(tab)),m.clone(tab)}) do
            assert(t~=tab and t.ref==t and t.text==tab.text and t.answer==42 and t.flag)
        end
        assert(string.trim("")=="" and string.trim("  \t")=="")
        assert(string.trim(" a ")=="a" and string.trim_l(" b ")=="b ")
        assert(string.trim_r(" c ")==" c" and string.trim_w(" abc def")=="abc")
        assert(string.trim_r("   ")=="" and string.trim_l("  ")=="")
        local d={abc="xyz"}
        assert(table.size(d)==1 and table.keys(d)[1]=="abc" and table.values(d)[1]=="xyz")
        local k,v=table.random(d)
        assert(k=="abc" and v=="xyz" and table.random({})==nil)
    )lua";
    const bool failed=luaL_loadstring(L,test)||lua_pcall(L,0,0,0);
    if(failed)std::fprintf(stderr,"Lua modules: %s\n",lua_tostring(L,-1));
    lua_close(L);
    if(failed)return 3;
    std::puts("GAMMA Lua modules: marshal, lfs, bit, strings, tables and stack passed");
    return 0;
}
