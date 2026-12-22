// Optional GRWE adapter. Called after the native weather mixer, before the
// rain and render callbacks. No Godot dependency or per-frame file access.
// A negative amplitude preserves the original water path (including GRW1-6).
// Negative gain preserves the standard R4/Horizon routing.
// x = profile mode (0 keeps the renderer choice), y/z = screen length/radius,
// w = authored strength before daylight modulation (-1 inherits the weather).
ENGINE_API Fvector4 ps_gamma_shafts = {0.f,1.f,1.f,-1.f};
ENGINE_API Fvector4 ps_gamma_occlusion = {-1.f,.35f,32.f,.6f};
ENGINE_API Fvector4 ps_gamma_eye = {-1.f,350.f,1200.f,1.f};
ENGINE_API float ps_gamma_meter = 0.f;
ENGINE_API Fvector4 ps_gamma_grade = {-1.f,0.f,1.f,0.f};
ENGINE_API Fvector4 ps_gamma_pom = {-1.f,0.f,0.f,0.f};
ENGINE_API Fvector4 ps_gamma_terrain_pom = {-1.f,0.f,0.f,0.f};
ENGINE_API Fvector4 ps_gamma_detail = {-1.f,1.f,1.f,1.f};
ENGINE_API Fvector4 ps_gamma_water = {-1.f,1.f,1.f,1.f};
ENGINE_API Fvector4 ps_gamma_ssr = {1.f,1.f,.25f,0.f};
ENGINE_API Fvector4 ps_gamma_wet_shape = {0.f,1.f,1.f,0.f};
ENGINE_API Fvector4 ps_gamma_wet_objects = {1.f,1.f,1.f,0.f};
ENGINE_API Fvector4 ps_gamma_wet_response = {0.f,0.f,1.f,1.f};

