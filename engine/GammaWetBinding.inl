extern ENGINE_API Fvector4 ps_gamma_wet_shape;
extern ENGINE_API Fvector4 ps_gamma_wet_response;
extern ENGINE_API Fvector4 ps_gamma_wet_objects;
extern ENGINE_API Fvector4 ps_gamma_water;
extern ENGINE_API Fvector4 ps_gamma_detail;
class cl_gamma_wet : public R_constant_setup {
    const Fvector4& value;
    bool logged=false;
public:
    explicit cl_gamma_wet(const Fvector4& v):value(v){}
    void setup(R_constant* C) override {
        RCache.set_c(C,value);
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
static cl_gamma_wet binder_gamma_detail(ps_gamma_detail);
static cl_gamma_wet binder_gamma_water(ps_gamma_water);
static cl_gamma_wet binder_gamma_wet_shape(ps_gamma_wet_shape);
static cl_gamma_wet binder_gamma_wet_response(ps_gamma_wet_response);
static cl_gamma_wet binder_gamma_wet_objects(ps_gamma_wet_objects);
