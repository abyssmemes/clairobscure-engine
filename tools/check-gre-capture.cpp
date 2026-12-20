// Exercise the same CPU conversions linked into xrRender_R4.dll.
#include "../engine/GammaCapture.h"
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
    puts("R4 capture OK: RGBA, BGRA, FP16, padded rows, PNG, JPEG, BC1 edges");
}
