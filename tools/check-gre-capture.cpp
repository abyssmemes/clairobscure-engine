// Exercise the same CPU conversions linked into xrRender_R4.dll.
#include "../engine/GammaCapture.h"
#ifdef GRE_CAPTURE_GPU
#define NOMINMAX
#include <dxgi1_2.h>
#include <wrl/client.h>
#include "../engine/GammaFrame12.h"
#pragma comment(lib,"dxgi.lib")
#endif
#include <vector>
#include <cstdio>
#include <cassert>
#include <cstring>
using namespace GammaFrame12;

static unsigned* pixels(void* output,unsigned count){
    auto& data=*static_cast<std::vector<unsigned>*>(output);
    data.resize(count);
    return data.data();
}
static void append(void* sink,const void* src,unsigned count){
    auto& bytes=*static_cast<std::vector<unsigned char>*>(sink);
    auto p=static_cast<const unsigned char*>(src);
    bytes.insert(bytes.end(),p,p+count);
}

#ifdef GRE_CAPTURE_GPU
static unsigned loads=0,delivered=0,expectedWidth=0,expectedHeight=0;
static bool expectedHDR=false;

static bool loadTriangle(){
    ++loads;
    const Vertex corners[]={{-1,-1,2,0,0,-1,0,1},{0,1,2,0,0,-1,.5f,0},{1,-1,2,0,0,-1,1,1}};
    const unsigned short order[]={0,1,2};
    vertices(0,corners,3);
    indices(0,order,3);
    unsigned image[33]={};
    image[0]=0x20534444;image[1]=124;image[2]=0x100f;
    image[3]=image[4]=1;image[5]=4;image[19]=32;image[20]=0x41;
    image[22]=32;image[23]=255;image[24]=0xff00;image[25]=0xff0000;
    image[26]=0xff000000;image[27]=0x1000;image[32]=0xff0000ff;
    texture(1,reinterpret_cast<const unsigned char*>(image),sizeof(image));
    return true;
}
static bool deliveredFrame(const Params& p,bool hdr,const void* color,unsigned pitch,const void* z,unsigned stride,unsigned){
    assert(p.w==expectedWidth&&p.h==expectedHeight&&hdr==expectedHDR);
    assert(color&&pitch>=p.w*(hdr?8:4)&&z&&stride>=p.w*8);
    ++delivered;
    return true;
}
extern "C" int __cdecl GammaHorizonOptionsV1(const int*,unsigned,char*,unsigned);
static void checkResize(){
    char reportBuffer[1024]{};
    int options[]={512,0,0,100<<11};
    for(int percent:{0,50,75,100,101,49,1,0}){
        options[1]=(percent<<16)|2;
        const bool accept=!percent||(percent>=50&&percent<=100);
        assert(bool(GammaHorizonOptionsV1(options,4,reportBuffer,sizeof(reportBuffer)))==accept);
        if(accept)assert(controls().scaled(1280)==(percent?1280u*percent/100:1280u));
    }
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    assert(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
    assert(SUCCEEDED(factory->EnumAdapters1(0,&adapter)));
    beginLevel();
    material(1,"default","red");
    Mesh triangle{};
    triangle.count=triangle.length=3;triangle.shader=1;triangle.bounds={0,0,2,1.5f};
    triangle.model[0].x=triangle.model[1].y=triangle.model[2].z=triangle.model[3].w=1;
    mesh(triangle);
    View view{};
    view.camera={{1,0,0,1},{0,1,0,.6f},{0,0,1,0},{},{0,0,-1,0},{1,1,1,0},{.4f,.4f,.4f,0},
                 319,181,GammaLightR4::Direct12|GammaLightR4::Hdr,1};
    view.load=loadTriangle;view.send=deliveredFrame;view.wantsDepth=true;
    view.mode.distance=100;view.hudScale=1;view.curve={1,1,1,0};
    auto draw=[&](unsigned w,unsigned h,bool hdr){
        expectedWidth=view.camera.w=w;expectedHeight=view.camera.h=h;
        expectedHDR=hdr;view.mode.peak=hdr?4.f:1.f;
        ++view.frame;
        assert(render(adapter.Get(),view,{}));
        assert(report().frames==view.frame&&report().triangles==1&&loads==1);
    };
    std::vector<unsigned> data;
    auto verify=[&](unsigned w,unsigned h,bool async){
        Capture image{0,0,&data,pixels};
        assert(async?endCapture(image):readCapture(image));
        assert(image.width==w&&image.height==h&&data.size()==size_t(w)*h);
        const unsigned pixel=data[(h/2)*w+w/2];
        assert(((pixel>>16)&255)>((pixel>>8)&255));
    };
    draw(319,181,false);
    assert(beginCapture());
    draw(641,359,true);
    verify(319,181,true);
    verify(641,359,false);
    draw(641,359,true);
    assert(delivered==1&&beginCapture());
    draw(319,181,false);
    verify(641,359,true);
    verify(319,181,false);
    draw(319,181,false);
    assert(delivered==2&&loads==1);
    endLevel();
    puts("R4 resize OK: 5 frames, one geometry upload, 2 async captures, HDR and depth");
}
#endif
int main(){
    // Two rows of three texels with unused bytes after each row.
    const unsigned source[]={0x000000ff,0x0000ff00,0x00ff0000,0xdeadbeef,
                             0x00ffffff,0x00000000,0x00123456,0xdeadbeef};
    std::vector<unsigned> data;
    Capture shot{0,0,&data,pixels};
    assert(!convertCapture(shot,source,11,3,2,PixelLayout::RGBA));
    assert(convertCapture(shot,source,16,3,2,PixelLayout::RGBA));
    assert(shot.width==3&&shot.height==2&&data.size()==6);
    assert(data[0]==0xffff0000&&data[2]==0xff0000ff&&data[3]==0xffffffff&&data[5]==0xff563412);
    for(bool jpeg:{false,true}){
        std::vector<unsigned char> bytes;
        assert(encodeStill(data.data(),3,2,jpeg,&bytes,append));
        assert(bytes.size()>32);
        if(jpeg)assert(bytes[0]==255&&bytes[1]==216&&bytes[bytes.size()-2]==255&&bytes.back()==217);
        else assert(!memcmp(bytes.data(),"\x89PNG\r\n\x1a\n",8)&&bytes[19]==3&&bytes[23]==2);
    }
    shot.width=shot.height=0;
    assert(convertCapture(shot,source,16,3,2,PixelLayout::BGRA));
    assert(data[0]==0xff0000ff&&data[5]==0xff123456);
    const unsigned short half[]={0x4000,0x3c00,0,0,0x3800,0,0x3c00,0};
    shot.width=shot.height=0;
    assert(convertCapture(shot,half,16,2,1,PixelLayout::LinearHalf));
    assert(data[0]==0xffffff00&&data[1]==0xffba00ff);
    shot.width=641;shot.height=479;
    assert(convertCapture(shot,source,16,3,2,PixelLayout::RGBA));
    assert(data.size()==32+161*120*2&&data[0]==0x20534444&&data[21]==0x31545844);
    assert(data[3]==479&&data[4]==641&&data[5]==161*120*8&&data[32]==0xf800f800);
    shot.width=2049;
    assert(!convertCapture(shot,source,16,3,2,PixelLayout::RGBA));
#ifdef GRE_CAPTURE_GPU
    checkResize();
#endif
    puts("R4 capture OK: RGBA, BGRA, FP16, padded rows, PNG, JPEG, BC1 edges");
}
