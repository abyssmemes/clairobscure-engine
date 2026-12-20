#include "GammaCapture.h"
#include <DirectXPackedVector.h>
#include <wincodec.h>
#pragma comment(lib,"windowscodecs.lib")
#pragma comment(lib,"ole32.lib")
namespace GammaFrame12 {
namespace preview {
struct RGB {int r,g,b;};
static unsigned packed(RGB p){
    return ((p.r>>3)<<11)|((p.g>>2)<<5)|(p.b>>3);
}
static RGB expand(unsigned c){
    return {int((c>>11)*255/31),int(((c>>5)&63)*255/63),int((c&31)*255/31)};
}
static int distance(RGB a,RGB b){
    int r=a.r-b.r,g=a.g-b.g,v=a.b-b.b;
    return 2*r*r+4*g*g+v*v;
}
static void encode(const RGB* pixels,unsigned* dst){
    // Fit a four-colour BC1 palette to the longest colour axis in the tile.
    int longest=-1;
    unsigned a=0,b=0;
    for(int i=0;i<16;++i)for(int j=i+1;j<16;++j){
        int d=distance(pixels[i],pixels[j]);
        if(d>longest){longest=d;a=packed(pixels[i]);b=packed(pixels[j]);}
    }
    if(a<b)std::swap(a,b);
    dst[0]=a|(b<<16);dst[1]=0;
    if(a==b)return;
    RGB u=expand(a),v=expand(b);
    RGB table[]={u,v,{(2*u.r+v.r)/3,(2*u.g+v.g)/3,(2*u.b+v.b)/3},
        {(u.r+2*v.r)/3,(u.g+2*v.g)/3,(u.b+2*v.b)/3}};
    for(int i=0;i<16;++i){
        unsigned best=0;
        for(unsigned j=1;j<4;++j)
            if(distance(table[j],pixels[i])<distance(table[best],pixels[i]))best=j;
        dst[1]|=best<<(2*i);
    }
}
static RGB sample(const unsigned char* data,UINT pitch,UINT x,UINT y,PixelLayout layout){
    const auto* row=data+size_t(pitch)*y;
    if(layout!=PixelLayout::LinearHalf){
        const auto* c=row+4*x;
        return layout==PixelLayout::BGRA?RGB{c[2],c[1],c[0]}:RGB{c[0],c[1],c[2]};
    }
    const auto* c=reinterpret_cast<const unsigned short*>(row)+4*x;
    auto channel=[](unsigned short bits){
        float linear=DirectX::PackedVector::XMConvertHalfToFloat(bits);
        return int(255.f*std::pow(std::min(1.f,std::max(0.f,linear)),1.f/2.2f)+.5f);
    };
    return {channel(c[0]),channel(c[1]),channel(c[2])};
}
static void resize(const unsigned char* data,UINT pitch,UINT w,UINT h,PixelLayout layout,UINT width,UINT height,unsigned* dst){
    UINT count=(width+3)/4;
    for(UINT by=0;by<(height+3)/4;++by)for(UINT bx=0;bx<count;++bx){
        RGB tile[16];
        for(UINT i=0;i<16;++i){
            UINT x=std::min(width-1,4*bx+i%4),y=std::min(height-1,4*by+i/4);
            RGB sum={};
            // Stratified box filter, bounded cost even for a 4K source.
            for(UINT j=0;j<4;++j)for(UINT k=0;k<4;++k){
                auto p=sample(data,pitch,(8*x+2*k+1)*w/(8*width),(8*y+2*j+1)*h/(8*height),layout);
                sum.r+=p.r;sum.g+=p.g;sum.b+=p.b;
            }
            tile[i]={(sum.r+8)/16,(sum.g+8)/16,(sum.b+8)/16};
        }
        encode(tile,dst+2*(by*count+bx));
    }
}
}


bool convertCapture(Capture& image,const void* input,unsigned pitch,unsigned w,unsigned h,PixelLayout layout){
    if(!input||!image.allocate||!w||!h||w>16384||h>16384||pitch<w*(layout==PixelLayout::LinearHalf?8:4))return false;
    const auto* bytes=static_cast<const unsigned char*>(input);
    if(!image.width&&!image.height){
        unsigned* pixels=image.allocate(image.owner,w*h);
        if(!pixels)return false;
        image.width=w;image.height=h;
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            auto c=preview::sample(bytes,pitch,x,y,layout);
            pixels[y*w+x]=0xff000000u|(c.r<<16)|(c.g<<8)|c.b;
        }
        return true;
    }
    if(!image.width||!image.height||image.width>2048||image.height>2048)return false;
    const unsigned blocks=((image.width+3)/4)*((image.height+3)/4);
    unsigned* dds=image.allocate(image.owner,32+blocks*2);
    if(!dds)return false;
    std::fill_n(dds,32,0u);
    dds[0]=0x20534444;dds[1]=124;dds[2]=0x81007;
    dds[3]=image.height;dds[4]=image.width;dds[5]=blocks*8;
    dds[19]=32;dds[20]=4;dds[21]=0x31545844;dds[27]=0x1000;
    preview::resize(bytes,pitch,w,h,layout,image.width,image.height,dds+32);
    return true;
}

