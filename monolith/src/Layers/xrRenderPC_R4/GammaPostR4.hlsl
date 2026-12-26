// R4 supplies a display-referred frame and view-space position.z in metres.
// Render after flares and before HUD. All composition and histories stay on GPU.
cbuffer Parameters:register(b0) {
    float4 viewport; // width, height, inverse width and height
    float4 grade;    // exp2(EV), contrast, saturation, bloom
    float4 optics;   // focus m, manual radius or -1, limit, bounce
    float4 clockAir; // seconds elapsed, history weight, quality, mask
    float4 rightAxis,upAxis,forwardAxis,oldRight,oldUp,oldForward,eyeStep;
    float4 focusMode; // profile, ADS, movement, has viewmodel mask
}
#define quality clockAir.z
#define GRE_R4_LENS 1
Texture2D<float3> sceneHighlights:register(t9);
Texture2D<float> weaponMask:register(t8);
Texture2D<float4> rawImage:register(t0);
Texture2D<float4> positions:register(t1);
Texture2D<float4> contact:register(t2);
Texture2D<float4> prior:register(t3);
Texture2D<float4> sceneColour:register(t4);
Texture2D<float4> mirrorColour:register(t6);
Texture2D<float4> glare:register(t7);
SamplerState frameFilter:register(s0);
struct Sky {float4 clip:SV_Position;};
Sky fullscreenVS(uint i:SV_VertexID){
    Sky v; v.clip=float4(float2((i<<1)&2,i&2)*float2(2,-2)+float2(-1,1),0,1);
    return v;
}
bool enabled(uint flag){return (uint(clockAir.w)&flag)!=0;}
int2 limitPixel(int2 p){return clamp(p,0,int2(viewport.xy)-1);}
float weaponPS(Sky input):SV_Target{return 1;}
bool viewmodel(float2 uv){
    return focusMode.w>0 && focusMode.x<2 && weaponMask.Load(int3(limitPixel(int2(uv*viewport.xy)),0))>.5;
}
float2 frameUV(float2 uv){return saturate(uv);}
float2 halfUV(float2 uv){return uv*viewport.xy/(2*ceil(viewport.xy*.5));}
float depthAt(int2 p){
    float z=positions.Load(int3(p,0)).z;
    return z>.02 && z<4000?z:4000;
}
float focusDepth(float2 uv){return depthAt(limitPixel(int2(uv*viewport.xy)));}
float3 linearRGB(float3 c){return pow(max(c,0),2.2);}
float3 rayAt(float2 uv){
    float2 s=(uv*2-1)*float2(rightAxis.w,-upAxis.w);
    return float3(s,1);
}
float sideIntegral(float nv,float nt,float c){
    // Integral of (nv*cos(a) + nt*sin(a))*sin(a) from 0 to acos(c).
    float s=sqrt(saturate(1-c*c));
    return .5*(nv*s*s+nt*(acos(clamp(c,-1,1))-s*c));
}

