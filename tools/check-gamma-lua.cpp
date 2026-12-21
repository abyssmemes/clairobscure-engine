#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <vector>
#include <cmath>
#include <cstdlib>
#include "../engine/GammaWeatherProfile.inl"
#include "../engine/GammaR4Session.h"

// Render two identical controls and a reversible surface change on Zaton.
// Only count pixels whose response exceeds temporal noise in both directions.
static int checkSurface(GammaR4::Session* session)
{
    WeatherProfile weather;
    weather.preset(0);
    weather.values[WeatherProfile::Wet]=100;
    weather.values[WeatherProfile::Rain]=0;
    int packet[WeatherProfile::words]={WeatherProfile::magic};
    std::copy_n(weather.values,WeatherProfile::Count,packet+1);
    if(!GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet)))return 9;
    unsigned dims[3]{};
    GammaPlay::Camera camera{};
    std::vector<unsigned char> rgba;
    auto frames=[&](int count){
        for(int i=0;i<count;++i){
            GammaPlay::Input input{};
            if(camera.dy>-.72f)input.dy=60;
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
            if(!GammaR4::image(session,dims,nullptr,0,&camera,nullptr))continue;
            if(!dims[0]||!dims[1]||camera.rgba16f)return false;
            rgba.resize(dims[0]*dims[1]*4);
            if(!GammaR4::image(session,dims,rgba.data(),unsigned(rgba.size()),&camera,nullptr))return false;
        }
        return !rgba.empty();
    };
    if(!frames(72))return 10;
    std::vector<unsigned char> shots[4];
    for(int i=0;i<4;++i){
        GammaPlay::Reply reply{};
        if(i>=2 && (!GammaR4::direct(session,i==2?
            "assert(level.gamma_set_surface('WetMaterials',1)) assert(level.gamma_set_surface('GroundFilm',100)) assert(level.gamma_set_surface('PuddleGloss',100)) return 1":
            "level.gamma_reset_surface() return 1",reply)||reply.status))return 11;
        if(!frames(8))return 12;
        shots[i]=rgba;
        fprintf(stderr,"R4 sample %d %ux%u pitch %.4f\n",i,dims[0],dims[1],camera.dy);
        if(shots[i].size()!=shots[0].size())return 13;
    }
    unsigned changed=0,area=0;
    for(unsigned y=dims[1]/4;y<dims[1]*3/4;++y)
        for(unsigned x=dims[0]/4;x<dims[0]*3/4;++x){
            const unsigned off=4*(y*dims[0]+x);
            auto luma=[&](int i){auto p=shots[i].data()+off;return (p[0]+2*p[1]+p[2])/4;};
            int a=luma(0),b=luma(1),c=luma(2),d=luma(3);
            if(abs(a-b)<=2 && abs(b-d)<=2 && abs(b-c)>=10 && abs(d-c)>=10)++changed;
            ++area;
        }
    fprintf(stderr,"R4 reversible surface response %u/%u\n",changed,area);
    if(camera.dy>=-.6f||changed<=area/1000)return 14;
    // Compare one second of the real AXR accumulator at different tick rates.
    // Prime the mixer before sampling and avoid both saturation bounds.
    auto wetness=[&](){
        GammaPlay::Reply reply{};
        if(!GammaR4::direct(session,"return level.rain_wetness()",reply)||reply.status)return -1.;
        return std::strtod(reply.text,nullptr);
    };
    weather.wetPreset();
    for(int rain:{0,100}){
        weather.values[WeatherProfile::Rain]=rain;
        weather.values[WeatherProfile::Wet]=rain?40:60;
        std::copy_n(weather.values,WeatherProfile::Count,packet+1);
        if(!GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet)))return 15;
        for(int hz:{30,60,120}){
            if(!frames(3))return 16;
            const double before=wetness();
            for(int i=0;i<hz;++i){
                GammaR4::Tick tick{};
                if(!GammaR4::step(session,1./hz,tick))return 17;
            }
            const double delta=wetness()-before;
            fprintf(stderr,"R4 rain %d at %d Hz wetness delta %.6f\n",rain,hz,delta);
            if(before<.1||!std::isfinite(delta)||std::abs(delta-(rain?.0465:-.0255))>.0001)return 18;
        }
    }
    return 0;
}