static void submitCapture(FrameDriver& frame,FrameDriver::CaptureCopy& out){
    out.staging=frame.readback(frame.display,out.row);
    out.hdr=frame.hdr;
    ComPtr<ID3D12GraphicsCommandList> list;
    check(frame.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&out.allocator)));
    check(frame.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,out.allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    D3D12_RESOURCE_BARRIER barrier={};
    // An asynchronous capture owns a separate copy so slot reuse cannot
    // overwrite its contents or drop a frame intended for the host.
    auto state=frame.shared?D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition={frame.display.Get(),0,state,D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1,&barrier);
    D3D12_TEXTURE_COPY_LOCATION src={},dst={};
    src.pResource=frame.display.Get();
    dst.pResource=out.staging.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=out.row;
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
    list->ResourceBarrier(1,&barrier);
    check(list->Close());
    ID3D12CommandList* commands[]={list.Get()};
    frame.queue->ExecuteCommandLists(1,commands);
    check(frame.queue->Signal(frame.fence.Get(),++frame.serial));
    out.serial=frame.serial;
}

static bool finishCapture(FrameDriver& frame,FrameDriver::CaptureCopy& copy,Capture& image){
    if(!copy.serial)return false;
    if(frame.fence->GetCompletedValue()<copy.serial)
        check(frame.fence->SetEventOnCompletion(copy.serial,nullptr));
    check(frame.device->GetDeviceRemovedReason());
    void* bytes=nullptr;
    check(copy.staging->Map(0,nullptr,&bytes));
    struct Unmap {
        ID3D12Resource* resource;
        ~Unmap(){D3D12_RANGE none={};resource->Unmap(0,&none);}
    } cleanup{copy.staging.Get()};
    const auto& fp=copy.row.Footprint;
    return convertCapture(image,static_cast<const unsigned char*>(bytes)+copy.row.Offset,
        fp.RowPitch,fp.Width,fp.Height,copy.hdr?PixelLayout::LinearHalf:PixelLayout::RGBA);
}

bool readCapture(Capture& image){
    if(!native||(native->shared&&!native->displaySampled))return false;
    try{
        FrameDriver::CaptureCopy copy;
        if(native->shared)submitCapture(*native,copy);
        else{
            // Synchronous conversion finishes before this slot can be reused.
            const auto& slot=native->frames[(native->cursor+2)%3];
            copy.staging=slot.pixels;
            copy.serial=slot.order;
            copy.hdr=native->hdr;
            copy.row=native->colorRow;
        }
        return finishCapture(*native,copy,image);
    }catch(...){return false;}
}
bool beginCapture(){
    if(!native||native->pendingCapture.serial)return false;
    if(native->shared?!native->displaySampled:!native->frames[(native->cursor+2)%3].order)return false;
    try{
        submitCapture(*native,native->pendingCapture);
        return true;
    }catch(...){native->pendingCapture={};return false;}
}
bool endCapture(Capture& image){
    if(!native||!native->pendingCapture.serial)return false;
    auto copy=std::move(native->pendingCapture);
    native->pendingCapture={};
    try{return finishCapture(*native,copy,image);}catch(...){return false;}
}

// Encode normal screenshots for the standalone renderer. GRE's normal
// screenshot event is handled by the viewport after composition.
bool encodeStill(const unsigned* bgra,unsigned w,unsigned h,bool jpeg,void* writer,
    void (*write)(void*,const void*,unsigned)){
    const HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)return false;
    struct Apartment {bool close;~Apartment(){if(close)CoUninitialize();}} scope{SUCCEEDED(init)};
    try{
        ComPtr<IWICImagingFactory> factory;
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
        ComPtr<IStream> stream;
        check(CreateStreamOnHGlobal(nullptr,TRUE,&stream));
        ComPtr<IWICBitmapEncoder> encoder;
        check(factory->CreateEncoder(jpeg?GUID_ContainerFormatJpeg:GUID_ContainerFormatPng,nullptr,&encoder));
        check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
        ComPtr<IWICBitmapFrameEncode> target;
        check(encoder->CreateNewFrame(&target,nullptr));
        check(target->Initialize(nullptr));
        check(target->SetSize(w,h));
        auto format=GUID_WICPixelFormat24bppBGR;
        check(target->SetPixelFormat(&format));
        if(format!=GUID_WICPixelFormat24bppBGR)return false;
        std::vector<BYTE> row(3*w);
        for(unsigned y=0;y<h;y++){
            for(unsigned x=0;x<w;x++)memcpy(&row[3*x],bgra+y*w+x,3);
            check(target->WritePixels(1,3*w,3*w,row.data()));
        }
        check(target->Commit());
        check(encoder->Commit());
        STATSTG info{};
        check(stream->Stat(&info,STATFLAG_NONAME));
        if(info.cbSize.HighPart||!info.cbSize.LowPart)return false;
        check(stream->Seek({},STREAM_SEEK_SET,nullptr));
        BYTE block[16384];
        for(unsigned left=info.cbSize.LowPart;left;){
            ULONG n=0;
            check(stream->Read(block,std::min(left,unsigned(sizeof(block))),&n));
            if(!n)return false;
            write(writer,block,n);
            left-=n;
        }
        return true;
    }catch(...){return false;}
}
}