float3 contactRadiance(int2 p){return linearRGB(rawImage.Load(int3(p,0)).rgb);}
// Shared by the linear light pass and display-space fallback.
// The caller supplies a camera-facing unit normal, positive view Z and
// world-space pixel width at one metre. RGB is diffuse transfer, A visibility.
float4 gammaContact(int2 p,float3 ray,float z,float3 n,float pixelSize,float amount){
    float range=z*length(ray);
    if(range>=32)return float4(0,0,0,1);
    float3 view=-normalize(ray);
    float nv=max(.002,dot(n,view));
    float radius=.62;
    float maxPixels=clamp(radius/(z*pixelSize),3,64);
    float seed=frac(dot(float2(p),float2(.75487767,.56984029)));
    float occluded=0,full=0;
    float3 bounce=0;
    int directions=quality>=3?4:quality>=1?3:2;
    [loop] for(int i=0;i<directions;i++){
        float angle=(i+seed)*(3.14159265/directions);
        float2 axis=float2(cos(angle),sin(angle));
        float3 along=float3(axis.x,-axis.y,0);
        float3 tangent=normalize(along-view*dot(view,along));
        float nt=dot(n,tangent),projected=sqrt(nv*nv+nt*nt);
        full+=projected;
        [unroll] for(int s=0;s<2;s++){
            float signSide=s?1:-1,slope=nt*signSide;
            float openCos=clamp(-slope/projected,-1,1),horizon=openCos;
            int2 hit=p;
            [unroll] for(int j=0;j<4;j++){
                float f=j==0?0:(j-.52+.92*frac(3.17*seed+i*.37+s*.51))/3.;
                int2 off=int2(round(axis*(signSide*(1.5+(maxPixels-1.5)*f*f))));
                float other=depthAt(p+off);
                float3 delta=ray*(other-z)+float3(off.x,-off.y,0)*(pixelSize*other);
                float r2=dot(delta,delta);
                if(r2>=radius*radius)continue;
                float3 toward=delta*rsqrt(max(1e-9,r2));
                float weight=smoothstep(.025,.16,dot(n,toward))*(1-smoothstep(.04,1,r2/(radius*radius)));
                float candidate=lerp(openCos,dot(view,toward),weight);
                if(candidate>horizon){horizon=candidate;hit=p+off;}
            }
            float loss=max(0,sideIntegral(nv,slope,openCos)-sideIntegral(nv,slope,horizon));
            occluded+=loss;
            if(amount>0&&range<16&&loss>0)
                bounce+=loss*min(.48,contactRadiance(hit));
        }
    }
    float norm=rcp(max(.001,full));
    return float4(bounce*(amount*norm*(1-smoothstep(9,16,range))),
        1-.68*saturate(occluded*norm)*(1-smoothstep(16,32,range)));
}