static int checkHands(GammaR4::Session* session)
{
    auto run=[&](const char* code){
        GammaPlay::Reply reply{};
        const bool ok=GammaR4::direct(session,code,reply);
        fprintf(stderr,"GRE hands %d %s\n",reply.status,reply.text);
        return ok&&!reply.status;
    };
    std::vector<unsigned char> pixels;
    auto frames=[&](int count){
        for(int i=0;i<count;++i){
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
            unsigned dims[3]{};
            GammaPlay::Camera view{};
            if(GammaR4::image(session,dims,nullptr,0,&view,nullptr)){
                if(view.rgba16f)return false;
                pixels.resize(dims[0]*dims[1]*4);
                if(!GammaR4::image(session,dims,pixels.data(),unsigned(pixels.size()),&view,nullptr))return false;
            }
        }
        return !pixels.empty();
    };
    if(!frames(45)||!run(R"LUA(
        assert(not game.actor_weapon_lowered())
        local actor=db.actor
        local slot=actor:item_in_slot(2) and 2 or 1
        assert(actor:item_in_slot(slot),"expected a weapon on Zaton")
        actor:activate_slot(slot)
        return "equip "..actor:item_in_slot(slot):section()
    )LUA"))return 20;
    if(!frames(90)||!run(R"LUA(
        local actor=db.actor
        assert(actor:active_item(),"no active weapon")
        game.actor_lower_weapon(true)
        assert(game.actor_weapon_lowered())
        local path=system_ini():r_string("medkit","visual")
        local first=actor:add_attachment("gre_pickup",path)
        assert(first:valid() and first:set_type(0) and not first:set_type(9))
        assert(not first:set_scale(0) and not first:set_parent_bone(-1))
        assert(first:set_parent_bone(27) and first:set_scale(0.65))
        assert(not actor:add_attachment("gre_pickup","../missing"):valid())
        assert(first:valid(),"invalid replacement discarded original")
        gre_hand_test=first
        return actor:active_item():section().." with "..path
    )LUA"))return 21;
    if(!frames(32)||!run(R"LUA(
        game.actor_lower_weapon(false)
        assert(not game.actor_weapon_lowered())
        local path=system_ini():r_string("medkit","visual"):gsub("%.ogf$","")
        local next=db.actor:add_attachment("gre_pickup",path)
        assert(not gre_hand_test:valid() and not gre_hand_test:set_scale(1))
        assert(next:valid() and next:set_parent_bone(6) and next:set_scale(0.5))
        gre_hand_test=next
        return "replaced"
    )LUA"))return 22;
    if(!frames(32)||!run(R"LUA(
        assert(db.actor:remove_attachment("gre_pickup"))
        assert(not db.actor:remove_attachment("gre_pickup"))
        assert(not gre_hand_test:valid() and not gre_hand_test:set_parent_bone(27))
        gre_hand_test=nil
        return "removed"
    )LUA"))return 23;
    return frames(2)?0:24;
}

static int checkEvents(GammaR4::Session* session)
{
    auto run=[&](const char* code){
        GammaPlay::Reply reply{};
        const bool ok=GammaR4::direct(session,code,reply);
        fprintf(stderr,"GRE events %d %s\n",reply.status,reply.text);
        return ok&&!reply.status;
    };
    auto advance=[&](int count,bool jump=false,bool fire=false,bool aim=false){
        GammaPlay::Input input{};
        input.keys[0x39]=jump;
        input.buttons=fire?1:(aim?2:0);
        for(int i=0;i<count;++i){
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
        }
        return true;
    };
    if(!advance(45)||!run(R"LUA(
        local c=gre_events
        assert(c,"event subscribers missing: "..tostring(ini_file("script.ltx"):r_string("common","script")))
        assert(c.load==1 and c.first==1 and c.updates>0,"load="..c.load.." first="..c.first.." ticks="..c.updates)
        local trace=""
        local observer={gre_test=function(self,n) trace=trace.."O"..n end}
        local function added() trace=trace.."B" end
        local function remove()
            trace=trace.."A"
            UnregisterScriptCallback("gre_test",remove)
            UnregisterScriptCallback("gre_test",observer)
            RegisterScriptCallback("gre_test",added)
        end
        RegisterScriptCallback("gre_test",remove)
        RegisterScriptCallback("gre_test",observer)
        SendScriptCallback("gre_test",1)
        RegisterScriptCallback("gre_test",observer)
        RegisterScriptCallback("gre_test",observer)
        SendScriptCallback("gre_test",2)
        assert(trace=="ABO2","mutation: "..trace)
        UnregisterScriptCallback("gre_test",observer)
        UnregisterScriptCallback("gre_test",added)
        c.arm(db.actor:item_in_slot(2) and 2 or 1)
        return "load="..c.load.." first="..c.first.." ticks="..c.updates.." listeners="..trace
    )LUA"))return 30;
    if(!advance(95)||!run(R"LUA(
        local c=gre_events
        game.actor_lower_weapon(true)
        game.actor_lower_weapon(true)
        game.actor_lower_weapon(false)
        game.actor_lower_weapon(false)
        assert(c.cancelled==1,"cancelled="..c.cancelled)
        assert(c.lower==1 and c.raise==1,"lower="..c.lower.." raise="..c.raise)
        c.block=true
        c.ammo=db.actor:active_item():get_ammo_in_magazine()
        assert(c.ammo>0,"empty weapon")
        return "cancelled="..c.cancelled.." lower="..c.lower.." raise="..c.raise.." ammo="..c.ammo
    )LUA"))return 31;
    if(!advance(4,false,true)||!advance(20)||!run(R"LUA(
        local c=gre_events
        assert(c.veto==1 and c.shots==0 and db.actor:active_item():get_ammo_in_magazine()==c.ammo,
            "blocked press="..c.veto.." shots="..c.shots)
        c.block=false
        return "fire blocked"
    )LUA"))return 32;
    if(!advance(3,false,true)||!advance(45)||!run(R"LUA(
        local c=gre_events
        assert(c.shots==1 and c.veto==2 and db.actor:active_item():get_ammo_in_magazine()==c.ammo-1,
            "allowed press="..c.veto.." shots="..c.shots)
        c.testingZoom=true
        return "shots="..c.shots
    )LUA"))return 33;
    if(!advance(30,false,false,true)||!advance(30)||!run(R"LUA(
        local c=gre_events
        c.testingZoom=false
        assert(c.zoom=="inout","zoom="..c.zoom)
        return "zoom="..c.zoom
    )LUA"))return 37;
    if(!advance(5,true)||!advance(110)||!run(R"LUA(
        local c=gre_events
        local msg="keys="..c.keys.."/"..c.hold.."/"..c.release.." jump="..c.jump.." land="..c.land
        assert(c.keys==1 and c.hold>0 and c.release==1 and c.jump==1 and c.land==1,msg)
        assert(c.load==1 and c.first==1,"repeated first tick")
        assert(c.beforePress==c.keys and c.beforeHold==c.hold,"key order mismatch")
        assert(c.spawns>0,"missing network spawns")
        c.startHealth=db.actor.health
        c.strike()
        return msg.." spawns="..c.spawns
    )LUA"))return 34;
    if(!advance(15)||!run(R"LUA(
        local c=gre_events
        assert(c.before==1 and c.hits==0,"before="..c.before.." hits="..c.hits)
        c.strike()
        assert(db.actor.health>=c.startHealth-0.001,"health lost on blocked hit")
        return "hit blocked health="..db.actor.health
    )LUA"))return 35;
    if(!advance(15)||!run(R"LUA(
        local c=gre_events
        local msg="before="..c.before.." hits="..c.hits.." health="..db.actor.health
        assert(c.before==2 and c.hits==1 and db.actor.health<c.startHealth,msg)
        return msg
    )LUA"))return 36;
    return 0;
}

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
    // Feed the actual session the original prefix lengths. Older scenes
    // must not silently enable the new surface overrides.
    WeatherProfile p;
    p.preset(2);
    int packet[WeatherProfile::words+1]{};
    std::copy_n(p.values,WeatherProfile::Count,packet+1);
    const auto* bytes=reinterpret_cast<const unsigned char*>(packet);
    const int lengths[]={WeatherProfile::SkyX,WeatherProfile::StartHour,WeatherProfile::WetMaterials,WeatherProfile::Count};
    for(int version=0;version!=4;++version){
        packet[0]=0x31575247+(version<<24);
        const unsigned size=(1+lengths[version])*sizeof(int);
        WeatherProfile imported;
        if(!imported.decode(packet[0],packet+1,size-sizeof(int)) ||
            imported.values[WeatherProfile::WetMaterials] ||
            !GammaR4::profile(session,bytes,size) || GammaR4::profile(session,bytes,size-1) ||
            GammaR4::profile(session,bytes,size+1))return 7;
    }
    packet[WeatherProfile::PuddleEdge+1]=100;
    if(GammaR4::profile(session,bytes,WeatherProfile::words*sizeof(int)) || !GammaR4::profile(session,nullptr,0))return 8;
    const auto deadline=GetTickCount64()+120000;
    while(GetTickCount64()<deadline){
        GammaR4::Tick tick{};
        if(!GammaR4::step(session,1./60,tick))return 4;
        if(!tick.ready||tick.loading)continue;
        GammaPlay::Reply result{};
        const char* check=R"LUA(
            local actor=db.actor
            assert(actor and level.name()=="zaton","expected player on Zaton")
            assert(not level.gamma_set_surface("Rain",12),"material keys only")
            assert(not level.gamma_set_surface("PuddleEdge",100),"out of range")
            assert(level.gamma_set_surface("PuddleGloss",0),"zero gloss")
            assert(level.gamma_set_surface("WetMaterials",1),"enable wet materials")
            level.gamma_reset_surface()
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
        if(!ran||result.status)return 5;
        if(argc>3&&!wcscmp(argv[3],L"--events"))return checkEvents(session);
        if(argc>3&&!wcscmp(argv[3],L"--hands"))return checkHands(session);
        return argc>3&&!wcscmp(argv[3],L"--surfaces") ? checkSurface(session) : 0;
    }
    return 6;
}
