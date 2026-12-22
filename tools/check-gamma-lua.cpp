#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <vector>
#include <string>
#include <cmath>
#include <cstdlib>
#include "../engine/GammaWeatherProfile.inl"
#include "../engine/GammaR4Session.h"

static int checkRainTiming(GammaR4::Session* session,bool ssr=false)
{
    WeatherProfile weather;
    weather.preset(0);
    weather.wetPreset();
    unsigned dims[3]{};
    GammaPlay::Camera camera{},start{};
    std::vector<unsigned char> pixels;
    // Hold the same view for the cost comparison. Walk and pan only afterwards.
    struct Case {int rain,wet,frames;bool drops,walk,low;};
    const Case cases[]={{0,0,96,true,false,false},{100,50,96,true,false,false},
        {100,25,96,false,false,false},{0,75,96,true,false,false},
        {0,90,180,true,true,false},{0,35,240,true,true,true}};
    const int scales[]={100,100,75,50,50,50};
    const int weights[]={0,60,60,60,60,0};
    int phase=0;
    for(auto test:cases){
        if(ssr){
            test={0,100,96,false,false,false};
            weather.values[WeatherProfile::GroundFilm]=100;
            weather.values[WeatherProfile::PuddleRipples]=0;
            weather.values[WeatherProfile::SSRResolution]=scales[phase];
            weather.values[WeatherProfile::SSRHistory]=weights[phase];
            weather.values[WeatherProfile::SSRBlur]=phase<4?25:0;
        }
        // At QHD the normal cutoff can be beyond the visible geometry.
        // Use the supported low LOD setting only for the last walking segment.
        if(test.low){
            GammaPlay::Reply reply{};
            if(!GammaR4::direct(session,"get_console():execute('r__geometry_lod 0.1') return 1",reply)||reply.status)return 23;
        }
        weather.values[WeatherProfile::Rain]=test.rain;
        weather.values[WeatherProfile::Wet]=test.wet;
        weather.values[WeatherProfile::ObjectDrops]=weather.values[WeatherProfile::ObjectRunoff]=test.drops?100:0;
        int packet[WeatherProfile::words]={WeatherProfile::magic};
        std::copy_n(weather.values,WeatherProfile::Count,packet+1);
        if(!GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet)))return 19;
        unsigned captured=0;
        for(int i=0;i<test.frames;++i){
            GammaPlay::Input input{};
            if(phase==0 && camera.dy>-.3f)input.dy=20;
            if(test.walk){input.keys[0x11]=1;input.dx=test.low?-2:2;}
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return 20;
            if(!GammaR4::image(session,dims,nullptr,0,&camera,nullptr))continue;
            ++captured;
            pixels.resize(dims[0]*dims[1]*4);
            if(!GammaR4::image(session,dims,pixels.data(),unsigned(pixels.size()),&camera,nullptr))return 21;
        }
        fprintf(stderr,"R4 phase %d %ux%u camera %.3f %.3f %.3f pitch %.3f\n",
            phase,dims[0],dims[1],camera.x,camera.y,camera.z,camera.dy);
        if(!captured||dims[0]!=2560||dims[1]!=1440||camera.dy>-.25f)return 21;
        if(!phase)start=camera;
        else if(!test.walk && (std::hypot(camera.x-start.x,camera.z-start.z)>.02f ||
            std::abs(camera.dy-start.dy)>.01f))return 24;
        ++phase;
    }
    if(ssr)return 0;
    const float travel=std::hypot(camera.x-start.x,camera.z-start.z);
    fprintf(stderr,"R4 travel %.3f m\n",travel);
    return travel>15.f ? 0 : 22;
}

static auto runScript(GammaR4::Session* session,const char* scenario)
{
    return [session,scenario](const char* code){
        GammaPlay::Reply reply{};
        const bool ok=GammaR4::direct(session,code,reply);
        fprintf(stderr,"GRE %s %d %s\n",scenario,reply.status,reply.text);
        return ok&&!reply.status;
    };
}

static bool saveFrame(const char* path,const unsigned* dims,const std::vector<unsigned char>& rgba)
{
    BITMAPFILEHEADER header{};
    BITMAPINFOHEADER info{};
    header.bfType=0x4d42;
    header.bfOffBits=sizeof(header)+sizeof(info);
    header.bfSize=header.bfOffBits+DWORD(rgba.size());
    info.biSize=sizeof(info);
    info.biWidth=LONG(dims[0]);info.biHeight=-LONG(dims[1]);
    info.biPlanes=1;info.biBitCount=32;
    auto pixels=rgba;
    for(size_t i=0;i<pixels.size();i+=4)std::swap(pixels[i],pixels[i+2]);
    FILE* out=nullptr;
    if(fopen_s(&out,path,"wbx"))return false;
    const bool ok=fwrite(&header,sizeof(header),1,out)==1 && fwrite(&info,sizeof(info),1,out)==1 &&
        fwrite(pixels.data(),1,pixels.size(),out)==pixels.size();
    return fclose(out)==0 && ok;
}