namespace GammaWeatherR4 {
#include "GammaWeatherProfile.inl"
// Store offsets from the lower bound plus one. Zero inherits the current
// profile, even for signed exposure compensation.
struct Surface {
    using W=WeatherProfile;
    int overrides[W::Count]{};
    bool set(const char* key,int value){
        if(!key)return false;
        int index=-1;
#define WET_FIELD(name,label) if(!strcmp(key,#name))index=W::name;
        WET_FIELD(Shafts,"")
        WET_FIELD(Exposure,"")
        WET_FIELD(Bloom,"")
#include "GammaWetFields.inc"
#undef WET_FIELD
        if(index<0 || value<W::schema[index][0] || value>W::schema[index][1])return false;
        overrides[index]=value-W::schema[index][0]+1;
        return true;
    }
    int setting(const WeatherProfile* profile,int i) const {
        const int v=overrides[i];
        return v?v-1+W::schema[i][0]:profile?profile->values[i]:W::schema[i][2];
    }
    bool cycle(const WeatherProfile* profile) const {
        return setting(profile,W::CycleWeather)!=0;
    }
    // CEnvDescriptorMixer has already interpolated the current two LTX keys.
    // Never write the source keys, seed film, advance time or restart a WFX.
    void adjustCycle(const WeatherProfile* profile,CEnvDescriptorMixer& e,float gameTime) const {
        auto scale=[&](int i){return .01f*float(setting(profile,i));};
        if(setting(profile,W::CycleRain)!=100)
            e.rain_density=clampr(e.rain_density*scale(W::CycleRain),0.f,1.f);
        if(setting(profile,W::CycleFog)!=100){
            e.fog_density=clampr(e.fog_density*scale(W::CycleFog),0.f,1.f);
            e.fog_near=(1.f-e.fog_density)*.85f*e.fog_distance;
            e.lowland_fog_density*=scale(W::CycleFog);
        }
        // The native cycle owns shaft intensity unless the graph explicitly sets it.
        if(overrides[W::Shafts])e.m_fSunShaftsIntensity=scale(W::Shafts);
        const float amount=scale(W::NightLight);
        if(amount==0.f)return;
        const float hour=gameTime/3600.f;
        const float t=clampr((std::abs(hour-12.f)-7.f)*.5f,0.f,1.f);
        const float weight=amount*t*t*(3.f-2.f*t);
        if(weight==0.f)return;
        auto lift=[&](Fvector& color,float gain){
            const float delta=gain*weight;
            color.x=(std::max)(0.f,color.x+delta);
            color.y=(std::max)(0.f,color.y+delta);
            color.z=(std::max)(0.f,color.z+delta);
        };
        lift(e.ambient,.002f);
        lift(e.sky_color,.1f);
        lift(e.rain_color,.2f);
        lift(e.sun_color,.02f);
        e.hemi_color.x=(std::max)(0.f,e.hemi_color.x+.02f*weight);
        e.hemi_color.y=(std::max)(0.f,e.hemi_color.y+.02f*weight);
        e.hemi_color.z=(std::max)(0.f,e.hemi_color.z+.02f*weight);
    }
    void publish(const WeatherProfile* profile,float rain) const {
        auto get=[&](int i){return setting(profile,i);};
        auto f=[&](int i){return .01f*float(get(i));};
        ps_gamma_shafts.set(float(get(W::ShaftMode)),f(W::ShaftLength),f(W::ShaftRadius),
            (profile&&!cycle(profile))||overrides[W::Shafts]?f(W::Shafts):-1.f);
        ps_gamma_occlusion.set(get(W::Occlusion)?f(W::AoStrength):-1.f,f(W::AoRadius),
            float(get(W::AoRange)),f(W::SunContact));
        ps_gamma_meter=f(W::Metering);
        ps_gamma_eye.set(get(W::EyeAdaptation)?std::exp2(f(W::Exposure)):-1.f,
            float(get(W::BrightMs)),float(get(W::DarkMs)),f(W::Bloom));
        ps_gamma_grade.set(get(W::ColorGrading)?f(W::LutStrength):-1.f,
            float(get(W::LutFirst)),float(get(W::LutSecond)),f(W::LutBlend));
        if(get(W::ParallaxMaps)){
            ps_gamma_pom.set(float(get(W::ObjectSteps)),float(get(W::ObjectRange)),.001f*get(W::ObjectHeight),f(W::ObjectAO));
            ps_gamma_terrain_pom.set(float(get(W::TerrainSteps)),float(get(W::TerrainRange)),.001f*get(W::TerrainHeight),0.f);
        }else ps_gamma_pom.x=ps_gamma_terrain_pom.x=-1.f;
        ps_gamma_detail.set(get(W::DetailTextures)?float(get(W::DetailRange)):-1.f,
            f(W::DetailColor),f(W::DetailNormal),f(W::DetailGloss));
        ps_gamma_water.set(get(W::WaterOptics)?f(W::WaterWaves):-1.f,
            f(W::WaterRefraction),f(W::WaterTurbidity),f(W::WaterReflection));
        if(!get(W::WetMaterials)){ps_gamma_wet_shape.x=0.f;return;}
        ps_gamma_ssr.set(f(W::SSRStrength),f(W::SSRResolution),f(W::SSRBlur),f(W::SSRHistory));
        // Only the extra specular response of falling rain has inertia. The
        // film still comes from AXR wetness, cover is evaluated per pixel,
        // and splash normals stop on the first frame without precipitation.
        // Ripple animation speed must not set the intensity of the film.
        const float recent=ps_gamma_wet_shape.x>0.f
            ? rain+(ps_gamma_wet_objects.w-rain)*std::exp(-Device.fTimeDelta/.45f)
            : rain;
        ps_gamma_wet_shape.set(1.f,f(W::PuddleScale),f(W::PuddleSize),f(W::PuddleEdge));
        ps_gamma_wet_objects.set(f(W::ObjectGloss),f(W::ObjectDrops),f(W::ObjectRunoff),recent);
        ps_gamma_wet_response.set(f(W::PuddleGloss),f(W::GroundFilm),f(W::PuddleRipples),f(W::TerrainRelief));
    }
};
static Surface surface;
// AXR calibrated its per-frame increment at a fixed cadence. Keep that
// cadence for legacy scenes and integrate by game time for GRW4 materials.
static float wetnessStep(){
    return ps_gamma_wet_shape.x>0.f ? Device.fTimeDelta*60.f : 1.f;
}
struct Adapter : WeatherProfile {
    bool ready=false,logged=false,seedWetness=true;
    float start=0;
    Adapter(bool live=false){
        if(live)return;
        ready=read(L"gamma-weather.grw");
        start=Device.fTimeGlobal;
        if(!ready)Msg("! Gamma weather: rejected profile");
    }
    void apply(CEnvDescriptorMixer& e,float& wetness){
        if(!ready)return;
        constexpr float rad=0.01745329252f;
        auto f=[&](int i){return .01f*float(values[i]);};
        auto saturate=[](float n){return n<=0?0.f:n>=1?1.f:n;};
        auto ramp=[&](float n){n=saturate(n);return n*n*(3-2*n);};
        const float seconds=Device.fTimeGlobal-start;
        const bool cycle=values[DayMinutes]>0;
        const float hour=cycle?std::fmod(values[StartHour]+seconds*.4f/values[DayMinutes],24.f):float(values[StartHour]);
        const float phase=values[FrontSeconds]?std::fmod(seconds/values[FrontSeconds],1.f):0.f;
        const float front=ramp((phase-.10f)/.17f)*ramp((.54f-phase)/.20f);
        const float rain=ramp((phase-.17f)/.13f)*ramp((.49f-phase)/.11f);
        const float orbit=cycle?(hour-6)*15*rad:0.f;
        const float altitude=cycle?std::sin(orbit):1.f;
        const bool moon=altitude<0.f;
        const float day=ramp((altitude+.18f)/.41f);
        const float ambient=f(NightSky)+(1.f-f(NightSky))*day;
        const float yaw=values[Azimuth]*rad+orbit+(moon?180*rad:0.f);
        const float pitch=(std::max)(.004f,std::abs(altitude)*values[Elevation]*rad);
        const float direct=(moon?f(MoonPower):f(Intensity))*ramp(std::abs(altitude)/.26f);
        e.sun_dir.set(-std::sin(yaw)*std::cos(pitch),-std::sin(pitch),-std::cos(yaw)*std::cos(pitch));
        e.sun_color.set(moon?.48f:f(Red),moon?.67f:f(Green),moon?1.f:f(Blue)).mul(direct);
        e.ambient.mul(ambient*f(Ambient));
        e.hemi_color.x*=ambient;e.hemi_color.y*=ambient;e.hemi_color.z*=ambient;
        e.sky_color.mul(ambient);
        e.clouds_color.w=saturate(f(Cloud)+(f(CloudPeak)-f(Cloud))*front);
        const int shaftOverride=surface.overrides[Shafts];
        e.m_fSunShaftsIntensity=(shaftOverride?.01f*float(shaftOverride-1):f(Shafts))*direct;
        e.wind_direction=values[Heading]*rad;
        e.wind_velocity=f(Speed)*10.f*(1.f+.35f*f(Gusts)*std::sin(seconds*1.13f));
        e.rain_density=saturate(f(Rain)+(f(RainPeak)-f(Rain))*rain+.25f*f(Drizzle));
        const float mist=f(Mist)*(1.f+.6f*front);
        // R4's linear fog distances approximate the Horizon extinction curve.
        e.fog_density=saturate(.36f*mist+.18f*f(Haze));
        e.fog_distance=(std::max)(12.f,e.far_plane/(1.f+1.15f*f(Haze)+.48f*mist));
        e.fog_near=(1.f-e.fog_density)*.85f*e.fog_distance;
        e.fog_far=.99f*e.fog_distance;
        e.fog_color.set(f(FogRed),f(FogGreen),f(FogBlue)).mul(.62f*ambient);
        e.lowland_fog_height=float(values[SeaLevel]);
        // Horizon extinction is per metre. The R4 height shader integrates
        // distance * height below the ceiling, so its coefficient is per m².
        const float column=(std::max)(1.f,std::abs(e.lowland_fog_height));
        e.lowland_fog_density=(.00255f*mist+.00115f*f(Bank))/column;
        if(!logged){
            if(seedWetness)wetness=f(Wet);
            Msg("* Gamma weather: GRWE mist %d haze %d rain %d shafts %d wetMaterials %d gloss %d objects %d %d %d",values[Mist],values[Haze],values[Rain],values[Shafts],values[WetMaterials],values[PuddleGloss],values[ObjectGloss],values[ObjectDrops],values[ObjectRunoff]);
            logged=true;
        }
    }
};
static const WeatherProfile* mix(CEnvDescriptorMixer* env,float& wetness){
    if(GammaPlayActive&&env&&g_pGameLevel){
        static Adapter live(true);
        int next[WeatherProfile::Count]{};
        auto* host=GammaPlayActive;
        if(!host->profile(host->self,next,WeatherProfile::Count)){
            live.ready=false;
            return nullptr;
        }
        for(int i=0;i<WeatherProfile::Count;i++)
            if(next[i]<WeatherProfile::schema[i][0]||next[i]>WeatherProfile::schema[i][1])return nullptr;
        if(!live.ready||memcmp(live.values,next,sizeof(next))){
            if(!live.ready||live.values[WeatherProfile::StartHour]!=next[WeatherProfile::StartHour])
                live.start=Device.fTimeGlobal;
            live.seedWetness=!live.ready || live.values[WeatherProfile::Wet]!=next[WeatherProfile::Wet];
            live.ready=true;
            live.logged=false;
            std::copy_n(next,WeatherProfile::Count,live.values);
        }
        // While the level owns the weather, the film has already evolved
        // from current rain. Switching back must not replay the preset seed.
        if(surface.cycle(&live))live.seedWetness=false;
        else live.apply(*env,wetness);
        return &live;
    }
    static const bool enabled=strstr(Core.Params,"-gamma_weather")||strstr(Core.Params,"-gamma_godot_weather");
    if(enabled&&env&&g_pGameLevel){
        static Adapter profile;
        if(surface.cycle(&profile))profile.seedWetness=false;
        else if(profile.ready)profile.apply(*env,wetness);
        if(profile.ready)return &profile;
    }
    return nullptr;
}
static bool update(CEnvDescriptorMixer* env,float& wetness,float gameTime){
    const auto* profile=mix(env,wetness);
    const bool native=surface.cycle(profile);
    if(native&&env)surface.adjustCycle(profile,*env,gameTime);
    surface.publish(profile,env?env->rain_density:0.f);
    if(env && !profile && ps_gamma_shafts.w>=0.f)env->m_fSunShaftsIntensity=ps_gamma_shafts.w;
    return profile!=nullptr&&!native;
}
}
ENGINE_API bool GammaSetSurface(const char* field,int value){
    if(!GammaPlayActive&&!strstr(Core.Params,"-gamma_weather"))return false;
    return GammaWeatherR4::surface.set(field,value);
}
ENGINE_API void GammaResetSurface(){
    GammaWeatherR4::surface={};
    ps_gamma_shafts.set(0.f,1.f,1.f,-1.f);
    ps_gamma_eye.x=ps_gamma_occlusion.x=-1.f;
    ps_gamma_grade.x=-1.f;
    ps_gamma_water.x=-1.f;
    ps_gamma_detail.x=-1.f;
    ps_gamma_pom.x=ps_gamma_terrain_pom.x=-1.f;
    ps_gamma_wet_shape.x=0.f;
}