RWTexture2D<float> nextLens:register(u0);
Texture2D<float> liveLens:register(t5);
#ifdef GRE_AUTOFOCUS
groupshared float centreDepth[25];
[numthreads(5,5,1)]
void autofocusCS(uint3 cell:SV_GroupThreadID,uint i:SV_GroupIndex){
    float2 uv=.5+(float2(cell.xy)-2)*.006*viewport.y/viewport.xy;
    float d=focusDepth(uv);
#ifdef GRE_R4_LENS
    if(viewmodel(uv))d=4000;
#endif
    centreDepth[i]=d;
    GroupMemoryBarrierWithGroupSync();
    // Rank ties by lane so exactly one thread owns the median.
    uint rank=0,support=0;
    [unroll]for(uint j=0;j<25;j++){
        float other=centreDepth[j];
        rank+=other<d||(other==d&&j<i)?1:0;
        support+=abs(other-d)<.12*d?1:0;
    }
    if(rank!=12)return;
    float4 state;
    [unroll]for(uint k=0;k<4;k++)state[k]=nextLens[uint2(k,0)];
    float dt=clockAir.x;
    // A few moving twigs cannot keep pulling focus across the frame.
    // A narrow field of view should also let the player inspect props
    // across a flooded bay. Use the live lens, including the zoom ramp.
#ifdef GRE_R4_LENS
    bool inspect=focusMode.x==1;
    bool cinema=focusMode.x==2;
    float range=cinema?7.5:inspect?3.8:2.2;
    float dwell=cinema?.075:inspect?.12:.18;
    float motion=cinema?0:focusMode.z;
    float aim=cinema?0:focusMode.y;
    float target=d<range&&d>.12&&support>=13&&motion<.95&&aim<.3?rcp(max(.22,d)):0;
#else
    float zoom=marsh.x<0?1-smoothstep(.39,.66,upAxis.w):0;
    float range=marsh.x<0?7.5+4*zoom:5.2;
    float target=d<range&&support>=10?rcp(max(.22,d)):0;
    float dwell=.06;
#endif
    float tolerance=max(.028,.17*target);
    if(abs(target-state.z)>tolerance)state.w=0;
    state.z=target;
    state.w=min(1,state.w+dt);
#ifdef GRE_R4_LENS
    if(motion>.2||aim>.05)state.y*=exp(-22*dt*max(motion,aim));
    if(state.w<dwell&&state.x>0&&target>0&&abs(target-state.x)>.25*state.x)state.y*=exp(-12*dt);
#endif
    if(state.w>=(target>0?dwell:.095)){
        // Keep the same subject detection and dwell time for slow camera moves.
        float drive=dt*saturate(-optics.y);
#ifdef GRE_R4_LENS
        float strength=target>0?(1-smoothstep(cinema?3.8:inspect?1.2:.72,range,d))*(1-motion)*(1-aim):0;
#else
        float strength=target>0?1-smoothstep(marsh.x<0?3.8+3.2*zoom:2.4,range,d):0;
#endif
        if(target>0){
            if(state.y<.1)state.x=target;
            else if(abs(state.x-target)>.012*target)
                state.x=lerp(state.x,target,1-exp(-18*drive));
        }
        // Keep the last plane while opening back out to a wide view.
#ifdef GRE_R4_LENS
        float maxRadius=min(optics.z,cinema?20:inspect?13:7)*viewport.y/1440.;
#else
        float maxRadius=clamp((marsh.x<0?16+6*zoom:13)*viewport.y/1440.,5,22);
#endif
        state.y=lerp(state.y,strength*maxRadius,1-exp(-12*drive));
        if(state.y<.1&&strength==0)state.xy=0;
    }
    [unroll]for(uint channel=0;channel<4;channel++)nextLens[uint2(channel,0)]=state[channel];
}
#endif
float2 lensSettings(){
    if(optics.y>=0)return optics.xy;
    float2 live=float2(liveLens.Load(int3(0,0,0)),liveLens.Load(int3(1,0,0)));
    return float2(rcp(max(.01,live.x)),live.y);
}
float signedBlur(float d){
    float2 lens=lensSettings();
    float relative=1-lens.x/max(.05,d);
    float tolerance=optics.y<0?.09:.045;
#ifdef GRE_R4_LENS
    if(optics.y<0&&focusMode.x==0)tolerance=.18;
    lens.y*=focusMode.x==2?1:1-smoothstep(.04,.65,focusMode.y);
    return sign(relative)*min(min(24,lens.y),max(0,abs(relative)-tolerance)*lens.y);
#else
    return sign(relative)*min(24,max(0,abs(relative)-tolerance)*lens.y);
#endif
}
// Reuse the mirror after water composition. The half-size RGB taps cover
// the gaps between aperture samples. Alpha is signed circle of confusion.
float4 lensPrefilterPS(Sky input):SV_Target{
    if(lensSettings().y<.01)return 0;
    float2 uv=input.clip.xy*2/viewport.xy;
#ifdef GRE_R4_LENS
    if(viewmodel(uv))return float4(sceneColour.SampleLevel(frameFilter,frameUV(uv),0).rgb,0);
#endif
    return float4(sceneColour.SampleLevel(frameFilter,frameUV(uv),0).rgb,signedBlur(focusDepth(uv)));
}
float4 lensPS(Sky input):SV_Target{
    float2 uv=input.clip.xy/viewport.xy;
    float3 c=sceneColour.Load(int3(int2(input.clip.xy),0)).rgb;
    if(lensSettings().y<.01)return float4(c,1);
#ifdef GRE_R4_LENS
    if(viewmodel(uv))return float4(c,1);
#endif
    float coc=signedBlur(focusDepth(uv)),radius=abs(coc);
    [branch]if(radius<.55)return float4(c,1);
    float3 sum=c;
    float weight=1;
    const int taps=quality>=3?28:quality>=2?18:10;
    [loop]for(int i=0;i<taps;++i){
        float a=i*2.399963;
        float distance=sqrt((i+.5)/taps)*radius;
        float2 tap=uv+float2(cos(a),sin(a))*distance/viewport.xy;
        float4 source=mirrorColour.SampleLevel(frameFilter,halfUV(tap),clamp(log2(max(1,radius*.23)),0,2));
        // A nearer, sharp silhouette must not smear onto a distant layer.
        float w=coc>0?smoothstep(.05,.95,source.a/max(1,distance)):1;
        sum+=source.rgb*w;
        weight+=w;
    }
    return float4(lerp(c,sum/weight,smoothstep(.55,2,radius)),1);
}
float3 filmic(float3 c){
    float lum=max(1e-6,dot(c,float3(.2126,.7152,.0722)));
    c=max(0,lerp(lum.xxx,c,grade.z))*pow(lum/.18,grade.y-1);
    float peak=max(c.r,max(c.g,c.b));
    const float knee=.34;
    float excess=max(0,peak-knee);
    float mapped=knee+(1-knee)*excess/(1-knee+excess);
    return c*min(1,mapped/max(peak,1e-6));
}