// Render two identical controls and a reversible surface change on Zaton.
// Only count pixels whose response exceeds temporal noise in both directions.
static int checkSurface(GammaR4::Session* session,bool reflections=false,bool compare=false,bool water=false,bool details=false)
{
    WeatherProfile weather;
    weather.preset(0);
    weather.values[WeatherProfile::Wet]=100;
    weather.values[WeatherProfile::Rain]=0;
    const bool trees=wcsstr(GetCommandLineW(),L"--gre-ssr-trees")!=nullptr;
    const bool cycles=wcsstr(GetCommandLineW(),L"--gre-cycles")!=nullptr;
    const bool gammaVisuals=wcsstr(GetCommandLineW(),L"--gamma-visuals")!=nullptr;
    if(cycles){
        weather.wetPreset();
        if(gammaVisuals){
            weather.values[WeatherProfile::WaterOptics]=1;
            weather.values[WeatherProfile::DetailTextures]=1;
            weather.values[WeatherProfile::ParallaxMaps]=1;
            weather.values[WeatherProfile::Occlusion]=1;
            weather.values[WeatherProfile::ShaftMode]=3;
            weather.values[WeatherProfile::SSRStrength]=100;
            weather.values[WeatherProfile::GroundFilm]=100;
            weather.values[WeatherProfile::PuddleGloss]=100;
        }
        weather.values[WeatherProfile::CycleWeather]=1;
        weather.values[WeatherProfile::EyeAdaptation]=1;
        weather.values[WeatherProfile::Exposure]=gammaVisuals?75:30;
        weather.values[WeatherProfile::DarkMs]=470;
        weather.values[WeatherProfile::Rain]=73;
        weather.values[WeatherProfile::DayMinutes]=0;
        weather.values[WeatherProfile::FrontSeconds]=0;
    }
    const bool shafts=wcsstr(GetCommandLineW(),L"--gre-shafts")!=nullptr;
    if(shafts){
        weather.values[WeatherProfile::Elevation]=11;
        weather.values[WeatherProfile::Azimuth]=-10;
        weather.values[WeatherProfile::Intensity]=78;
        weather.values[WeatherProfile::Cloud]=8;
        weather.values[WeatherProfile::Speed]=weather.values[WeatherProfile::Gusts]=0;
        weather.values[WeatherProfile::EyeAdaptation]=1;
        weather.values[WeatherProfile::Metering]=weather.values[WeatherProfile::Bloom]=0;
        weather.values[WeatherProfile::ShaftMode]=3;
        weather.values[WeatherProfile::Shafts]=0;
    }
    if(wcsstr(GetCommandLineW(),L"--gre-ao")){
        weather.values[WeatherProfile::Elevation]=65;
        weather.values[WeatherProfile::Azimuth]=105;
        weather.values[WeatherProfile::DayMinutes]=0;
        weather.values[WeatherProfile::Intensity]=36;
        weather.values[WeatherProfile::Speed]=0;
        weather.values[WeatherProfile::Gusts]=0;
    }
    if(details){
        weather.values[WeatherProfile::DetailTextures]=1;
        weather.values[WeatherProfile::ParallaxMaps]=1;
        weather.values[WeatherProfile::Wet]=0;
    }
    if(water){
        weather.values[WeatherProfile::WaterOptics]=1;
        weather.values[WeatherProfile::WaterTurbidity]=20;
        weather.values[WeatherProfile::Speed]=55;
        weather.values[WeatherProfile::Gusts]=0;
    }
    if(reflections){
        weather.wetPreset();
        weather.values[WeatherProfile::GroundFilm]=100;
        weather.values[WeatherProfile::PuddleRipples]=0;
        weather.values[WeatherProfile::SSRStrength]=compare?100:0;
    }
    int packet[WeatherProfile::words]={WeatherProfile::magic};
    std::copy_n(weather.values,WeatherProfile::Count,packet+1);
    if(!GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet)))return 9;
    unsigned dims[3]{};
    GammaPlay::Camera camera{};
    std::vector<unsigned char> rgba;
    auto frames=[&](int count,int turn=0,double interval=1./60,bool sky=false,int pitch=0){
        for(int i=0;i<count;++i){
            GammaPlay::Input input{};
            if(shafts || trees || cycles)input.dy=pitch;
            else if(sky){if(camera.dy<.3f)input.dy=-20;}
            else if(camera.dy>(water?-.39f:reflections?-.25f:wcsstr(GetCommandLineW(),L"--gre-ao")?-.48f:-.72f))input.dy=water?12:reflections?18:60;
            input.dx=turn;
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,interval,tick))return false;
            if(!GammaR4::image(session,dims,nullptr,0,&camera,nullptr))continue;
            if(!dims[0]||!dims[1]||camera.rgba16f)return false;
            rgba.resize(dims[0]*dims[1]*4);
            if(!GammaR4::image(session,dims,rgba.data(),unsigned(rgba.size()),&camera,nullptr))return false;
        }
        return !rgba.empty();
    };
    if(!frames(72))return 10;
    if(cycles){
        auto run=runScript(session,"R4 cycle");
        if(gammaVisuals && (!run("level.set_weather('gre_atmo_w_rain1',true) return level.get_weather()") || !frames(365,0,1./30)))return 182;
        if(wcsstr(GetCommandLineW(),L"--cycle-shots")){
            if(!run(R"LUA(
                local a=db.actor
                assert(math.abs(get_console():get_float("cam_fov")-90)<.01,"camera field of view")
                gre_shotgun=alife():create("wpn_spas12",a:position(),a:level_vertex_id(),a:game_vertex_id(),a:id()).id
                return gre_shotgun
            )LUA") || !frames(40) || !run(R"LUA(
                local a=db.actor
                local gun=assert(level.object_by_id(gre_shotgun))
                if a:item_in_slot(2) and a:item_in_slot(2):id()==gre_shotgun then
                    a:activate_slot(2)
                else
                    a:make_item_active(gun)
                end
                a:set_actor_position(vector():set(-120,19.81,-348))
                return gun:section()
            )LUA") || !frames(155) || !run(R"LUA(
                local gun=assert(db.actor:active_item(),"no active weapon")
                assert(gun:id()==gre_shotgun,gun:section())
                db.actor:set_actor_direction(level.get_weather()=="gre_atmo_w_rain1" and 1.55 or -.33)
                return gun:section()
            )LUA") || !frames(8,0,1./60,false,10) || !frames(42))return 176;
        }
        auto show=[&](const char* phase){
            if(wcsstr(GetCommandLineW(),L"--cycle-shots")&&!saveFrame((std::string(phase)+".bmp").c_str(),dims,rgba))return false;
            fprintf(stderr,"%s ",phase);
            return run(R"LUA(
                local e=level.environment():current()
                assert(math.abs(e.rain_density-level.rain_factor())<.00001)
                if gre_shotgun then assert(math.abs(device().fov-90)<.05,"rendered FOV "..device().fov) end
                return string.format("%s %02d:%02d fov=%.2f rain=%.4f fog=%.4f range=%.2f sky=%.5f ambient=%.5f film=%.5f shafts=%.3f",
                    level.get_weather(),level.get_time_hours(),level.get_time_minutes(),device().fov,e.rain_density,e.fog_density,e.fog_distance,
                    e.sky_color.x,e.ambient.x,level.rain_wetness(),e.sun_shafts_intensity)
            )LUA");
        };
        if(gammaVisuals){
            if(!run(R"LUA(
                level.set_weather("gre_atmo_w_rain1",true)
                assert(level.get_weather()=="gre_atmo_w_rain1")
                return level.get_weather()
            )LUA") || !frames(208,0,1./30) || !show("rain"))return 177;
            if(!run(R"LUA(
                assert(level.rain_factor()>.6)
                level.set_weather("gre_atmo_w_partly1",true)
                return level.get_weather()
            )LUA") || !frames(90) || !show("clearing"))return 178;
            if(wcsstr(GetCommandLineW(),L"--inspect-grass")){
                auto probe=[&](const char* name,const char* code){
                    return run(code)&&frames(13)&&show(name);
                };
                if(!probe("raw","get_console():execute('r2_aa_mode opt_noaa') assert(level.gamma_set_surface('SSRBlur',0)) return 1") ||
                   !probe("filtered","level.gamma_reset_surface() return 1") ||
                   !probe("ssr","assert(level.gamma_set_surface('SSRStrength',0)) return 1") ||
                   !probe("ao","level.gamma_reset_surface() assert(level.gamma_set_surface('AoStrength',0)) assert(level.gamma_set_surface('SunContact',0)) return 1") ||
                   !probe("shadow","level.gamma_reset_surface() get_console():execute('r2_sun_details off') return 1") ||
                   !probe("film","get_console():execute('r2_sun_details on') assert(level.gamma_set_surface('GroundFilm',0)) assert(level.gamma_set_surface('PuddleSize',0)) return 1") ||
                   !probe("smaa","level.gamma_reset_surface() get_console():execute('r2_aa_mode opt_smaa') return 1") ||
                   !probe("fxaa","get_console():execute('r2_aa_mode opt_fxaa') return 1"))return 185;
                return 0;
            }
            if(!run(R"LUA(
                assert(level.rain_factor()<.01)
                db.actor:set_actor_position(vector():set(36,-6.1,130))
                db.actor:set_actor_direction(2.04)
                return 1
            )LUA") || !frames(6,0,1./60,false,-9) || !frames(95) || !show("overlook"))return 179;
            if(!run("db.actor:set_actor_direction(0) return 1")||!frames(55)||!show("river"))return 183;
            if(!run(R"LUA(
                level.change_game_time(0,9,20)
                return 1
            )LUA") || !frames(36) || !run(R"LUA(
                db.actor:set_actor_direction(-1.7)
                level.set_weather("gre_atmo_w_clear1",true)
                return level.get_weather()
            )LUA") || !frames(115) || !show("sunset"))return 180;
            if(!run(R"LUA(
                level.change_game_time(0,11,44)
                return 1
            )LUA") || !frames(36) || !run(R"LUA(
                db.actor:set_actor_direction(2.04)
                level.set_weather("gre_atmo_w_foggy1",true)
                return level.get_weather()
            )LUA") || !frames(115) || !show("mist"))return 181;
            if(!run("db.actor:set_actor_direction(0) return 1")||!frames(55)||!show("river_mist"))return 184;
            return 0;
        }
        if(!run(R"LUA(
            assert(not level.gamma_set_surface("CycleWeather",2))
            assert(not level.gamma_set_surface("CycleRain",-1))
            assert(not level.gamma_set_surface("CycleFog",201))
            assert(not level.gamma_set_surface("NightLight",-101))
            assert(not level.is_wfx_playing())
            level.set_weather("default_thunder",true)
            return level.get_weather()
        )LUA") || !frames(68) || !show("rain"))return 166;
        if(!run(R"LUA(
            local e=level.environment():current()
            assert(level.get_weather()=="default_thunder" and e.rain_density>.8 and e.fog_density>.1)
            gre_cycle={rain=e.rain_density,fog=e.fog_density,sky=e.sky_color.x,film=level.rain_wetness()}
            assert(level.gamma_set_surface("CycleRain",50))
            assert(level.gamma_set_surface("CycleFog",75))
            assert(level.gamma_set_surface("NightLight",100))
            return 1
        )LUA") || !frames(12) || !show("scaled"))return 167;
        if(!run(R"LUA(
            local e=level.environment():current()
            assert(math.abs(e.rain_density-gre_cycle.rain*.50)<.01 and math.abs(e.fog_density-gre_cycle.fog*.75)<.01)
            assert(math.abs(e.sky_color.x-gre_cycle.sky)<.01 and level.rain_wetness()>=gre_cycle.film)
            level.gamma_reset_surface()
            level.set_weather("default_clear",false)
            return level.get_weather()
        )LUA") || !frames(4) || !show("deferred"))return 168;
        if(!run(R"LUA(
            assert(level.get_weather()=="default_clear" and level.rain_factor()>.8)
            level.change_game_time(0,3,0)
            return 1
        )LUA") || !frames(24) || !show("transition"))return 169;
        if(!run("assert(level.rain_factor()>.01 and level.rain_factor()<.95) level.change_game_time(0,2,0) return 1") ||
            !frames(72) || !show("clear"))return 175;
        if(!run(R"LUA(
            assert(level.rain_factor()<.01)
            gre_cycle.film=level.rain_wetness()
            assert(level.gamma_set_surface("CycleWeather",0))
            return 1
        )LUA") || !frames(5) || !show("authored"))return 170;
        if(!run(R"LUA(
            assert(math.abs(level.rain_factor()-.73)<.001)
            assert(math.abs(level.rain_wetness()-gre_cycle.film)<.01,"wetness jump")
            level.gamma_reset_surface()
            level.change_game_time(0,9,0)
            level.set_weather("default_clear",true)
            return 1
        )LUA") || !frames(145) || !show("night"))return 171;
        if(!run(R"LUA(
            local e=level.environment():current()
            assert(level.rain_factor()<.01)
            gre_cycle.sky=e.sky_color.x
            gre_cycle.ambient=e.ambient.x
            assert(level.gamma_set_surface("NightLight",100))
            return 1
        )LUA") || !frames(110) || !show("bright"))return 172;
        if(!run(R"LUA(
            local e=level.environment():current()
            assert(math.abs(e.sky_color.x-gre_cycle.sky-.10)<.005 and math.abs(e.ambient.x-gre_cycle.ambient-.002)<.0005)
            level.gamma_reset_surface()
            return 1
        )LUA") || !frames(110) || !show("reset"))return 173;
        if(!run("assert(math.abs(level.environment():current().sky_color.x-gre_cycle.sky)<.005) gre_cycle=nil return 1"))return 174;
        return 0;
    }
    // Optional final-colour review inside the isolated test directory.
    auto capture=[&](const char* path){
        if(!wcsstr(GetCommandLineW(),water?L"--inspect-water":L"--inspect-ssr"))return true;
        return saveFrame(path,dims,rgba);
    };
    if(shafts){
        auto run=runScript(session,"shafts");
        if(dims[0]!=1280 || dims[1]!=720 || !run(R"(
            assert(not level.gamma_set_surface("Shafts",201))
            assert(not level.gamma_set_surface("ShaftMode",4))
            assert(not level.gamma_set_surface("ShaftLength",19))
            assert(not level.gamma_set_surface("ShaftRadius",201))
            db.actor:set_actor_position(vector():set(-120,19.81,-348))
            db.actor:set_actor_direction(0)
            return 1
        )")||!frames(170))return 143;
        // SetActorDirection resets pitch. Apply a fixed input sequence instead
        // of accumulating pitch while waiting for an asynchronous readback.
        if(!frames(11,0,1./60,false,-10)||!frames(10)||camera.dy<.18f||camera.dy>.21f)return 158;
        const auto start=camera;
        fprintf(stderr,"R4 shafts camera %.3f %.3f %.3f\n",start.dx,start.dy,start.dz);
        const char* names[]={"base.bmp","screen.bmp","volume.bmp","both.bmp","short.bmp","reset.bmp"};
        std::vector<unsigned char> shots[6];
        for(int i=0;i<6;i++){
            char code[360];
            std::snprintf(code,sizeof code,
                "assert(level.gamma_set_surface('ShaftMode',%d)) assert(level.gamma_set_surface('Shafts',%d)) "
                "assert(level.gamma_set_surface('ShaftLength',%d)) assert(level.gamma_set_surface('ShaftRadius',%d)) return 1",
                i==1||i==4?1:i==2?2:3,i==0||i==5?0:100,i==4?30:100,i==4?55:100);
            if(!run(code)||!frames(5))return 144;
            if(std::abs(camera.x-start.x)+std::abs(camera.y-start.y)+std::abs(camera.z-start.z)>.01f ||
               std::abs(camera.dy-start.dy)+std::abs(camera.dx-start.dx)>.001f)return 145;
            shots[i]=rgba;
            if(wcsstr(GetCommandLineW(),L"--inspect-shafts")&&!saveFrame(names[i],dims,rgba))return 146;
        }
        double gain[5]{};
        for(int i:{1,2,3,4}){
            int stable=0,darker=0,lighter=0,clipped=0;
            double sum=0;
            for(unsigned y=65;y<570;++y)for(unsigned x=265;x<1040;++x){
                const auto p=4*(1280*y+x)+1;
                if(std::abs(int(shots[0][p])-int(shots[5][p]))>2)continue;
                ++stable;
                const int diff=int(shots[i][p])-int(shots[0][p]);
                darker+=diff<=-3;
                lighter+=diff>=3;
                clipped+=shots[i][p]>=254 && shots[0][p]<250;
                sum+=diff;
            }
            fprintf(stderr,"R4 shafts %s stable=%d darker=%d lighter=%d clipped=%d gain=%.2f\n",
                names[i],stable,darker,lighter,clipped,sum/std::max(1,stable));
            gain[i]=sum/std::max(1,stable);
            if(stable<150000 || clipped>stable/1000 || lighter<stable/50 || gain[i]<.25)return 150;
        }
        // A combined pass must not apply both full exposures, nor ignore one of them.
        if(!(gain[4]<gain[1]*.65 && gain[1]<gain[3] && gain[3]<gain[2]))return 151;

        // Replay the same mouse input, bracketing a hybrid sweep with two unlit sweeps.
        // Measure the shaft contribution at matching poses, rejecting animated pixels.
        constexpr int steps=32;
        struct Sample { bool outbound; GammaPlay::Camera eye; std::vector<unsigned char> green; };
        std::vector<Sample> path[3];
        for(int pass=0;pass<3;++pass){
            if(!run(pass==1?"assert(level.gamma_set_surface('Shafts',100)) return 1":
                            "level.gamma_reset_surface() return 1") || !frames(10))return 152;
            for(int t=0;t<steps+4;++t){
                // Play readback is non-blocking. Give reference poses time to reach
                // the CPU, while keeping the lit trajectory at full camera speed.
                if(!frames(1,t>=steps?0:t<steps/2?6:-6) || (pass!=1 && !frames(3)))return 153;
                const auto& last=path[pass].empty()?start:path[pass].back().eye;
                if(std::hypot(camera.dx-last.dx,camera.dz-last.dz)<.001f)continue;
                if(std::abs(camera.dy-start.dy)>.001f || std::hypot(camera.x-start.x,camera.z-start.z)>.01f ||
                   std::abs(camera.y-start.y)>.01f)return 154;
                const bool outbound=camera.dx>last.dx;
                auto& point=path[pass].emplace_back();
                point.outbound=outbound;
                point.eye=camera;
                for(unsigned y=65;y<570;y+=4)for(unsigned x=265;x<1040;x+=4)
                    point.green.push_back(rgba[4*(1280*y+x)+1]);
                if(pass==1 && t==steps/2 && wcsstr(GetCommandLineW(),L"--inspect-shafts") &&
                   !saveFrame("turn.bmp",dims,rgba))return 155;
            }
        }
        // Match monotonically so a pose on the way out cannot be reused on return.
        auto match=[&](int pass,size_t& next,const Sample& lit)->const Sample*{
            for(size_t i=next;i<path[pass].size();++i){
                const auto& sample=path[pass][i];
                if(sample.outbound==lit.outbound && std::hypot(sample.eye.dx-lit.eye.dx,sample.eye.dz-lit.eye.dz)<.001f){
                    next=i+1;
                    return &sample;
                }
            }
            return nullptr;
        };
        double minGain=255,maxJump=0,prev=0,travel=0;
        size_t a=0,b=0;
        int matched=0;
        for(const auto& lit:path[1]){
            auto before=match(0,a,lit),after=match(2,b,lit);
            if(!before || !after)continue;
            travel=std::max(travel,double(std::hypot(lit.eye.dx-start.dx,lit.eye.dz-start.dz)));
            int stable=0,clipped=0;
            double sum=0;
            for(size_t p=0;p<lit.green.size();++p){
                const int off=before->green[p],on=lit.green[p],reset=after->green[p];
                if(std::abs(off-reset)>2)continue;
                ++stable;
                sum+=on-.5*(off+reset);
                clipped+=on>=254 && std::max(off,reset)<250;
            }
            if(stable<8000 || clipped>stable/1000)return 156;
            const double mean=sum/stable;
            if(matched++)maxJump=std::max(maxJump,std::abs(mean-prev));
            minGain=std::min(minGain,mean);
            prev=mean;
        }
        fprintf(stderr,"R4 shafts sweep poses=%zu/%zu/%zu matched=%d travel=%.4f minimum=%.2f maxJump=%.2f\n",
            path[0].size(),path[1].size(),path[2].size(),matched,travel,minGain,maxJump);
        if(matched<steps*3/4 || travel<.18 || minGain<1. || maxJump>gain[3]*.3)return 157;
        if(!run("db.actor:set_actor_direction(3.14159) return 1")||!frames(24)||camera.dz<.8f)return 148;
        if(!run("assert(level.gamma_set_surface('ShaftMode',1)) assert(level.gamma_set_surface('Shafts',93)) return 1")||
            !frames(8)||camera.dz<.8f)return 149;
        if(!run("level.gamma_reset_surface() return 1")||!frames(5))return 147;
        return 0;
    }
    if(wcsstr(GetCommandLineW(),L"--gre-ao")){
        auto run=runScript(session,"occlusion");
        if(dims[0]!=1280||dims[1]!=720||!run(R"(
            assert(not level.gamma_set_surface("AoStrength",151))
            assert(not level.gamma_set_surface("AoRadius",4))
            assert(not level.gamma_set_surface("AoRange",101))
            assert(not level.gamma_set_surface("SunContact",-1))
            assert(level.gamma_set_surface("Occlusion",1))
            assert(level.gamma_set_surface("AoStrength",0))
            assert(level.gamma_set_surface("SunContact",0))
            assert(level.gamma_set_surface("EyeAdaptation",1))
            assert(level.gamma_set_surface("Metering",0))
            assert(level.gamma_set_surface("Bloom",0))
            db.actor:set_actor_position(vector():set(115,2.04,178))
            db.actor:set_actor_direction(0)
            return 1
        )")||!frames(185))return 132;
        const auto start=camera;
        std::vector<unsigned char> shots[5];
        const char* names[]={"base.bmp","occlusion.bmp","neutral.bmp","sun.bmp","reset.bmp"};
        for(int i=0;i<5;i++){
            char code[190];
            std::snprintf(code,sizeof code,"assert(level.gamma_set_surface('AoStrength',%d)) assert(level.gamma_set_surface('SunContact',%d)) return 1",i==1?100:0,i==3?100:0);
            if(!run(code)||!frames(i==1?18:4))return 133;
            if(std::abs(camera.x-start.x)+std::abs(camera.y-start.y)+std::abs(camera.z-start.z)>.01f ||
               std::abs(camera.dy-start.dy)+std::abs(camera.dx-start.dx)>.001f)return 134;
            shots[i]=rgba;
            if(wcsstr(GetCommandLineW(),L"--inspect-ao")&&!saveFrame(names[i],dims,rgba))return 135;
        }
        for(int i:{1,3}){
            int steady=0,darker=0,lighter=0;
            for(unsigned y=80;y<566;y++)for(unsigned x=280;x<960;x++){
                const auto p=4*(1280*y+x)+1;
                if(std::abs(shots[i-1][p]-shots[i+1][p])>1)continue;
                ++steady;
                const int diff=shots[i-1][p]-shots[i][p];
                darker+=diff>=2;
                lighter+=diff<=-2;
            }
            fprintf(stderr,"R4 AO %s stable=%d darker=%d lighter=%d\n",names[i],steady,darker,lighter);
            if(i==1 && (steady<100000 || darker<5000 || darker<4*lighter))return 137;
        }
        if(!run("db.actor:set_actor_position(vector():set(-120,19.81,-348)) return 1")||!frames(90))return 138;
        // The deck is mostly in shade. Test direct contact on the open road
        // between two neutral frames, discounting moving foliage and HUD.
        if(!run("db.actor:set_actor_direction(1) return 1")||!frames(30))return 139;
        const auto road=camera;
        for(int i=0;i<3;i++){
            if(!run(i==1?"assert(level.gamma_set_surface('SunContact',100)) return 1":"assert(level.gamma_set_surface('SunContact',0)) return 1")||!frames(3))return 140;
            if(std::abs(camera.x-road.x)+std::abs(camera.y-road.y)+std::abs(camera.z-road.z)>.01f ||
               std::abs(camera.dy-road.dy)+std::abs(camera.dx-road.dx)>.001f)return 141;
            shots[i]=rgba;
        }
        int darker=0,lighter=0,steady=0;
        for(unsigned y=20;y<630;y++)for(unsigned x=220;x<1120;x++){
            const auto p=4*(1280*y+x)+1;
            if(std::abs(shots[0][p]-shots[2][p])>1)continue;
            ++steady;
            const int diff=shots[0][p]-shots[1][p];
            darker+=diff>=3;
            lighter+=diff<=-3;
        }
        fprintf(stderr,"R4 AO road stable=%d darker=%d lighter=%d\n",steady,darker,lighter);
        if(steady<100000 || darker<1200 || darker<3*lighter)return 142;
        if(!run("assert(level.gamma_set_surface('AoStrength',85)) return 1")||!frames(14,12)||
           !run("level.gamma_reset_surface() return 1")||!frames(5))return 136;
        return 0;
    }
    if(wcsstr(GetCommandLineW(),L"--gre-eye")){
        auto run=runScript(session,"eye");
        if(!run(R"(
            assert(not level.gamma_set_surface("Exposure",-201))
            assert(not level.gamma_set_surface("Bloom",151))
            assert(not level.gamma_set_surface("BrightMs",49))
            assert(not level.gamma_set_surface("DarkMs",10001))
            assert(not level.gamma_set_surface("Metering",101))
            assert(level.gamma_set_surface("EyeAdaptation",1))
            assert(level.gamma_set_surface("Metering",0))
            assert(level.gamma_set_surface("Bloom",0))
            assert(level.gamma_set_surface("BrightMs",200))
            assert(level.gamma_set_surface("DarkMs",450))
            return 1
        )"))return 125;
        for(int hz:{30,60,120}){
            if(!run("assert(level.gamma_set_surface('Exposure',100)) return 1")||!frames(hz,0,1./hz))return 126;
            if(!run("assert(level.gamma_set_surface('Exposure',-100)) return 1")||!frames(hz,0,1./hz))return 127;
        }
        if(!run(R"(
            assert(level.gamma_set_surface("BrightMs",50))
            assert(level.gamma_set_surface("DarkMs",50))
            assert(level.gamma_set_surface("Exposure",0))
            return 1
        )"))return 128;
        double means[5]{};
        int view=0;
        auto sample=[&](const char* name,bool sky){
            if(!frames(view==1||view==2?4:60,0,1./60,sky))return false;
            if(dims[0]!=1280||dims[1]!=720)return false;
            double& mean=means[view++];
            // Sky between the branches, outside the HUD.
            for(unsigned y=30;y<330;++y)for(unsigned x=320;x<960;++x)
                mean+=rgba[(y*dims[0]+x)*4+1];
            mean/=640*300;
            fprintf(stderr,"R4 eye %s green=%.4f dy=%.3f\n",name,mean,camera.dy);
            return !wcsstr(GetCommandLineW(),L"--inspect-eye")||saveFrame(name,dims,rgba);
        };
        if(!sample("base.bmp",true)||
           !run("assert(level.gamma_set_surface('Bloom',150)) return 1")||!sample("glow.bmp",true)||
           !run("assert(level.gamma_set_surface('Bloom',0)) return 1")||!sample("reset.bmp",true)||
           !run("assert(level.gamma_set_surface('Metering',70)) return 1")||!sample("sky.bmp",true)||
           !sample("ground.bmp",false))return 129;
        if(!run("level.gamma_reset_surface() return 1")||!frames(8))return 130;
        if(means[1]<std::max(means[0],means[2])+.5 || std::abs(means[0]-means[2])>1.5 ||
            means[3]>means[2]-2.)return 131;
        return 0;
    }
    if(wcsstr(GetCommandLineW(),L"--gre-grade")){
        auto run=runScript(session,"grade");
        if(dims[0]!=1280 || dims[1]!=720 || !run(R"(
            assert(not level.gamma_set_surface("LutFirst",-1))
            assert(not level.gamma_set_surface("LutSecond",4))
            assert(not level.gamma_set_surface("LutBlend",101))
            assert(level.gamma_set_surface("ColorGrading",1))
            assert(level.gamma_set_surface("LutFirst",2))
            assert(level.gamma_set_surface("LutSecond",3))
            db.actor:set_actor_position(vector():set(115,2.04,178))
            db.actor:set_actor_direction(0)
            return 1
        )") || !frames(180))return 115;
        const auto anchor=camera;
        // Endpoints, blend, half strength and off in one camera. The neutral
        // image must return and each interpolation must be linear in colour.
        std::vector<unsigned char> shots[6];
        const int settings[][2]={{0,0},{100,0},{100,100},{100,50},{50,0},{0,0}};
        for(int i=0;i<6;++i){
            char code[200];
            std::snprintf(code,sizeof code,"assert(level.gamma_set_surface('LutStrength',%d)) assert(level.gamma_set_surface('LutBlend',%d)) return 1",settings[i][0],settings[i][1]);
            if(!run(code)||!frames(3))return 116;
            if(std::abs(camera.x-anchor.x)+std::abs(camera.y-anchor.y)+std::abs(camera.z-anchor.z)>.01f ||
                std::abs(camera.dy-anchor.dy)+std::abs(camera.dx-anchor.dx)>.001f)return 119;
            shots[i]=rgba;
            if(i<4 && wcsstr(GetCommandLineW(),L"--inspect-grade")){
                const char* names[]={"off.bmp","first.bmp","second.bmp","blend.bmp"};
                if(!saveFrame(names[i],dims,rgba))return 122;
            }
        }
        unsigned stable=0,signal[2]={},linear[2]={};
        for(int y=160;y<408;++y)for(int x=300;x<960;++x)for(int c=0;c<3;++c){
            const unsigned p=(y*1280+x)*4+c;
            auto v=[&](int i){return int(shots[i][p]);};
            if(std::abs(v(0)-v(5))>1)continue;
            ++stable;
            for(int k=0;k<2;++k){
                const int other=v(k?0:2);
                if(std::abs(v(1)-other)<6)continue;
                ++signal[k];
                if(std::abs(v(3+k)*2-v(1)-other)<=4)++linear[k];
            }
        }
        fprintf(stderr,"R4 LUT stable=%u blend=%u/%u strength=%u/%u\n",stable,linear[0],signal[0],linear[1],signal[1]);
        if(stable<300000)return 117;
        for(int k=0;k<2;++k)if(signal[k]<1000 || linear[k]*10<9*signal[k])return 118;
        // AXR table zero is a neutral 32^3 ramp. A wrong RGB24 row pitch
        // can pass every interpolation test while producing a blue image.
        if(!run("assert(level.gamma_set_surface('LutFirst',0)) assert(level.gamma_set_surface('LutStrength',100)) return 1")||!frames(3))return 123;
        if(wcsstr(GetCommandLineW(),L"--inspect-grade")&&!saveFrame("neutral.bmp",dims,rgba))return 124;
        unsigned neutral[3]={},eligible[3]={};
        for(int y=160;y<408;++y)for(int x=300;x<960;++x)for(int c=0;c<3;++c){
            const unsigned p=(y*1280+x)*4+c;
            if(std::abs(int(shots[0][p])-shots[5][p])>1)continue;
            ++eligible[c];
            if(std::abs(int(shots[5][p])-rgba[p])<=2)++neutral[c];
        }
        for(int c=0;c<3;++c){
            fprintf(stderr,"R4 LUT neutral channel=%d match=%u/%u\n",c,neutral[c],eligible[c]);
            if(eligible[c]<100000 || neutral[c]*100<eligible[c]*98)return 125;
        }
        // Restore native grading. When the SSS console preset is active,
        // its full-strength table 3 must match the same GRE endpoint.
        if(!run("level.gamma_reset_surface() return 1")||!frames(3))return 120;
        const bool native=wcsstr(GetCommandLineW(),L"--native-lut")!=nullptr;
        unsigned compared=0,restored=0;
        for(int y=160;y<408;++y)for(int x=300;x<960;++x)for(int c=0;c<3;++c){
            const unsigned p=(y*1280+x)*4+c;
            if(std::abs(int(shots[0][p])-shots[5][p])>1 || std::abs(int(shots[0][p])-shots[2][p])<6)continue;
            ++compared;
            if(std::abs(int(shots[native?2:0][p])-rgba[p])<=2)++restored;
        }
        fprintf(stderr,"R4 LUT native=%d restored=%u/%u\n",native,restored,compared);
        if(compared<1000 || restored*10<compared*9)return 121;
        return 0;
    }
    if(details){
        auto run=runScript(session,"details");
        if(dims[0]!=1280 || dims[1]!=720 || !run(R"(
            assert(not level.gamma_set_surface("DetailTextures",2))
            assert(not level.gamma_set_surface("DetailRange",0))
            assert(not level.gamma_set_surface("ParallaxMaps",2))
            for _,name in ipairs({"Terrain","Object"}) do
                assert(not level.gamma_set_surface(name.."Steps",2) and not level.gamma_set_surface(name.."Steps",37))
                assert(not level.gamma_set_surface(name.."Range",0) and not level.gamma_set_surface(name.."Range",61))
                assert(not level.gamma_set_surface(name.."Height",-1) and not level.gamma_set_surface(name.."Height",101))
            end
            for _,key in ipairs({"DetailColor","DetailNormal","DetailGloss"}) do
                assert(not level.gamma_set_surface(key,-1) and not level.gamma_set_surface(key,101))
            end
            db.actor:set_actor_position(vector():set(115,2.04,178))
            db.actor:set_actor_direction(0)
            return 1
        )") || !frames(100))return 91;
        auto anchor=camera;
        fprintf(stderr,"Details eye %.3f %.3f %.3f direction %.3f %.3f %.3f\n",
            anchor.x,anchor.y,-anchor.z,anchor.dx,anchor.dy,-anchor.dz);
        unsigned failures=0;
        for(auto key:{"DetailColor","DetailNormal","DetailGloss","DetailRange","DetailTextures","ObjectHeight","ObjectAO","TerrainHeight","TerrainRange","ParallaxMaps"}){
            if(!strcmp(key,"TerrainHeight")){
                if(!run("db.actor:set_actor_position(vector():set(-120,19.81,-348)) return 1")||!frames(100))return 97;
                anchor=camera;
                fprintf(stderr,"Details eye %.3f %.3f %.3f direction %.3f %.3f %.3f\n",
                    anchor.x,anchor.y,-anchor.z,anchor.dx,anchor.dy,-anchor.dz);
            }
            bool pomToggle=!strcmp(key,"ParallaxMaps");
            if(pomToggle && !run("assert(level.gamma_set_surface('TerrainHeight',0)) return 1"))return 98;
            bool toggle=!strcmp(key,"DetailTextures");
            if(toggle && !run("assert(level.gamma_set_surface('DetailColor',0)) return 1"))return 92;
            std::vector<unsigned char> shots[4];
            for(int i=0;i<4;++i){
                const bool groundRange=!strcmp(key,"TerrainRange");
                const int v=(toggle||pomToggle)?(i!=2):i==2?(groundRange?20:100):strstr(key,"Range")?1:0;
                char code[128];
                std::snprintf(code,sizeof code,"assert(level.gamma_set_surface('%s',%d)) return 1",key,v);
                if(!run(code)||!frames(4))return 93;
                if(std::abs(camera.x-anchor.x)+std::abs(camera.y-anchor.y)+std::abs(camera.z-anchor.z)>.025f ||
                   std::abs(camera.dy-anchor.dy)+std::abs(camera.dx-anchor.dx)>.001f)return 94;
                shots[i]=rgba;
            }
            unsigned stable=0,changed=0;
            for(unsigned y=100;y<620;y++)for(unsigned x=80;x<1200;x++){
                auto luma=[&](int i){auto p=shots[i].data()+4*(y*dims[0]+x);return (p[0]+2*p[1]+p[2])/4;};
                int a=luma(0),b=luma(1),c=luma(2),d=luma(3);
                if(abs(a-b)>1||abs(b-d)>1)continue;
                ++stable;
                if(abs(b-c)>=4&&abs(d-c)>=4)++changed;
            }
            fprintf(stderr,"R4 %s reversible %u/%u\n",key,changed,stable);
            // This deck reliably exposes diffuse detail only. Verify bump and gloss
            // independently on the two G-buffer targets in check-scatter-r4 -Details.
            bool diffuse=toggle||!strcmp(key,"DetailRange")||!strcmp(key,"DetailColor");
            bool parallax=pomToggle||!strncmp(key,"Terrain",7)||!strcmp(key,"ObjectHeight");
            if(stable<150000||((diffuse||parallax) && changed<stable/100))++failures;
            if(!run("level.gamma_reset_surface() return 1")||!frames(6))return 95;
        }
        return failures?96:0;
    }
    if(water){
        auto run=runScript(session,"water");
        if(dims[0]!=1280||dims[1]!=720 || !run(R"(
            db.actor:set_actor_position(vector():set(36,-7.06,130))
            db.actor:set_actor_direction(0)
            assert(not level.gamma_set_surface("WaterOptics",2))
            for _,key in ipairs({"WaterWaves","WaterRefraction","WaterTurbidity","WaterReflection"}) do
                assert(not level.gamma_set_surface(key,-1) and not level.gamma_set_surface(key,201))
            end
            return 1
        )")||!frames(100))return 82;
        const auto anchor=camera;
        fprintf(stderr,"Water eye %.3f %.3f %.3f direction %.3f %.3f %.3f\n",
            anchor.x,anchor.y,-anchor.z,anchor.dx,anchor.dy,-anchor.dz);
        // A stale view-to-world matrix turned half the water into flat fog.
        // Compare the two strips adjoining the screen centre on open water.
        auto continuous=[&](){
            double halves[2]{};
            for(unsigned y=275;y<524;y++)for(unsigned x=544;x<736;x++){
                const auto* p=rgba.data()+4*(y*dims[0]+x);
                halves[x>=640]+=(p[0]+2*p[1]+p[2])/(4.*96*249);
            }
            fprintf(stderr,"R4 shore luma %.2f %.2f\n",halves[0],halves[1]);
            return std::abs(halves[0]-halves[1])<25;
        };
        bool shoreOk=continuous();
        if(!capture("shore.bmp")||
           !run("assert(level.gamma_set_surface('WaterOptics',0)) return 1")||!frames(8)||!capture("base.bmp")||
           !run("level.gamma_reset_surface() db.actor:set_actor_direction(0.28) return 1")||
           !frames(75)||!capture("turn.bmp"))return 83;
        bool turned=continuous();
        if(!run("db.actor:set_actor_direction(0) return 1")||!frames(75))return 83;
        unsigned failures=(!shoreOk||!turned);
        for(auto key:{"WaterTurbidity","WaterRefraction","WaterWaves","WaterReflection"}){
            std::vector<unsigned char> shots[4];
            char code[200];
            if(!strcmp(key,"WaterRefraction") &&
               !run("assert(level.gamma_set_surface('WaterTurbidity',0)) assert(level.gamma_set_surface('WaterReflection',0)) return 1"))return 89;
            for(int i=0;i<4;++i){
                std::snprintf(code,sizeof code,"assert(level.gamma_set_surface('%s',%d)) return 1",key,i==2?200:0);
                if(!run(code)||!frames(3))return 84;
                if(std::abs(camera.x-anchor.x)+std::abs(camera.y-anchor.y)+std::abs(camera.z-anchor.z)>.025f ||
                   std::abs(camera.dy-anchor.dy)+std::abs(camera.dx-anchor.dx)>.001f)return 85;
                shots[i]=rgba;
                if(i==2){
                    std::snprintf(code,sizeof code,"%s.bmp",key);
                    if(!capture(code))return 86;
                }
            }
            unsigned stable=0,changed=0;
            for(unsigned y=270;y<560;y++)for(unsigned x=310;x<930;x++){
                auto luma=[&](int i){auto p=shots[i].data()+4*(y*dims[0]+x);return (p[0]+2*p[1]+p[2])/4;};
                int a=luma(0),b=luma(1),c=luma(2),d=luma(3);
                if(abs(a-b)>2||abs(b-d)>2)continue;
                ++stable;
                if(abs(b-c)>=5&&abs(d-c)>=5)++changed;
            }
            fprintf(stderr,"R4 %s reversible %u/%u\n",key,changed,stable);
            if(stable<15000||changed<stable/100)++failures;
            if(!run("level.gamma_reset_surface() return 1")||!frames(6))return 87;
        }
        return failures?88:0;
    }
    if(reflections){
        if(dims[0]!=1280 || dims[1]!=720 || (!trees && camera.dy>-.2f))return 70;
        auto control=[&](const char* code){
            GammaPlay::Reply reply{};
            if(GammaR4::direct(session,code,reply)&&!reply.status)return true;
            fprintf(stderr,"SSR Lua status=%d %s\n",reply.status,reply.text);
            return false;
        };
        if(trees){
            // Visit each location once. Test both the canopy and its reflection
            // at the road without moving the actor between these two brackets.
            for(int site=0;site<3;++site){
                const bool road=site==2;
                if(!control(site==0?"db.actor:set_actor_position(vector():set(115,2.04,178)) return 1":
                            site==1?"db.actor:set_actor_position(vector():set(-120,19.81,-348)) return 1":
                            "assert(level.gamma_set_surface('SSRBlur',0)) return 1") || !frames(90))return 162;
                if(std::hypot(camera.x-(site?-120:115),camera.z-(site?348:-178))>.3f)return 164;
                for(float heading:{0.f,1.f,2.f,3.f,4.f,5.f}){
                    char code[96];
                    std::snprintf(code,sizeof code,"db.actor:set_actor_direction(%.2f) return 1",heading);
                    if(!control(code)||(road&&!frames(8,0,1./60,false,13))||!frames(32))return 163;
                    fprintf(stderr,"R4 trees site %d eye %.2f %.2f %.2f\n",site,camera.dx,camera.dy,camera.dz);
                    if(std::abs(camera.dy-(road?-.186f:0.f))>.02f)return 165;
                }
            }
            return 0;
        }
        if(compare){
            if(!control("db.actor:set_actor_position(vector():set(-120,19.81,-348)) return 1") ||
                !frames(90) || std::abs(camera.x+120)>.3f || std::abs(camera.z-348)>.3f)return 77;
            const auto eye=camera;
            const float len=std::hypot(eye.dx,eye.dz);
            const float x=eye.dx/len,z=-eye.dz/len;
            fprintf(stderr,"SSR road %.3f %.3f %.3f direction %.3f %.3f %.3f\n",eye.x,eye.y,-eye.z,x,eye.dy,z);
            int bracket=0;
            for(int film:{0,100,0,100}){
                packet[1+WeatherProfile::Wet]=film;
                if(!GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet))||!frames(32))return 82;
                if(++bracket>2 && !capture(film?"wet.bmp":"dry.bmp"))return 83;
            }
            char script[640];
            std::snprintf(script,sizeof script,R"(
                local a=db.actor
                local v=level.vertex_id(vector():set(%.5f,19.8,%.5f))
                local p=level.vertex_position(v)
                _G.greGoal=level.vertex_id(vector():set(%.5f,19.8,%.5f))
                assert(p:distance_to(level.vertex_position(greGoal))>4)
                _G.greWalker=alife():create("sim_default_stalker_1",p,v,a:game_vertex_id()).id
                return 1
            )",eye.x+5*x+2.5f*z,-eye.z+5*z-2.5f*x,eye.x+5*x-2.5f*z,-eye.z+5*z+2.5f*x);
            if(!control(script)||!frames(12) || !runScript(session,"SSR start")("local p=level.object_by_id(greWalker):position() _G.greStart=vector():set(p.x,p.y,p.z) return p.x..','..p.y..','..p.z"))return 78;
            for(int i=0;i<180;++i){
                if(!control(R"(
                    local o=level.object_by_id(greWalker)
                    assert(o and o:alive(),"no live NPC")
                    o:set_path_type(game_object.level_path)
                    o:set_dest_level_vertex_id(greGoal)
                    o:set_body_state(move.standing)
                    o:set_movement_type(move.run)
                    return 1
                )")||!frames(1))return 79;
                if((i==115||i==125||i==135)&&!capture(i==115?"entry.bmp":i==125?"center.bmp":"exit.bmp"))return 83;
                if(i%30==29 && !runScript(session,"SSR position")("local p=level.object_by_id(greWalker):position() return p.x..','..p.y..','..p.z"))return 79;
                if(std::hypot(eye.x-camera.x,eye.z-camera.z)>.025f ||
                   std::abs(eye.y-camera.y)>.025f || std::hypot(eye.dx-camera.dx,eye.dz-camera.dz)>.001f ||
                   std::abs(eye.dy-camera.dy)>.001f)return 80;
            }
            if(!runScript(session,"SSR travel")(R"(
                local p=level.object_by_id(greWalker):position()
                local d=p:distance_to(greStart)
                assert(d>2.5,"short crossing "..d)
                alife():release(alife():object(greWalker),true)
                return d
            )")||!frames(30) || !control("assert(level.gamma_set_surface('SSRStrength',0)) return 1") || !frames(3))return 81;
            return 0;
        }
        for(int scale:{100,50}){
            if(!control(scale==100?
                "assert(level.gamma_set_surface('SSRResolution',100)) assert(level.gamma_set_surface('SSRBlur',25)) return 1":
                "assert(level.gamma_set_surface('SSRResolution',50)) assert(level.gamma_set_surface('SSRBlur',0)) return 1"))return 71;
            std::vector<unsigned char> shots[4];
            for(int i=0;i<4;++i){
                if(!control(i==2?"assert(level.gamma_set_surface('SSRStrength',100)) return 1":
                    "assert(level.gamma_set_surface('SSRStrength',0)) return 1") || !frames(12))return 72;
                shots[i]=rgba;
            }
            unsigned stable=0,changed=0;
            for(unsigned y=380;y<640;y++)for(unsigned x=160;x<1120;x++){
                auto luma=[&](int i){auto p=shots[i].data()+4*(y*dims[0]+x);return (p[0]+2*p[1]+p[2])/4;};
                int a=luma(0),b=luma(1),c=luma(2),d=luma(3);
                if(abs(a-b)>2||abs(b-d)>2)continue;
                ++stable;
                if(abs(b-c)>=5&&abs(d-c)>=5)++changed;
            }
            fprintf(stderr,"R4 SSR scale %d pitch %.3f reversible %u/%u\n",scale,camera.dy,changed,stable);
            if(stable<120000||changed<stable/100)return 73;
        }
        if(!control("assert(level.gamma_set_surface('SSRStrength',100)) return 1"))return 74;
        const auto before=camera;
        if(!frames(36,4))return 75;
        float travel=std::hypot(before.dx-camera.dx,before.dz-camera.dz);
        fprintf(stderr,"R4 SSR moving camera displacement %.4f\n",travel);
        if(travel<.02f || !control("assert(level.gamma_set_surface('SSRHistory',0)) return 1") ||
            !frames(10,-4))return 76;
        if(!control("assert(level.gamma_set_surface('SSRHistory',60)) assert(level.gamma_set_surface('SSRResolution',100)) return 1") ||
            !frames(12))return 159;
        if(!runScript(session,"SSR zoom")("return db.actor:active_item():section()"))return 160;
        // The weapon controls the second camera and the engine controls its cadence.
        // Keep the same wet material profile across both views and the release.
        for(int i=0;i<90;++i){
            GammaPlay::Input input{};
            input.buttons=i<60?2:0;
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return 161;
        }
        return 0;
    }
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

// Real Zaton geometry. At x=115, z=178 the lower and upper walkable
// surfaces are stacked metal decks. The road at (-120,-348) is asphalt.
// Compare the final image without rain, then isolate the gloss channel in
// the G-buffer during precipitation. Keep splash normals off for that pass.
static int checkShelter(GammaR4::Session* session,bool pools,bool compare=false)
{
    WeatherProfile weather;
    weather.preset(0);
    weather.wetPreset();
    weather.values[WeatherProfile::Rain]=0;
    weather.values[WeatherProfile::Wet]=100;
    int packet[WeatherProfile::words]={WeatherProfile::magic};
    std::copy_n(weather.values,WeatherProfile::Count,packet+1);
    auto setRain=[&](bool rain){
        packet[WeatherProfile::Rain+1]=rain?100:0;
        packet[WeatherProfile::Wet+1]=rain&&!pools?80:100;
        packet[WeatherProfile::ObjectDrops+1]=packet[WeatherProfile::ObjectRunoff+1]=rain?0:100;
        return GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet));
    };
    if(compare){
        packet[WeatherProfile::ObjectGloss+1]=0;
        packet[WeatherProfile::ObjectDrops+1]=packet[WeatherProfile::ObjectRunoff+1]=0;
        if(!GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet)))return 25;
    }else if(!setRain(pools))return 25;
    auto run=runScript(session,pools?"puddles":"shelter");
    GammaPlay::Camera camera{};
    unsigned dims[3]{};
    std::vector<unsigned char> pixels;
    auto frames=[&](int count){
        for(int i=0;i<count;++i){
            GammaPlay::Input input{};
            if(camera.dy>-.975f)input.dy=40;
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
            if(!GammaR4::image(session,dims,nullptr,0,&camera,nullptr))continue;
            if(dims[0]!=1280||dims[1]!=720||camera.rgba16f)return false;
            pixels.resize(dims[0]*dims[1]*4);
            if(!GammaR4::image(session,dims,pixels.data(),unsigned(pixels.size()),&camera,nullptr))return false;
        }
        return !pixels.empty() && camera.dy<-.95f;
    };
    if(!frames(90))return 26;
    struct Site {const char* name;float x,y,z;};
    const Site sites[]={{"asphalt",-120,19.73f,-348},{"deck",115,1.96f,178},{"shelter",115,-1.34f,178}};
    for(auto site:sites){
        char code[256];
        std::snprintf(code,sizeof code,"db.actor:set_actor_position(vector():set(%.3f,%.3f,%.3f)) return 1",site.x,site.y+.08f,site.z);
        if(compare){
            if(!strcmp(site.name,"asphalt"))continue;
            auto apply=[&](int wet,int rain,int strength){
                packet[WeatherProfile::Wet+1]=wet;
                packet[WeatherProfile::Rain+1]=rain;
                packet[WeatherProfile::ObjectGloss+1]=strength;
                return GammaR4::profile(session,reinterpret_cast<const unsigned char*>(packet),sizeof(packet));
            };
            if(!apply(100,0,0)||!run(code)||!frames(90))return 110;
            if(std::abs(camera.x-site.x)>.3f||std::abs(camera.z+site.z)>.3f||
                std::abs(camera.y-site.y-1.65f)>.15f)return 111;
            for(int wet:{25,75}){
                // Consecutive profiles with the same seed preserve the accumulator.
                // One second of rain followed by a second of evaporation.
                if(!apply(wet,100,100)||!frames(60)||!apply(wet,0,100)||!frames(60))return 112;
            }
            if(!apply(50,0,50)||!frames(16)||!apply(50,0,0)||!frames(16))return 113;
            continue;
        }
        if(pools){
            if(!run(code)||!frames(90)||std::abs(camera.x-site.x)>.3f||std::abs(camera.z+site.z)>.3f||
               std::abs(camera.y-site.y-1.65f)>.15f)return 34;
            // Remove the film and all object contributions. Keep rain at 100%
            // and the camera still for the complete ripple bracket.
            if(!run(R"(
                for _,name in ipairs({"GroundFilm","ObjectGloss","PuddleRipples","PuddleSize"}) do
                    assert(level.gamma_set_surface(name,0))
                end
                assert(not level.gamma_set_surface("SSRHistory",91) and not level.gamma_set_surface("SSRResolution",49))
            assert(level.gamma_set_surface("PuddleGloss",100))
                return level.rain_wetness()
            )")||!frames(10))return 35;
            for(const auto* command:{
                "assert(level.gamma_set_surface('PuddleSize',100)) return 1",
                "assert(level.gamma_set_surface('PuddleRipples',100)) return 1",
                "assert(level.gamma_set_surface('PuddleRipples',200)) return 1",
                "assert(level.gamma_set_surface('PuddleRipples',0)) return 1",
                "assert(level.gamma_set_surface('PuddleSize',0)) return 1"})
                if(!run(command)||!frames(14))return 36;
            fprintf(stderr,"R4 pools at %.3f %.3f %.3f pitch %.3f\n",camera.x,camera.y,-camera.z,camera.dy);
            return 0;
        }
        const char* reset="level.gamma_reset_surface() assert(level.gamma_set_surface('PuddleGloss',0)) return 1";
        if(!setRain(false)||!run(reset)||!run(code)||!frames(75))return 27;
        std::vector<unsigned char> shots[4];
        const char* key=!strcmp(site.name,"asphalt")?"GroundFilm":"ObjectGloss";
        for(int i=0;i<4;++i){
            std::snprintf(code,sizeof code,"assert(level.gamma_set_surface('%s',%d)) return level.rain_wetness()",key,i==2?100:0);
            if(!run(code)||!frames(10))return 28;
            shots[i]=pixels;
            if((i==1||i==2)&&wcsstr(GetCommandLineW(),L"--inspect-shelter")){
                char image[64];
                std::snprintf(image,sizeof image,"%s-%d.bmp",site.name,i);
                if(!saveFrame(image,dims,pixels))return 114;
            }
        }
        unsigned changed=0,stable=0;
        double sum=0;
        for(unsigned y=200;y<360;++y)
            for(unsigned x=520;x<760;++x){
                const unsigned off=4*(y*dims[0]+x);
                auto luma=[&](int i){auto p=shots[i].data()+off;return (p[0]+2*p[1]+p[2])/4;};
                int a=luma(0),b=luma(1),c=luma(2),d=luma(3);
                if(abs(a-b)>2 || abs(b-d)>2)continue;
                ++stable;
                sum+=abs(b-c);
                if(abs(b-c)>=5 && abs(d-c)>=5)++changed;
            }
        if(std::abs(camera.x-site.x)>.3f||std::abs(camera.z+site.z)>.3f||
           std::abs(camera.y-site.y-1.65f)>.15f||stable<30000)return 29;
        fprintf(stderr,"R4 %s at %.3f %.3f %.3f pitch %.3f gloss %u/%u mean %.3f\n",
            site.name,camera.x,camera.y,-camera.z,camera.dy,changed,stable,sum/std::max(1u,stable));
        if(!strcmp(site.name,"deck") && changed<stable/4)return 30;
        if(!strcmp(site.name,"shelter") && changed>stable/100)return 31;
        if(!setRain(true)||!run(reset)||!frames(10))return 32;
        for(int value:{0,100,0}){
            std::snprintf(code,sizeof code,"assert(level.gamma_set_surface('%s',%d)) return level.rain_wetness()",key,value);
            if(!run(code)||!frames(8))return 33;
        }
    }
    return 0;
}

static int checkHands(GammaR4::Session* session)
{
    auto run=runScript(session,"hands");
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

static int checkDisarm(GammaR4::Session* session)
{
    auto run=runScript(session,"disarm");
    auto advance=[&](int count){
        for(int i=0;i<count;++i){
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
        }
        return true;
    };
    if(!advance(45)||!run(R"LUA(
        local a=db.actor
        a:activate_slot(a:item_in_slot(2) and 2 or 1)
        return "equip"
    )LUA"))return 61;
    if(!advance(95)||!run(R"LUA(
        local a=db.actor
        local v=level.vertex_in_direction(a:level_vertex_id(),vector():set(0,0,-1),6)
        local p=level.vertex_position(v)
        local enemy=alife():create("burer_normal",p,v,a:game_vertex_id())
        local s={id=enemy.id,gun=a:active_item():id(),calls=0}
        _G.gre_disarm=s
        RegisterScriptCallback("burer_on_before_weapon_drop",function(burer,gun,flags)
            assert(burer:id()==s.id and gun:id()==s.gun and flags.ret_value)
            s.calls=s.calls+1
            flags.ret_value=false
        end)
        return "distance="..p:distance_to(a:position())
    )LUA"))return 62;
    if(!advance(12)||!run(R"LUA(
        local b=level.object_by_id(gre_disarm.id)
        assert(b and b:alive(),"burer offline")
        b:set_force_anti_aim(true)
        return b:section()
    )LUA"))return 63;
    if(!advance(185)||!run(R"LUA(
        local s=gre_disarm
        assert(s.calls>0,"no attempt")
        assert(db.actor:active_item() and db.actor:active_item():id()==s.gun,"weapon dropped")
        return "prevented="..s.calls
    )LUA"))return 64;
    return 0;
}

static int checkState(GammaR4::Session* session)
{
    auto run=runScript(session,"state");
    auto advance=[&](int count){
        const auto end=GetTickCount64()+65000;
        while(count>0&&GetTickCount64()<end){
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
            if(tick.ready&&!tick.loading)--count;
        }
        return !count;
    };
    if(!advance(45)||!run(R"LUA(
        local s=gre_state
        assert(s and s.first==1 and s.loaded==0,"unexpected first load")
        local previous=s.options
        COptionsManager():OptionsPostAccept()
        assert(s.options==previous+1,"option notifications="..s.options)
        local hud=get_hud()
        hud:ShowActorMenu()
        return "inventory open"
    )LUA"))return 57;
    // AXR actor_menu_16.xml, 1024x768 logical coordinates. Move through
    // GRE's relative input queue, including button down, drag and release.
    auto mouse=[&](int dx,int dy,bool held){
        GammaPlay::Input input{};
        input.dx=dx;
        input.dy=dy;
        input.buttons=held?1:0;
        GammaR4::input(session,input);
        return advance(3);
    };
    if(!advance(8)||!mouse(-1100,-900,false)||!mouse(678,139,false)||
       !mouse(0,0,true)||!mouse(3,0,true)||!run(R"LUA(
        local item=ActorMenu.get_actor_menu():get_drag_item()
        assert(item,"no selected inventory cell")
        return "dragging "..item:section()
    )LUA"))return 58;
    if(!mouse(96,0,true)||!mouse(0,0,false)||!run(R"LUA(
        local s=gre_state
        local hud=get_hud()
        assert(s.drops==1,"drops="..s.drops)
        hud:HideActorMenu()
        hud:HideActorMenu()
        assert(s.menu=="SH","inventory="..s.menu)
        assert(not game.get_saves_lock_status(),"save locked")
        s.armed="Zaton checkpoint"
        get_stored_vars().native_sibling="native variable"
        get_console():execute("save gre_0123456789abcdef_01_0")
        return "inventory="..s.menu.." options="..s.options.." drag="..s.drag
    )LUA"))return 41;
    constexpr char slot[]="gre_0123456789abcdef_01_0";
    wchar_t path[1024]{};
    for(int i=0;i<480&&!GammaR4::checkpoint_path(session,slot,path,1024);++i)
        if(!advance(1))return 42;
    if(!GammaR4::checkpoint_path(session,slot,path,1024)||!run(R"LUA(
        local s=gre_state
        assert(s.saved==1,"save count="..s.saved)
        -- Poison both live values so only an actual reload can pass.
        s.armed="not saved"
        local vars=get_stored_vars()
        vars.native_sibling="not saved"
        vars.gamma_events_v1=nil
        return "save count="..s.saved
    )LUA"))return 43;
    if(!GammaR4::leave_world(session)||!GammaR4::start_world(session,slot)||!advance(45))return 44;
    if(!run(R"LUA(
        local s=gre_state
        assert(s.loaded==1 and s.first==1 and s.order=="LF","order="..s.order)
        assert(get_stored_vars().native_sibling=="native variable","native state lost")
        local d=s.state
        assert(d.player_note=="Zaton checkpoint","marker lost")
        assert(d.device_condition[0]==0.5 and d.device_condition[173]==0.25,"numeric keys")
        assert(d.saved_lasers_id[45]==true,"laser state")
        local a=d.ssfx_saved_reload_time.wpn_pm_actor
        assert(a[1]==1.25 and a[2]==false and a[3]=="reload-time","nested table")
        local actor=db.actor
        local npc=alife():create("sim_default_stalker_1",actor:position(),actor:level_vertex_id(),actor:game_vertex_id())
        assert(npc,"missing NPC")
        s.partner=npc.id
        return "reload="..s.order.." marker="..d.player_note
    )LUA"))return 45;
    if(!advance(45)||!run(R"LUA(
        local s=gre_state
        local npc=level.object_by_id(s.partner)
        assert(npc and npc:alive(),"trader is not online")
        npc:start_trade(db.actor)
        get_hud():HideActorMenu()
        assert(s.menu=="STCH","trade="..s.menu)
        local packet=hit()
        packet.type=hit.strike
        packet.draftsman=db.actor
        packet.direction=vector():set(1,0,0)
        packet.power=0.15
        packet.impulse=0
        packet:bone("bip01_spine")
        s.health=npc.health
        npc:hit(packet)
        db.actor:kill(db.actor)
        local actor=db.actor
        local dog=alife():create("dog_normal",actor:position(),actor:level_vertex_id(),actor:game_vertex_id())
        s.dog=dog.id
        return "trade="..s.menu
    )LUA"))return 46;
    if(!advance(24)||!run(R"LUA(
        local s=gre_state
        assert(s.npcHits==1 and level.object_by_id(s.partner).health>=s.health-0.001,"npc hits="..s.npcHits)
        assert(db.actor:alive() and s.deaths==1,"death veto="..s.deaths)
        local dog=level.object_by_id(s.dog)
        assert(dog,"missing dog")
        dog:kill(db.actor)
        return "kill veto="..s.deaths.." npc hit veto="..s.npcHits
    )LUA"))return 47;
    if(!advance(24)||!run(R"LUA(
        local s=gre_state
        local dog=level.object_by_id(s.dog)
        assert(not dog:alive(),"dog alive")
        dog:use(db.actor)
        get_hud():HideActorMenu()
        assert(s.used==1 and s.menu=="STCHMX","use="..s.used.." menu="..s.menu)
        s.removedId=s.dog
        alife():release(alife():object(s.dog),true)
        return "use="..s.used.." menu="..s.menu
    )LUA"))return 48;
    if(!advance(20)||!run(R"LUA(
        local s=gre_state
        assert(s.removals==1 and type(s.removedType)=="string","unregister="..s.removals)
        assert(not surge_manager.is_started() and s.emissions==0,"unexpected active surge")
        surge_manager.get_surge_manager():start(true)
        return "unregister="..s.removals.." class="..s.removedType
    )LUA"))return 49;
    if(!advance(25)||!run(R"LUA(
        assert(surge_manager.is_started() and gre_state.emissions==0,"surge start")
        surge_manager.stop_surge()
        return "stopped active surge"
    )LUA"))return 50;
    if(!advance(35)||!run(R"LUA(
        local count=gre_state.emissions
        assert(not surge_manager.is_started() and count==1,"emission_end="..count)
        return "emission_end="..count
    )LUA"))return 51;
    return 0;
}

static int checkEvents(GammaR4::Session* session)
{
    auto run=runScript(session,"events");
    auto advance=[&](int count,bool jump=false,bool fire=false,bool aim=false,bool alternate=false,bool walk=false){
        GammaPlay::Input input{};
        input.keys[0x39]=jump;
        input.keys[0x11]=walk;
        input.keys[0x2e]=alternate; // kC, wpn_alt_aim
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
    if(!advance(30,false,false,true)||!advance(2,false,false,true,true)||
       !advance(10,false,false,true)||!advance(2,false,false,true,true)||
       !advance(10,false,false,true)||!advance(30)||!run(R"LUA(
        local c=gre_events
        c.testingZoom=false
        assert(c.zoom=="inout","zoom="..c.zoom)
        assert(c.mode=="0110","alternate aim="..c.mode)
        return "zoom="..c.zoom.." alternate="..c.mode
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
        c.testingHit=false
        return msg
    )LUA"))return 36;
    if(!advance(85,false,false,false,false,true)||!advance(20)||!run(R"LUA(
        local c,a=gre_events,db.actor
        a:give_info_portion("ui_pda_contacts_hide")
        c.slot=a:item_in_slot(2) and 2 or 1
        c.gun=a:item_in_slot(c.slot):id()
        a:move_to_ruck(a:item_in_slot(c.slot))
        local p=a:position()
        p.x=p.x+2
        c.medkit=alife():create("medkit",p,a:level_vertex_id(),a:game_vertex_id()).id
        return "steps="..c.steps
    )LUA"))return 38;
    if(!advance(60)||!run(R"LUA(
        local c,a=gre_events,db.actor
        assert(c.info==1 and c.ruck==1,"info="..c.info.." ruck="..c.ruck)
        a:move_to_slot(level.object_by_id(c.gun),c.slot)
        a:take_item(level.object_by_id(c.medkit))
        return "info="..c.info.." ruck="..c.ruck
    )LUA"))return 39;
    if(!advance(40)||!run(R"LUA(
        local c=gre_events
        local msg="slot="..c.slotted.." pickup="..c.pickup.." take="..c.taken
        assert(c.slotted==1 and c.pickup==1 and c.taken==0,msg)
        db.actor:take_item(level.object_by_id(c.medkit))
        return msg
    )LUA"))return 40;
    if(!advance(20)||!run(R"LUA(
        local c=gre_events
        assert(c.pickup==2 and c.taken==1,"pickup="..c.pickup.." taken="..c.taken)
        db.actor:drop_item(level.object_by_id(c.medkit))
        return "pickup allowed"
    )LUA"))return 52;
    if(!advance(25)||!run(R"LUA(
        local c=gre_events
        assert(c.dropped==1,"dropped="..c.dropped)
        db.actor:take_item(level.object_by_id(c.medkit))
        return "dropped="..c.dropped
    )LUA"))return 53;
    if(!advance(25)||!run(R"LUA(
        local c=gre_events
        assert(c.taken==2,"taken="..c.taken)
        db.actor:eat(level.object_by_id(c.medkit))
        return "taken="..c.taken
    )LUA"))return 54;
    if(!advance(40)||!run(R"LUA(
        local c=gre_events
        assert(c.used==1 and c.steps>0,"used="..c.used.." steps="..c.steps)
        local distance=math.huge
        local actor=db.actor
        for id in pairs(c.zones) do
            local zone=level.object_by_id(id)
            if zone and zone:section()=="zone_mine_steam_weak" then
                local d=actor:position():distance_to_sqr(zone:position())
                if d<distance then c.zone=id distance=d end
            end
        end
        assert(c.zone,"no anomalies")
        local target=level.object_by_id(c.zone)
        target:enable_anomaly()
        actor:set_actor_position(target:position())
        return "used="..c.used.." steps="..c.steps.." zone="..target:section()
    )LUA"))return 55;
    if(!advance(125)||!run(R"LUA(
        local c=gre_events
        local msg="anomaly wake="..c.wakes.." alert="..c.alerts
        assert(c.wakes>0 and c.alerts>0,msg)
        return msg
    )LUA"))return 56;
    return 0;
}

// Walk the player into the first clean frame of the profile: shotgun in hands,
// 90 degrees, no interface (--gre-clean-frame hides it in the engine).
static int worldShots(GammaR4::Session* session)
{
    auto run=runScript(session,"world");
    std::vector<unsigned char> pixels;
    unsigned dims[3]{};
    auto frames=[&](int count,int turn=0){
        for(int i=0;i<count;++i){
            GammaPlay::Input input{};
            input.dx=turn;
            GammaR4::input(session,input);
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return false;
            GammaPlay::Camera view{};
            if(!GammaR4::image(session,dims,nullptr,0,&view,nullptr))continue;
            if(view.rgba16f)return false;
            pixels.resize(dims[0]*dims[1]*4);
            if(!GammaR4::image(session,dims,pixels.data(),unsigned(pixels.size()),&view,nullptr))return false;
        }
        return !pixels.empty();
    };
    if(!frames(120)||!run(R"LUA(
        get_console():execute("fov 90")
        level.set_time_factor(1)
        gre_shotgun=alife_create_item("wpn_toz34",db.actor).id
        return "shotgun "..gre_shotgun
    )LUA")||!frames(60)||!run(R"LUA(
        local gun=assert(level.object_by_id(gre_shotgun),"shotgun is offline")
        for slot=2,3 do
            local item=db.actor:item_in_slot(slot)
            if item and item:id()==gre_shotgun then db.actor:activate_slot(slot) return "slot "..slot end
        end
        db.actor:make_item_active(gun)
        return "active "..gun:section()
    )LUA")||!frames(240)||!run(R"LUA(
        local gun=assert(db.actor:active_item(),"no weapon in hands")
        local p=db.actor:position()
        return string.format("%s fov=%.2f %s %02d:%02d health=%.2f at %.1f %.1f %.1f",gun:section(),device().fov,
            level.get_weather(),level.get_time_hours(),level.get_time_minutes(),db.actor.health,p.x,p.y,p.z)
    )LUA"))return 193;
    for(const char* name:{"world-1.bmp","world-2.bmp","world-3.bmp","world-4.bmp"}){
        if(!saveFrame(name,dims,pixels))return 194;
        if(!frames(30,30)||!frames(60))return 195;
    }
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
    if(wcsstr(GetCommandLineW(),L"--gre-gamma-boot")){
        if(!GammaR4::boot_menu(session))return 186;
        fprintf(stderr,"GRE gamma menu ready\n");
        if(!wcsstr(GetCommandLineW(),L"--gre-gamma-world"))return 0;
        if(!GammaR4::start_world(session))return 187;
        const auto deadline=GetTickCount64()+240000;
        unsigned stage=~0u,frames=0;
        while(GetTickCount64()<deadline){
            GammaR4::Tick tick{};
            if(!GammaR4::step(session,1./60,tick))return 188;
            if(tick.loadStage!=stage){
                stage=tick.loadStage;
                fprintf(stderr,"GRE gamma load %u/%u frame=%u\n",stage,tick.loadTotal,tick.frame);
            }
            if(!tick.ready||tick.loading||++frames<30)continue;
            GammaPlay::State state{};
            GammaPlay::Reply reply{};
            if(!GammaR4::state(session,state)||!state.population||!state.online)return 189;
            // A new game opens fake_start. Its script then moves the player to the chosen level.
            const bool asked=GammaR4::direct(session,"local name=level.name() if not db.actor or name=='' or name=='fake_start' then error('waiting on '..name) end return name",reply);
            if(asked&&reply.status&&frames<1800)continue;
            if(!asked||reply.status){
                fprintf(stderr,"GRE gamma actor check %d %s\n",reply.status,reply.text);
                return 190;
            }
            fprintf(stderr,"GRE gamma world ready level=%s online=%u population=%u frame=%u\n",
                reply.text,state.online,state.population,state.frame);
            if(const int failed=wcsstr(GetCommandLineW(),L"--world-shots")?worldShots(session):0)return failed;
            return GammaR4::leave_world(session)?0:191;
        }
        return 192;
    }
    // Feed the actual session the original prefix lengths. Older scenes
    // must not silently enable the new surface overrides.
    WeatherProfile p;
    p.preset(2);
    int packet[WeatherProfile::words+1]{};
    std::copy_n(p.values,WeatherProfile::Count,packet+1);
    const auto* bytes=reinterpret_cast<const unsigned char*>(packet);
    const int lengths[]={WeatherProfile::SkyX,WeatherProfile::StartHour,WeatherProfile::WetMaterials,WeatherProfile::ObjectGloss,WeatherProfile::SSRStrength,WeatherProfile::WaterOptics,WeatherProfile::DetailTextures,WeatherProfile::ParallaxMaps,WeatherProfile::ColorGrading,WeatherProfile::EyeAdaptation,WeatherProfile::Occlusion,WeatherProfile::ShaftMode,WeatherProfile::CycleWeather,WeatherProfile::Count};
    packet[WeatherProfile::ObjectGloss+1]=35;
    packet[WeatherProfile::WaterOptics+1]=1;
    packet[WeatherProfile::WaterWaves+1]=43;
    packet[WeatherProfile::DetailTextures+1]=1;
    packet[WeatherProfile::DetailRange+1]=19;
    packet[WeatherProfile::ParallaxMaps+1]=1;
    packet[WeatherProfile::ObjectHeight+1]=27;
    packet[WeatherProfile::ColorGrading+1]=1;
    packet[WeatherProfile::LutSecond+1]=3;
    packet[WeatherProfile::EyeAdaptation+1]=1;
    packet[WeatherProfile::BrightMs+1]=480;
    packet[WeatherProfile::Occlusion+1]=1;
    packet[WeatherProfile::AoRange+1]=25;
    packet[WeatherProfile::ShaftMode+1]=3;
    packet[WeatherProfile::ShaftLength+1]=139;
    packet[WeatherProfile::ShaftRadius+1]=70;
    packet[WeatherProfile::CycleWeather+1]=1;
    packet[WeatherProfile::CycleRain+1]=65;
    packet[WeatherProfile::CycleFog+1]=42;
    packet[WeatherProfile::NightLight+1]=-55;
    for(int version=0;version!=14;++version){
        packet[0]=version>=9?0x41575247+((version-9)<<24):0x31575247+(version<<24);
        const unsigned size=(1+lengths[version])*sizeof(int);
        WeatherProfile imported;
        if(!imported.decode(packet[0],packet+1,size-sizeof(int)) ||
            imported.values[WeatherProfile::WetMaterials] || imported.values[WeatherProfile::ObjectGloss]!=(version>=4?35:100) ||
            imported.values[WeatherProfile::SSRHistory]!=(version>=5?60:0) ||
            imported.values[WeatherProfile::WaterOptics]!=(version>=6) || imported.values[WeatherProfile::WaterWaves]!=(version>=6?43:100) ||
            imported.values[WeatherProfile::DetailTextures]!=(version>=7) || imported.values[WeatherProfile::DetailRange]!=(version>=7?19:24) ||
            imported.values[WeatherProfile::ParallaxMaps]!=(version>=8) || imported.values[WeatherProfile::ObjectHeight]!=(version>=8?27:35) ||
            imported.values[WeatherProfile::ColorGrading]!=(version>=9) || imported.values[WeatherProfile::LutSecond]!=(version>=9?3:1) ||
            imported.values[WeatherProfile::EyeAdaptation]!=(version>=10) || imported.values[WeatherProfile::BrightMs]!=(version>=10?480:350) ||
            imported.values[WeatherProfile::Occlusion]!=(version>=11) || imported.values[WeatherProfile::AoRange]!=(version>=11?25:32) ||
            imported.values[WeatherProfile::ShaftMode]!=(version>=12?3:0) ||
            imported.values[WeatherProfile::ShaftLength]!=(version>=12?139:100) ||
            imported.values[WeatherProfile::ShaftRadius]!=(version>=12?70:100) ||
            imported.values[WeatherProfile::CycleWeather]!=(version==13) ||
            imported.values[WeatherProfile::CycleRain]!=(version==13?65:100) ||
            imported.values[WeatherProfile::CycleFog]!=(version==13?42:100) ||
            imported.values[WeatherProfile::NightLight]!=(version==13?-55:0) ||
            imported.values[WeatherProfile::ObjectDrops]!=100 || imported.values[WeatherProfile::ObjectRunoff]!=100 ||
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
            for _,field in ipairs({"ObjectGloss","ObjectDrops","ObjectRunoff"}) do
                assert(not level.gamma_set_surface(field,101) and not level.gamma_set_surface(field,-1),field)
                assert(level.gamma_set_surface(field,0) and level.gamma_set_surface(field,100),field)
            end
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
        if(argc>3&&!wcscmp(argv[3],L"--gre-details"))return checkSurface(session,false,false,false,true);
        if(argc>3&&!wcscmp(argv[3],L"--gre-water"))return checkSurface(session,false,false,true);
        if(argc>3&&!wcscmp(argv[3],L"--disarm"))return checkDisarm(session);
        if(argc>3&&!wcscmp(argv[3],L"--state"))return checkState(session);
        if(argc>3&&!wcscmp(argv[3],L"--events"))return checkEvents(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-cycles"))return checkSurface(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-shafts"))return checkSurface(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-ao"))return checkSurface(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-eye"))return checkSurface(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-grade"))return checkSurface(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-rain-compare"))return checkShelter(session,false,true);
        if(argc>3&&!wcscmp(argv[3],L"--gre-wet-shelter"))return checkShelter(session,false);
        if(argc>3&&!wcscmp(argv[3],L"--gre-ssr-compare"))return checkSurface(session,true,true);
        if(argc>3&&!wcscmp(argv[3],L"--gre-ssr-pairs"))return checkSurface(session,true);
        if(argc>3&&!wcscmp(argv[3],L"--gre-puddles"))return checkShelter(session,true);
        if(argc>3&&!wcscmp(argv[3],L"--hands"))return checkHands(session);
        if(argc>3&&!wcscmp(argv[3],L"--gre-ssr-timing"))return checkRainTiming(session,true);
        if(argc>3&&!wcscmp(argv[3],L"--gre-rain-timing"))return checkRainTiming(session);
        return argc>3&&!wcscmp(argv[3],L"--surfaces") ? checkSurface(session) : 0;
    }
    return 6;
}
