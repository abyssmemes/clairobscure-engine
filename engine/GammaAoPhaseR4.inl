// AXR already allocates AO history and its two reusable scratch targets.
// The main viewport owns this history, previous depth is shared with SSR/IL.
extern ENGINE_API Fvector4 ps_gamma_occlusion;
void CRenderTarget::phase_ssfx_ao(){
    const auto& a=ps_gamma_occlusion;
    const u32 w=Device.dwWidth,h=Device.dwHeight;
    const u32 x=(w+1)/2,y=(h+1)/2;
    const bool useHistory=gammaAoFrame+1==Device.dwFrame && gammaAoFrame &&
        gammaAoLast.x==a.x && gammaAoLast.y==a.y && gammaAoLast.z==a.z &&
        gammaAoWidth==w && gammaAoHeight==h;
    gammaAoFrame=Device.dwFrame;
    gammaAoLast=a;
    gammaAoWidth=w;gammaAoHeight=h;
    const float rx=float(x)/w,ry=float(y)/h;
    auto draw=[&](bool resolve){
        u_setrt(resolve?rt_ssfx_temp:rt_ssfx_temp3,0,0,0);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);
        set_viewport_size(HW.pContext,float(resolve?w:x),float(resolve?h:y));
        u32 offset=0;
        const u32 c=color_rgba(0,0,0,255);
        auto* v=(FVF::TL*)RCache.Vertex.Lock(4,g_combine->vb_stride,offset);
        v[0].set(0,float(h),EPS_S,1,c,0,1);
        v[1].set(0,0,EPS_S,1,c,0,0);
        v[2].set(float(w),float(h),EPS_S,1,c,1,1);
        v[3].set(float(w),0,EPS_S,1,c,1,0);
        RCache.Vertex.Unlock(4,g_combine->vb_stride);
        RCache.set_Element(s_ssfx_ao->E[resolve?2:0]);
        RCache.set_c("ao_setup",2.f,a.x,.45f,a.y);
        if(resolve)RCache.set_c("blur_setup",rx,ry,float(w),float(h));
        else{
            RCache.set_c("ssfx_ao_setup2",a.z,.4f,.24f,.28f);
            RCache.set_c("m_current",Matrix_current);
            RCache.set_c("m_previous",Matrix_previous);
            RCache.set_c("gammaAoRect",rx,ry,useHistory?1.f:0.f,0.f);
        }
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST,offset,0,4,0,2);
    };
    draw(false);
    draw(true);
    const D3D11_BOX region={0,0,0,x,y,1};
    HW.pContext->CopySubresourceRegion(rt_ssfx_ao->pSurface,0,0,0,0,rt_ssfx_temp3->pSurface,0,&region);
    if(!useHistory)
        Msg("* Gamma AO: strength %.2f radius %.2f range %.0f contact %.2f",a.x,a.y,a.z,a.w);
}
