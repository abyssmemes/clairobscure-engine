#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include "../engine/GammaR4Session.h"

int wmain(int argc,wchar_t** argv)
{
    if(argc<2)return 2;
    unsigned error=0;
    auto* session=GammaR4::open(argv[1],"gre.play.ltx",&error);
    if(!session){fprintf(stderr,"GRE open failed %u\n",error);return 3;}
    struct Guard {
        GammaR4::Session* s;
        ~Guard(){GammaR4::close(s);}
    } guard{session};
    const auto deadline=GetTickCount64()+120000;
    while(GetTickCount64()<deadline){
        GammaR4::Tick tick{};
        if(!GammaR4::step(session,1./60,tick))return 4;
        if(!tick.ready||tick.loading)continue;
        GammaPlay::Reply result{};
        const char* check=R"LUA(
            local actor=db.actor
            assert(actor and level.name()=="zaton","expected player on Zaton")
            assert(type(level.actor_moving_state())=="number","movement")
            assert(type(level.get_env_rads())=="number","sensor")
            local key=bind_to_dik(key_bindings.kCROUCH)
            assert(key>0 and dik_to_bind(key)==key_bindings.kCROUCH,"key roundtrip")
            assert(bind_to_dik(-1)==0 and bind_to_dik(1,2)==0,"invalid binding")
            level.press_action(key)
            level.release_action(key)
            game.set_nv_lumfactor(0.2)
            game.set_nv_lumfactor(0)
            actor:show_detector(true)
            actor:hide_detector(true)
            actor:force_hide_detector()
            actor:force_hide_detector()
            actor:actor_stop_look_at_point()
            local pos=actor:position()
            local count,previous=0,-1
            level.iterate_nearest(pos,180,function(object)
                local d=pos:distance_to_sqr(object:position())
                assert(d>=previous,"unsorted spatial query")
                previous=d
                count=count+1
                return false
            end)
            local once=0
            level.iterate_nearest(pos,180,function() once=once+1 return true end)
            assert(count>1 and once==1,"nearby="..count.." first="..once)
            assert(system_ini():r_string("actor","gre_check")=="applied","system.ltx override")
            local ini=ini_file("compat.ltx")
            assert(ini:r_string("child","status")=="active","mounted child override")
            assert(game.play_hud_motion(1,"gre_missing_motion","none",false,1)==0,"five arguments")
            assert(game.play_hud_motion(1,"gre_missing_motion","none",false,1,"")==0,"six arguments")
            return "zaton: nearby="..count.." stop="..once.." movement="..level.actor_moving_state()
        )LUA";
        const bool ran=GammaR4::direct(session,check,result);
        fprintf(stderr,"GRE Lua direct=%d status=%d %s\n",int(ran),result.status,result.text);
        return ran && !result.status ? 0 : 5;
    }
    return 6;
}