// Use the more continuous side for each depth derivative at silhouettes.
float3 differential(int2 p,int2 off,float3 ray,float z){
    float plus=depthAt(p+off),minus=depthAt(p-off);
    bool positive=abs(plus-z)<=abs(minus-z);
    float other=positive?plus:minus;
    return ray*((other-z)*(positive?1:-1))+float3(float2(off)*float2(1,-1)*(2*upAxis.w*other/viewport.y),0);
}
float4 contactPS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy)*2;
    float z=depthAt(p);
    float3 ray=rayAt((p+.5)*viewport.zw);
    float range=z*length(ray);
    if(range>=32)return float4(0,0,0,1);
    float3 n=cross(differential(p,int2(1,0),ray,z),differential(p,int2(0,1),ray,z));
    float3 view=-normalize(ray);
    n*=rsqrt(max(dot(n,n),1e-16));
    if(dot(n,view)<0)n=-n;
    return gammaContact(p,ray,z,n,2*upAxis.w/viewport.y,optics.w);
}
float4 contactAt(int2 p,float z){
    float4 total=0;float sum=0;
    int2 start=(p-1)>>1;
    [unroll]for(int i=0;i<4;i++){
        int2 q=clamp(start+int2(i&1,i>>1),0,(int2(viewport.xy)-1)>>1);
        float2 offset=float2(q*2-p);
        float w=(1-smoothstep(.012,.045,abs(depthAt(q*2)/z-1)))/(1+dot(offset,offset));
        total+=w*contact.Load(int3(q,0));sum+=w;
    }
    return sum>.001?total/sum:float4(0,0,0,1);
}
float4 resolvePS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float2 uv=input.clip.xy*viewport.zw;
    float z=depthAt(p);
    float3 c=linearRGB(rawImage.Load(int3(p,0)).rgb);
    float3 factor=1;
    if(enabled(8)&&z<32){
        float4 ao=contactAt(p,z);
        factor=ao.a+ao.rgb;
        c*=factor;
    }
    if(!enabled(16)||clockAir.y==0||viewmodel(uv))return float4(c,z);
    float3 ray=rayAt(uv);
    float3 v=(forwardAxis.xyz+rightAxis.xyz*ray.x+upAxis.xyz*ray.y)*z;
    if(z<4000)v+=eyeStep.xyz;
    float f=dot(v,oldForward.xyz);
    float2 back=.5+float2(dot(v,oldRight.xyz)/oldRight.w,-dot(v,oldUp.xyz)/oldUp.w)*(.5/max(.001,f));
    if(f<=0||any(back<=0)||any(back>=1))return float4(c,z);
    float4 before=prior.SampleLevel(frameFilter,back,0);
    if(z<4000?abs(before.a-f)>.025*f:before.a<3999)return float4(c,z);
    float3 lo=c,hi=c;
    [unroll] for(int i=0;i<4;i++){
        int2 q=limitPixel(p+(i<2?int2(i*2-1,0):int2(0,i*2-5)));
        float3 sampleRGB=linearRGB(rawImage.Load(int3(q,0)).rgb)*factor;
        lo=min(lo,sampleRGB);hi=max(hi,sampleRGB);
    }
    float rejection=smoothstep(.035,.24,length(c-before.rgb));
    float keep=clockAir.y*(1-rejection)*saturate(1-length(uv-back)*6);
    return float4(lerp(c,clamp(before.rgb,lo-.002,hi+.002),keep),z);
}
float4 bloomPS(Sky input):SV_Target{
    float3 sum=0;
    [unroll]for(int y=-1;y<=1;y+=2)[unroll]for(int x=-1;x<=1;x+=2){
        float2 uv=(input.clip.xy*4+float2(x,y))*viewport.zw;
        float3 c=sceneColour.SampleLevel(frameFilter,uv,0).rgb;
        float peak=max(c.r,max(c.g,c.b));
        float3 glow=c*smoothstep(.38,.92,peak);
        [branch]if(enabled(32)){
            float3 hdr=sceneHighlights.SampleLevel(frameFilter,uv,0);
            float energy=max(hdr.r,max(hdr.g,hdr.b));
            // Suppress hidden emitters after forward transparency and HUD weapons.
            float visible=smoothstep(.08,.42,peak)*(viewmodel(uv)?0:1);
            float knee=smoothstep(.65,1.35,energy);
            glow=max(glow,visible*knee*hdr/(1+.25*energy));
        }
        sum+=glow;
    }
    return float4(sum*.25,1);
}
float4 finishPS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float3 c=enabled(4)?lensPS(input).rgb:sceneColour.Load(int3(p,0)).rgb;
    // Asymmetric falloff keeps a wide aiming area. The viewmodel is
    // sampled at full resolution and never leaks onto a background tap.
    float2 uvAim=input.clip.xy*viewport.zw;
    float2 edge=(uvAim*2-1)*float2(1,.55);
    float peripheral=eyeStep.w*smoothstep(.12,.97,focusMode.y)*smoothstep(.40,1.03,length(edge));
    [branch]if(peripheral>.005&&focusMode.w>0&&weaponMask.Load(int3(p,0))<.5){
        float radius=min(8,6*viewport.y/1440.)*sqrt(peripheral);
        float3 sum=c*2;float weight=2;
        [unroll]for(int k=0;k<12;k++){
            float a=k*2.399963;
            float2 t=uvAim+float2(cos(a),sin(a))*sqrt((k+.5)/12)*radius*viewport.zw;
            if(weaponMask.Load(int3(limitPixel(int2(t*viewport.xy)),0))>.5)continue;
            sum+=sceneColour.SampleLevel(frameFilter,t,0).rgb;weight++;
        }
        c=lerp(c,sum/weight,saturate(1.4*peripheral));
    }
    if(enabled(2)){
        float2 uv=input.clip.xy*viewport.zw;
        float3 sum=0;
        [unroll]for(int i=0;i<12;i++){
            float a=i*2.399963;
            sum+=glare.SampleLevel(frameFilter,uv+float2(cos(a),sin(a))*sqrt((i+.5)/12)*17*viewport.zw,0).rgb;
        }
        c+=sum*(grade.w*.028);
    }
    if(enabled(1)){
        // Invert Horizon's highlight knee first. A neutral grade should not
        // tone-map an already display-referred R4 frame a second time.
        float peak=min(.995,max(c.r,max(c.g,c.b)));
        c*=1+max(0,peak-.34)*max(0,peak-.34)/max(1e-5,(1-peak)*peak);
        c=filmic(c*grade.x);
    }
    return float4(pow(saturate(c),1/2.2),rawImage.Load(int3(p,0)).a);
}
