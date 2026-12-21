extern ENGINE_API Fvector4 ps_gamma_wet_shape;
extern ENGINE_API Fvector4 ps_gamma_wet_response;
class cl_gamma_wet : public R_constant_setup {
    const Fvector4& value;
    bool logged=false;
public:
    explicit cl_gamma_wet(const Fvector4& v):value(v){}
    void setup(R_constant* C) override {
        RCache.set_c(C,value);
        if(!logged && ps_gamma_wet_shape.x>0.f && &value==&ps_gamma_wet_response){
            Msg("* Gamma terrain: bound gloss %.2f film %.2f ripple %.2f relief %.2f",value.x,value.y,value.z,value.w);
            logged=true;
        }
    }
};
static cl_gamma_wet binder_gamma_wet_shape(ps_gamma_wet_shape);
static cl_gamma_wet binder_gamma_wet_response(ps_gamma_wet_response);
