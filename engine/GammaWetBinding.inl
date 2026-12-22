extern ENGINE_API Fvector4 ps_gamma_wet_shape;
extern ENGINE_API Fvector4 ps_gamma_wet_response;
extern ENGINE_API Fvector4 ps_gamma_wet_objects;
extern ENGINE_API Fvector4 ps_gamma_water;
extern ENGINE_API Fvector4 ps_gamma_detail;
extern ENGINE_API Fvector4 ps_gamma_grade;
extern ENGINE_API Fvector4 ps_gamma_eye;
extern ENGINE_API Fvector4 ps_gamma_occlusion;
static struct GammaOcclusionBinder : public R_constant_setup {
    void setup(R_constant* C) override {
        const auto& a=ps_gamma_occlusion;
        if(Render->currentViewPort!=MAIN_VIEWPORT)RCache.set_c(C,-1.f,0.f,0.f,0.f);
        else RCache.set_c(C,a);
    }
} binder_gamma_occlusion;
extern ENGINE_API float ps_gamma_meter;
static struct GammaEyeBinder : public R_constant_setup {
    bool logged=false;
    void setup(R_constant* C) override {
        const auto& eye=ps_gamma_eye;
        if(eye.x<0.f){RCache.set_c(C,-1.f,0.f,0.f,1.f);return;}
        const float ms=1000.f*Device.fTimeDelta;
        RCache.set_c(C,eye.x,1.f-std::exp(-ms/eye.y),1.f-std::exp(-ms/eye.z),eye.w);
        if(!logged){
            Msg("* Gamma eye: gain %.3f bloom %.2f meter %.2f bright %.0f dark %.0f",eye.x,eye.w,ps_gamma_meter,eye.y,eye.z);
            logged=true;
        }
    }
} binder_gamma_eye;
extern ENGINE_API Fvector4 ps_gamma_pom;
extern ENGINE_API Fvector4 ps_gamma_terrain_pom;

// Keep the console values authoritative outside a GRE override. Terrain .w
// belongs to the water limit even while the POM controls are active.
static void gammaBindParallax(R_constant* C,const Fvector4& original,bool ground){
    Fvector4 value=ground?ps_gamma_terrain_pom:ps_gamma_pom;
    if(value.x<0.f){RCache.set_c(C,original);return;}
    if(ground)value.w=original.w;
    RCache.set_c(C,value);
    static bool logged[2]={};
    if(!logged[ground]){
        Msg("* Gamma POM: %s steps %.0f range %.0f height %.3f fourth %.2f",
            ground?"terrain":"object",value.x,value.y,value.z,value.w);
        logged[ground]=true;
    }
}
class cl_gamma_wet : public R_constant_setup {
    const Fvector4& value;
    bool logged=false;
public:
    explicit cl_gamma_wet(const Fvector4& v):value(v){}
    void setup(R_constant* C) override {
        RCache.set_c(C,value);
        if(!logged && &value==&ps_gamma_grade && value.x>=0.f){
            Msg("* Gamma LUT: strength %.2f first %.0f second %.0f blend %.2f",value.x,value.y,value.z,value.w);
            logged=true;
        }
        if(!logged && &value==&ps_gamma_detail && value.x>0.f){
            Msg("* Gamma details: bound range %.0f color %.2f normal %.2f gloss %.2f",value.x,value.y,value.z,value.w);
            logged=true;
        }
        if(!logged && &value==&ps_gamma_water && value.x>=0.f){
            Msg("* Gamma water: bound waves %.2f refraction %.2f turbidity %.2f reflection %.2f",value.x,value.y,value.z,value.w);
            logged=true;
        }
        if(!logged && ps_gamma_wet_shape.x>0.f && &value==&ps_gamma_wet_objects){
            Msg("* Gamma rain: bound gloss %.2f drops %.2f runoff %.2f",value.x,value.y,value.z);
            logged=true;
        }
        if(!logged && ps_gamma_wet_shape.x>0.f && &value==&ps_gamma_wet_response){
            Msg("* Gamma terrain: bound gloss %.2f film %.2f ripple %.2f relief %.2f",value.x,value.y,value.z,value.w);
            logged=true;
        }
    }
};
static cl_gamma_wet binder_gamma_grade(ps_gamma_grade);
static cl_gamma_wet binder_gamma_detail(ps_gamma_detail);
static cl_gamma_wet binder_gamma_water(ps_gamma_water);
static cl_gamma_wet binder_gamma_wet_shape(ps_gamma_wet_shape);
static cl_gamma_wet binder_gamma_wet_response(ps_gamma_wet_response);
static cl_gamma_wet binder_gamma_wet_objects(ps_gamma_wet_objects);
