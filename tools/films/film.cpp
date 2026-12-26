// The cutter of our films. Records one window without anything around it and puts films together with captions.
//   film record <process id> <out.mp4> <frames a second> <stop file>    records until the stop file appears
//   film edit <list.txt> <ru|en> <out.mp4>                               lines of the list are split by tabs:
//     size  <width> <height> <frames a second> <megabits>
//     clip  <file> <from> <to> [loudness] [fade in] [fade out]           a part of a film
//     still <file> <seconds> [fade in] [fade out]                        a picture, moves closer slowly
//     card  <seconds> <title ru> <title en> <words ru> <words en>        a title on a dark page
//     say   <at> <seconds> <ru> <en>                                     a caption, time from the start of the part
//     zoom  <at> <seconds> <centre x 0..1> <centre y 0..1> <how much>    looks closer, time from the start of the part
//     even  <decibels> <times at most>                                   makes quiet places louder and loud ones quieter
//   film level <film.mp4> <seconds>                                      loudness of every piece
//   film sheet <film.mp4> <from> <every seconds> <out.jpg>               twelve pictures of a film on one page
//     music <file> <loudness> <from second of the music>                 from the start of the last part to the end or the next music
#define NOMINMAX
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <objidl.h>
#include <algorithm>
using std::min; using std::max;
#include <gdiplus.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"mmdevapi.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"mfplat.lib")
#pragma comment(lib,"mfreadwrite.lib")
#pragma comment(lib,"mfuuid.lib")
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"windowsapp.lib")
using winrt::com_ptr; using winrt::check_hresult;
typedef unsigned int u32; typedef unsigned char u8; typedef long long i64;

static std::wstring wide(const std::string& s){int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,0,0);std::wstring w(n?n-1:0,0);if(n)MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,&w[0],n);return w;}

struct Writer{
    com_ptr<IMFSinkWriter> w;DWORD video=0,audio=0;u32 W=0,H=0,rate=60;bool sound=false;
    void open(const std::wstring& file,u32 width,u32 height,u32 fps,u32 megabits,bool withSound){
        W=width;H=height;rate=fps;sound=withSound;com_ptr<IMFAttributes> a;check_hresult(MFCreateAttributes(a.put(),3));
        a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS,TRUE);a->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING,TRUE);
        check_hresult(MFCreateSinkWriterFromURL(file.c_str(),nullptr,a.get(),w.put()));
        com_ptr<IMFMediaType> o,i;MFCreateMediaType(o.put());o->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);o->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264);o->SetUINT32(MF_MT_AVG_BITRATE,megabits*1000000);
        o->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);o->SetUINT32(MF_MT_MPEG2_PROFILE,eAVEncH264VProfile_High);MFSetAttributeSize(o.get(),MF_MT_FRAME_SIZE,W,H);MFSetAttributeRatio(o.get(),MF_MT_FRAME_RATE,fps,1);MFSetAttributeRatio(o.get(),MF_MT_PIXEL_ASPECT_RATIO,1,1);
        o->SetUINT32(MF_MT_VIDEO_PRIMARIES,MFVideoPrimaries_BT709);o->SetUINT32(MF_MT_TRANSFER_FUNCTION,MFVideoTransFunc_709);o->SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709);o->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235);
        check_hresult(w->AddStream(o.get(),&video));
        MFCreateMediaType(i.put());i->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);i->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12);i->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);i->SetUINT32(MF_MT_DEFAULT_STRIDE,W);
        i->SetUINT32(MF_MT_VIDEO_PRIMARIES,MFVideoPrimaries_BT709);i->SetUINT32(MF_MT_TRANSFER_FUNCTION,MFVideoTransFunc_709);i->SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709);i->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235);
        MFSetAttributeSize(i.get(),MF_MT_FRAME_SIZE,W,H);MFSetAttributeRatio(i.get(),MF_MT_FRAME_RATE,fps,1);MFSetAttributeRatio(i.get(),MF_MT_PIXEL_ASPECT_RATIO,1,1);
        check_hresult(w->SetInputMediaType(video,i.get(),nullptr));
        if(sound){com_ptr<IMFMediaType> ao,ai;MFCreateMediaType(ao.put());ao->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio);ao->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_AAC);ao->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,48000);ao->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2);ao->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16);ao->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,24000);
            check_hresult(w->AddStream(ao.get(),&audio));pcm(ai);check_hresult(w->SetInputMediaType(audio,ai.get(),nullptr));}
        check_hresult(w->BeginWriting());
    }
    static void pcm(com_ptr<IMFMediaType>& t){MFCreateMediaType(t.put());t->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio);t->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM);t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,48000);t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2);t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16);t->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,4);t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,192000);}
    void frame(const u8* bgra,u32 pitch,i64 n);
    void voice(const short* s,u32 samples,i64 at){com_ptr<IMFMediaBuffer> b;check_hresult(MFCreateMemoryBuffer(samples*4,b.put()));u8* p;b->Lock(&p,0,0);memcpy(p,s,samples*4);b->Unlock();b->SetCurrentLength(samples*4);com_ptr<IMFSample> m;MFCreateSample(m.put());m->AddBuffer(b.get());m->SetSampleTime(at*10000000/48000);m->SetSampleDuration((i64)samples*10000000/48000);check_hresult(w->WriteSample(audio,m.get()));}
    void close(){check_hresult(w->Finalize());w=nullptr;}
};
// Rows of a picture shared between threads
template<class F> static void rows(u32 n,F f){static const u32 T=8;std::vector<std::thread> t;for(u32 k=1;k<T;k++)t.emplace_back([=]{f(n*k/T,n*(k+1)/T);});f(0,n/T);for(auto& e:t)e.join();}
void Writer::frame(const u8* src,u32 pitch,i64 n){
    com_ptr<IMFMediaBuffer> b;u32 size=W*H*3/2;check_hresult(MFCreateMemoryBuffer(size,b.put()));u8* d;b->Lock(&d,0,0);u8* uv=d+W*H;
    rows(H/2,[=](u32 a,u32 z){for(u32 j=a;j<z;j++){const u8 *p=src+j*2*(size_t)pitch,*q=p+pitch;u8 *y0=d+j*2*W,*y1=y0+W,*c=uv+j*W;
        for(u32 i=0;i<W;i+=2,p+=8,q+=8){auto Y=[](const u8* e){return u8((47*e[2]+157*e[1]+16*e[0]+4224)>>8);};y0[i]=Y(p);y0[i+1]=Y(p+4);y1[i]=Y(q);y1[i+1]=Y(q+4);
            int B=p[0]+p[4]+q[0]+q[4],G=p[1]+p[5]+q[1]+q[5],R=p[2]+p[6]+q[2]+q[6];c[i]=u8((-26*R-87*G+113*B+131584)>>10);c[i+1]=u8((112*R-102*G-10*B+131584)>>10);}}});
    b->Unlock();b->SetCurrentLength(size);com_ptr<IMFSample> m;MFCreateSample(m.put());m->AddBuffer(b.get());m->SetSampleTime(n*10000000/rate);m->SetSampleDuration(10000000/rate);check_hresult(w->WriteSample(video,m.get()));
}

// --- one window
static HWND found;static BOOL CALLBACK look(HWND h,LPARAM pid){DWORD p=0;GetWindowThreadProcessId(h,&p);RECT r,b;if(p==(DWORD)pid&&IsWindowVisible(h)&&GetWindowRect(h,&r)&&(!found||(GetWindowRect(found,&b),(r.right-r.left)*(r.bottom-r.top)>(b.right-b.left)*(b.bottom-b.top))))found=h;return TRUE;}
// The game inside the editor is a window of its own that belongs to the window of the editor
static HWND inside;static BOOL CALLBACK owned(HWND h,LPARAM pid){DWORD p=0;GetWindowThreadProcessId(h,&p);RECT r;if(p!=(DWORD)pid&&GetWindow(h,GW_OWNER)==found&&IsWindowVisible(h)&&GetWindowRect(h,&r)&&r.right-r.left>300&&r.bottom-r.top>200){inside=h;return FALSE;}return TRUE;}
namespace Capture=winrt::Windows::Graphics::Capture;
struct Shot{ // the pictures of one window
    HWND window=nullptr;Capture::GraphicsCaptureItem item{nullptr};Capture::Direct3D11CaptureFramePool pool{nullptr};Capture::GraphicsCaptureSession session{nullptr};com_ptr<ID3D11Texture2D> copy;u32 W=0,H=0;std::vector<u8> pic;bool any=false;
    bool open(HWND h,ID3D11Device* dev,const winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice& device){window=h;auto interop=winrt::get_activation_factory<Capture::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        if(FAILED(interop->CreateForWindow(h,winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(),winrt::put_abi(item))))return false;
        auto size=item.Size();W=size.Width&~1;H=size.Height&~1;if(!W||!H)return false;pool=Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(device,winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,3,size);session=pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);try{session.IsBorderRequired(false);}catch(...){}session.StartCapture();
        D3D11_TEXTURE2D_DESC d={W,H,1,1,DXGI_FORMAT_B8G8R8A8_UNORM,{1,0},D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0};pic.assign(W*(size_t)H*4,0);return SUCCEEDED(dev->CreateTexture2D(&d,nullptr,copy.put()));}
    bool take(ID3D11DeviceContext* ctx){Capture::Direct3D11CaptureFrame last{nullptr};while(auto fr=pool.TryGetNextFrame())last=fr;if(!last)return false;
        auto acc=last.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();com_ptr<ID3D11Texture2D> t;acc->GetInterface(IID_PPV_ARGS(t.put()));D3D11_TEXTURE2D_DESC g;t->GetDesc(&g);D3D11_BOX box={0,0,0,min(W,g.Width),min(H,g.Height),1};
        ctx->CopySubresourceRegion(copy.get(),0,0,0,0,t.get(),0,&box);D3D11_MAPPED_SUBRESOURCE m;if(FAILED(ctx->Map(copy.get(),0,D3D11_MAP_READ,0,&m)))return false;for(u32 y=0;y<H;y++)memcpy(&pic[y*(size_t)W*4],(u8*)m.pData+y*m.RowPitch,W*4);ctx->Unmap(copy.get(),0);any=true;return true;}
    void close(){if(session)session.Close();if(pool)pool.Close();session=nullptr;pool=nullptr;item=nullptr;copy=nullptr;any=false;window=nullptr;}
};
// The sound of one program and of all it has started, nobody else is heard
struct Ear:winrt::implements<Ear,IActivateAudioInterfaceCompletionHandler>{HANDLE done=CreateEventW(0,0,0,0);HRESULT __stdcall ActivateCompleted(IActivateAudioInterfaceAsyncOperation*)noexcept override{SetEvent(done);return S_OK;}};
struct Hears{
    com_ptr<IAudioClient> client;com_ptr<IAudioCaptureClient> take;i64 written=0;
    bool open(DWORD pid){AUDIOCLIENT_ACTIVATION_PARAMS a={};a.ActivationType=AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;a.ProcessLoopbackParams.TargetProcessId=pid;a.ProcessLoopbackParams.ProcessLoopbackMode=PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT v={};v.vt=VT_BLOB;v.blob.cbSize=sizeof(a);v.blob.pBlobData=(BYTE*)&a;auto ear=winrt::make_self<Ear>();com_ptr<IActivateAudioInterfaceAsyncOperation> op;
        if(FAILED(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,__uuidof(IAudioClient),&v,ear.get(),op.put()))||WaitForSingleObject(ear->done,3000))return false;
        HRESULT hr=E_FAIL;com_ptr<::IUnknown> u;if(FAILED(op->GetActivateResult(&hr,u.put()))||FAILED(hr)||!u)return false;client=u.as<IAudioClient>();
        WAVEFORMATEX w={WAVE_FORMAT_PCM,2,48000,192000,4,16,0};return SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,2000000,0,&w,nullptr))&&SUCCEEDED(client->GetService(IID_PPV_ARGS(take.put())))&&SUCCEEDED(client->Start());}
    void write(Writer& w,i64 due){static const short nothing[9600*2]={};UINT32 n=0;if(take)while(SUCCEEDED(take->GetNextPacketSize(&n))&&n){BYTE* p;DWORD fl;if(FAILED(take->GetBuffer(&p,&n,&fl,0,0)))break;
            if(written<due+9600){std::vector<short> q((short*)p,(short*)p+n*2);if(fl&AUDCLNT_BUFFERFLAGS_SILENT)std::fill(q.begin(),q.end(),0);w.voice(q.data(),n,written);written+=n;}take->ReleaseBuffer(n);}
        while(written<due-9600){w.voice(nothing,4800,written);written+=4800;}} // a silent program sends nothing
    void close(){if(client)client->Stop();}
};
static int record(DWORD pid,const std::wstring& out,u32 fps,const std::wstring& stop){
    EnumWindows(look,pid);if(!found){puts("no window");return 1;}
    com_ptr<ID3D11Device> dev;com_ptr<ID3D11DeviceContext> ctx;check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,dev.put(),nullptr,ctx.put()));
    winrt::com_ptr<::IInspectable> insp;check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dev.as<IDXGIDevice>().get(),insp.put()));auto device=insp.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
    Shot main,game;if(!main.open(found,dev.get(),device)){puts("no window");return 1;}u32 W=main.W,H=main.H;
    Hears ear;if(!ear.open(pid))puts("no sound");Writer w;w.open(out,W,H,fps,40,true);std::vector<u8> page;i64 n=0,fresh=0;auto t0=GetTickCount64(),looked=t0-1000;LARGE_INTEGER f,a,b;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&a);
    printf("records %u x %u\n",W,H);fflush(stdout);timeBeginPeriod(1);
    auto frame=[](HWND h){RECT r;if(FAILED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))))GetWindowRect(h,&r);return r;};
    for(;;){bool now=main.take(ctx.get());
        if(game.window&&(!IsWindow(game.window)||!IsWindowVisible(game.window)))game.close(),now=true;
        if(GetTickCount64()-looked>200){looked=GetTickCount64();inside=nullptr;EnumWindows(owned,pid);if(inside!=game.window){game.close();if(inside&&!game.open(inside,dev.get(),device))game.close();}
            else if(inside){auto s=game.item.Size();if((u32)(s.Width&~1)!=game.W||(u32)(s.Height&~1)!=game.H){game.close();if(!game.open(inside,dev.get(),device))game.close();}}}
        if(game.window&&game.take(ctx.get()))now=true;
        if(!main.any){if(GetTickCount64()-t0>5000){puts("no picture");return 1;}Sleep(5);QueryPerformanceCounter(&a);continue;}
        if(now){fresh++;page=main.pic;if(game.any){RECT h=frame(found),g=frame(game.window);int ox=g.left-h.left,oy=g.top-h.top;
            for(u32 y=0;y<game.H;y++){int Y=int(y)+oy;if(Y<0||Y>=int(H))continue;const u32* q=(u32*)&game.pic[y*(size_t)game.W*4];u32* p=(u32*)&page[Y*(size_t)W*4];for(u32 x=0;x<game.W;x++){int X=int(x)+ox;if(X>=0&&X<int(W)&&q[x]>>24)p[X]=q[x];}}}}
        QueryPerformanceCounter(&b);i64 due=(b.QuadPart-a.QuadPart)*fps/f.QuadPart;while(n<=due)w.frame(page.data(),W*4,n++);ear.write(w,n*48000/fps);
        if(!IsWindow(found)||GetFileAttributesW(stop.c_str())!=INVALID_FILE_ATTRIBUTES)break;
        QueryPerformanceCounter(&b);double wait=double(n)/fps-double(b.QuadPart-a.QuadPart)/f.QuadPart;if(wait>.001)Sleep(DWORD(wait*1000));}
    ear.close();main.close();game.close();w.close();DeleteFileW(stop.c_str());printf("frames %lld, new ones %lld\n",n,fresh);return 0;
}

// --- films together
struct Say{double at,len;std::wstring text;Gdiplus::Bitmap* pic=nullptr;};struct Zoom{double at,len,x,y,k;};
struct Part{int kind;std::wstring file,title,words;double from=0,len=0,gain=1,in=0,out=0,start=0;std::vector<Say> says;std::vector<Zoom> zooms;};
struct Music{std::wstring file;double gain,from,at;};

struct Reader{ // pictures or sound of a file, one after another
    com_ptr<IMFSourceReader> r;u32 W=0,H=0;LONG stride=0;std::vector<u8> pic;double time=-1;com_ptr<IMFSample> next;double nextTime=-1;bool end=false;
    bool open(const std::wstring& f,bool video){com_ptr<IMFAttributes> a;MFCreateAttributes(a.put(),2);a->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING,TRUE);if(FAILED(MFCreateSourceReaderFromURL(f.c_str(),a.get(),r.put())))return false;
        r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS,FALSE);DWORD s=(DWORD)(video?MF_SOURCE_READER_FIRST_VIDEO_STREAM:MF_SOURCE_READER_FIRST_AUDIO_STREAM);if(FAILED(r->SetStreamSelection(s,TRUE)))return false;com_ptr<IMFMediaType> t;
        if(video){MFCreateMediaType(t.put());t->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);t->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32);}else Writer::pcm(t);if(FAILED(r->SetCurrentMediaType(s,nullptr,t.get())))return false;
        if(video){com_ptr<IMFMediaType> c;r->GetCurrentMediaType(s,c.put());MFGetAttributeSize(c.get(),MF_MT_FRAME_SIZE,&W,&H);UINT32 st=0;stride=SUCCEEDED(c->GetUINT32(MF_MT_DEFAULT_STRIDE,&st))?(LONG)st:(LONG)W*4;pic.assign(W*(size_t)H*4,0);}return true;}
    void seek(double t){PROPVARIANT v;PropVariantInit(&v);v.vt=VT_I8;v.hVal.QuadPart=i64(t*1e7);r->SetCurrentPosition(GUID_NULL,v);}
    void take(){DWORD fl=0;LONGLONG ts=0;next=nullptr;while(!next&&!end){DWORD k;if(FAILED(r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,&k,&fl,&ts,next.put()))||(fl&MF_SOURCE_READERF_ENDOFSTREAM))end=true;}nextTime=ts/1e7;}
    void show(double t){if(!next&&!end)take();com_ptr<IMFSample> s;while(next&&nextTime<=t+.002){s=next;take();}if(!s)return;com_ptr<IMFMediaBuffer> b;s->ConvertToContiguousBuffer(b.put());u8* p;DWORD n;b->Lock(&p,0,&n);LONG a=abs(stride);u8* q=stride<0?p+(size_t)a*(H-1):p;for(u32 y=0;y<H;y++)memcpy(&pic[y*(size_t)W*4],q+(ptrdiff_t)stride*y,W*4);b->Unlock();}
};
static std::vector<short> sound(const std::wstring& f,double from,double len){std::vector<short> o;Reader r;if(!r.open(f,false))return o;if(from>0)r.seek(from);size_t want=size_t(len*48000)*2;bool first=true;while(o.size()<want){DWORD k,fl=0;LONGLONG ts=0;com_ptr<IMFSample> s;if(FAILED(r.r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM,0,&k,&fl,&ts,s.put()))||(fl&MF_SOURCE_READERF_ENDOFSTREAM))break;if(!s)continue;com_ptr<IMFMediaBuffer> b;s->ConvertToContiguousBuffer(b.put());u8* p;DWORD n;b->Lock(&p,0,&n);const short* q=(short*)p;size_t c=n/2,skip=0;if(first){double d=from-ts/1e7;if(d>0)skip=size_t(d*48000)*2;else o.resize(size_t(-d*48000)*2);}if(skip<c){o.insert(o.end(),q+skip,q+c);first=false;}b->Unlock();}if(o.size()>want)o.resize(want);return o;}

static double ease(double t){t=max(0.,min(1.,t));return t*t*(3-2*t);}
static void words(Gdiplus::Graphics& g,const std::wstring& s,float size,int style,float x,float y,float w,float h,Gdiplus::Color c,const wchar_t* font=L"Segoe UI Semibold"){using namespace Gdiplus;FontFamily ff(font);FontFamily fb(L"Segoe UI");Font f(ff.IsAvailable()?&ff:&fb,size,style,UnitPixel);StringFormat sf;sf.SetAlignment(StringAlignmentCenter);sf.SetLineAlignment(StringAlignmentCenter);SolidBrush b(c);g.DrawString(s.c_str(),-1,&f,RectF(x,y,w,h),&sf,&b);}
static Gdiplus::Bitmap* caption(const std::wstring& s,u32 W,u32 H){using namespace Gdiplus;float k=H/1440.f,size=44*k;Bitmap probe(8,8,PixelFormat32bppPARGB);Graphics pg(&probe);pg.SetTextRenderingHint(TextRenderingHintAntiAlias);Font f(L"Segoe UI Semibold",size,FontStyleRegular,UnitPixel);RectF box;StringFormat sf;sf.SetAlignment(StringAlignmentCenter);pg.MeasureString(s.c_str(),-1,&f,RectF(0,0,W*.8f,H*.4f),&sf,&box);
    int w=int(box.Width+72*k),h=int(box.Height+36*k);auto* b=new Bitmap(w,h,PixelFormat32bppPARGB);Graphics g(b);g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetTextRenderingHint(TextRenderingHintAntiAlias);g.Clear(Color(0,0,0,0));float r=20*k;GraphicsPath p;p.AddArc(0.f,0.f,r*2,r*2,180,90);p.AddArc(w-r*2-1,0.f,r*2,r*2,270,90);p.AddArc(w-r*2-1,h-r*2-1,r*2,r*2,0,90);p.AddArc(0.f,h-r*2-1,r*2,r*2,90,90);p.CloseFigure();SolidBrush back(Color(190,16,17,20));g.FillPath(&back,&p);words(g,s,size,0,0,0,(float)w,(float)h,Color(255,240,240,238));return b;}
static void put(std::vector<u8>& d,u32 W,u32 H,Gdiplus::Bitmap* b,int x,int y,double a){using namespace Gdiplus;Rect r(0,0,b->GetWidth(),b->GetHeight());BitmapData m;b->LockBits(&r,ImageLockModeRead,PixelFormat32bppPARGB,&m);u32 A=u32(a*256);for(int j=0;j<r.Height;j++){if(y+j<0||y+j>=(int)H)continue;const u8* s=(u8*)m.Scan0+j*m.Stride;for(int i=0;i<r.Width;i++,s+=4){if(x+i<0||x+i>=(int)W||!s[3])continue;u8* q=&d[((y+j)*(size_t)W+x+i)*4];u32 inv=256-(s[3]*A>>8)*256/255;for(int c=0;c<3;c++)q[c]=u8(min(255u,(s[c]*A>>8)+(q[c]*inv>>8)));}}b->UnlockBits(&m);}
// The part (x,y,k) of a picture on the whole page, smooth
static void draw(std::vector<u8>& d,u32 W,u32 H,const u8* s,u32 w,u32 h,double cx,double cy,double k){double fit=min(double(W)/w,double(H)/h)*k;
    if(k==1&&w==W&&h==H){memcpy(d.data(),s,d.size());return;}double vw=W/fit,vh=H/fit,x0=vw>=w?(w-vw)/2:max(0.,min(w-vw,cx*w-vw/2)),y0=vh>=h?(h-vh)/2:max(0.,min(h-vh,cy*h-vh/2));u8* o=d.data();
    rows(H,[=](u32 a,u32 z){for(u32 y=a;y<z;y++){double fy=y0+(y+.5)/fit-.5;int Y=(int)floor(fy);u32 v=u32((fy-Y)*256);u8* q=o+y*(size_t)W*4;for(u32 x=0;x<W;x++,q+=4){double fx=x0+(x+.5)/fit-.5;int X=(int)floor(fx);u32 u=u32((fx-X)*256);if(fx<-.51||fy<-.51||fx>w-.49||fy>h-.49){q[0]=20;q[1]=17;q[2]=16;continue;}int X0=max(0,X),X1=min((int)w-1,X+1),Y0=max(0,Y),Y1=min((int)h-1,Y+1);const u8 *A=s+(Y0*(size_t)w+X0)*4,*B=s+(Y0*(size_t)w+X1)*4,*C=s+(Y1*(size_t)w+X0)*4,*D=s+(Y1*(size_t)w+X1)*4;for(int c=0;c<3;c++)q[c]=u8(((A[c]*(256-u)+B[c]*u)*(256-v)+(C[c]*(256-u)+D[c]*u)*v)>>16);}}});}
static int edit(const std::wstring& list,bool ru,const std::wstring& out){
    std::ifstream f(list,std::ios::binary);std::string line;std::vector<Part> P;std::vector<Music> M;u32 W=2560,H=1440,fps=60,mb=30;double T=0,even=0,most=1;
    while(std::getline(f,line)){if(!line.empty()&&line.back()=='\r')line.pop_back();if(line.empty()||line[0]=='#')continue;std::vector<std::string> v;std::stringstream ss(line);std::string c;while(std::getline(ss,c,'\t'))v.push_back(c);auto n=[&](size_t i,double e=0){return i<v.size()&&!v[i].empty()?atof(v[i].c_str()):e;};auto t=[&](size_t i){return wide(v.size()>i+1?v[ru?i:i+1]:v.size()>i?v[i]:"");};
        if(v[0]=="size"){W=u32(n(1));H=u32(n(2));fps=u32(n(3));mb=u32(n(4));continue;}
        if(v[0]=="even"){even=pow(10,n(1,-20)/20)*32768;most=n(2,6);continue;}
        if(v[0]=="clip"||v[0]=="still"||v[0]=="card"){Part p;p.start=T;if(v[0]=="clip"){p.kind=0;p.file=wide(v[1]);p.from=n(2);p.len=n(3)-n(2);p.gain=n(4,1);p.in=n(5);p.out=n(6);}else if(v[0]=="still"){p.kind=1;p.file=wide(v[1]);p.len=n(2);p.in=n(3);p.out=n(4);}else{p.kind=2;p.len=n(1);p.title=t(2);p.words=t(4);p.in=p.out=.6;}T+=p.len;P.push_back(p);continue;}
        if(P.empty()){printf("a part must come before: %s\n",line.c_str());return 1;}Part& p=P.back();
        if(v[0]=="say")p.says.push_back({n(1),n(2),t(3)});else if(v[0]=="zoom")p.zooms.push_back({n(1),n(2),n(3,.5),n(4,.5),n(5,1.5)});else if(v[0]=="music")M.push_back({wide(v[1]),n(2,1),n(3),p.start});else{printf("unknown line: %s\n",line.c_str());return 1;}}
    size_t N=size_t(T*48000);std::vector<float> mix(N*2,0.f);
    auto add=[&](const std::vector<short>& s,double at,double len,double gain,double in,double out){size_t o=size_t(at*48000)*2,c=min(s.size(),size_t(len*48000)*2);for(size_t i=0;i<c&&o+i<mix.size();i++){double t=i/2/48000.,g=gain;if(in>0)g*=min(1.,t/in);if(out>0)g*=max(0.,min(1.,(len-t)/out));mix[o+i]+=float(s[i]*g);}};
    for(auto& p:P)if(p.kind==0&&p.gain>0)add(sound(p.file,p.from,p.len),p.start,p.len,p.gain,max(.15,p.in),max(.15,p.out));
    for(size_t i=0;i<M.size();i++){double e=i+1<M.size()?M[i+1].at+1.5:T,len=min(e,T)-M[i].at;auto s=sound(M[i].file,M[i].from,len);add(s,M[i].at,min(len,s.size()/96000.),M[i].gain,1.5,3);if(s.empty())wprintf(L"no music %s\n",M[i].file.c_str());}
    if(even>0){ // quiet places come closer to the loud ones: the loudness around every quarter of a second, about four seconds wide
        size_t q=12000,c=N/q+1;std::vector<double> e(c,0.),g(c,1.);for(size_t i=0;i<mix.size();i++)e[i/2/q]+=double(mix[i])*mix[i];
        for(size_t i=0;i<c;i++){double a=0,b=0;for(int d=-8;d<=8;d++)if(i+d<c){double k=1-abs(d)/9.;a+=e[i+d]*k;b+=q*2*k;}double r=sqrt(a/b);g[i]=r<20?1:max(.5,min(most,even/r));}
        for(size_t i=0;i<N;i++){double x=max(0.,double(i)/q-.5);size_t j=min(size_t(x),c-1),n=min(j+1,c-1);float k=float(g[j]+(g[n]-g[j])*(x-j));mix[i*2]*=k;mix[i*2+1]*=k;}}
    std::vector<short> voice(N*2);for(size_t i=0;i<mix.size();i++){float x=mix[i]/32768.f;x=fabs(x)>.8f?(x<0?-1:1)*(.8f+.2f*tanh((fabs(x)-.8f)/.2f)):x;voice[i]=short(x*32767);}
    Writer w;w.open(out,W,H,fps,mb,true);std::vector<u8> page(W*(size_t)H*4);i64 total=i64(T*fps),heard=0;size_t cur=(size_t)-1;Reader rd;std::vector<u8> still;u32 sw=0,sh=0;auto t0=GetTickCount64();
    for(i64 i=0;i<total;i++){double t=double(i)/fps;size_t k=0;while(k+1<P.size()&&t>=P[k+1].start-1e-9)k++;Part& p=P[k];double s=t-p.start;
        if(k!=cur){cur=k;rd=Reader();still.clear();if(p.kind==0){if(!rd.open(p.file,true)){wprintf(L"no film %s\n",p.file.c_str());return 1;}if(p.from>0)rd.seek(p.from);}
            if(p.kind==1){Gdiplus::Bitmap b(p.file.c_str());sw=b.GetWidth();sh=b.GetHeight();if(!sw){wprintf(L"no picture %s\n",p.file.c_str());return 1;}still.resize(sw*(size_t)sh*4);Gdiplus::Rect r(0,0,sw,sh);Gdiplus::BitmapData m={sw,sh,INT(sw*4),PixelFormat32bppRGB,still.data(),0};b.LockBits(&r,Gdiplus::ImageLockModeRead|Gdiplus::ImageLockModeUserInputBuf,PixelFormat32bppRGB,&m);b.UnlockBits(&m);}
            if(p.kind==2){Gdiplus::Bitmap b(W,H,PixelFormat32bppRGB);Gdiplus::Graphics g(&b);g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);g.Clear(Gdiplus::Color(255,16,17,20));float q=H/1440.f;words(g,p.title,104*q,0,W*.06f,H*.30f,W*.88f,H*.22f,Gdiplus::Color(255,238,238,234));words(g,p.words,46*q,0,W*.12f,H*.52f,W*.76f,H*.2f,Gdiplus::Color(255,150,153,160),L"Segoe UI");still.resize(W*(size_t)H*4);sw=W;sh=H;Gdiplus::Rect r(0,0,W,H);Gdiplus::BitmapData m={W,H,INT(W*4),PixelFormat32bppRGB,still.data(),0};b.LockBits(&r,Gdiplus::ImageLockModeRead|Gdiplus::ImageLockModeUserInputBuf,PixelFormat32bppRGB,&m);b.UnlockBits(&m);}}
        double zx=.5,zy=.5,z=1;for(auto& e:p.zooms){double d=.9,a=ease((s-e.at)/d)*ease((e.at+e.len-s)/d);if(a>0){zx=e.x;zy=e.y;z=1+(e.k-1)*a;}}
        if(p.kind==0){rd.show(p.from+s);draw(page,W,H,rd.pic.data(),rd.W,rd.H,zx,zy,z);}else draw(page,W,H,still.data(),sw,sh,zx,zy,p.kind==1?z*(1+.03*s/p.len):1);
        double fade=1;if(p.in>0)fade=min(fade,s/p.in);if(p.out>0)fade=min(fade,(p.len-s)/p.out);if(fade<1){u32 a=u32(max(0.,fade)*256);u8* q=page.data();u32 row=W*4;rows(H,[=](u32 b,u32 e){for(size_t j=b*(size_t)row;j<e*(size_t)row;j++)q[j]=u8(q[j]*a>>8);});}
        for(auto& e:p.says)if(s>=e.at&&s<e.at+e.len){if(!e.pic)e.pic=caption(e.text,W,H);double a=min(1.,min((s-e.at)/.35,(e.at+e.len-s)/.35));put(page,W,H,e.pic,(int(W)-int(e.pic->GetWidth()))/2,int(H*.93)-int(e.pic->GetHeight()),max(0.,a));}
        w.frame(page.data(),W*4,i);i64 to=min<i64>(N,i64((i+1)*48000.0/fps));if(to>heard){w.voice(&voice[heard*2],u32(to-heard),heard);heard=to;}
        if(i%600==599){printf("%lld of %lld s, %.0f frames a second\n",(i+1)/fps,total/fps,(i+1)*1000./(GetTickCount64()-t0));fflush(stdout);}}
    w.close();printf("done %.1f s\n",T);return 0;
}
static int sheet(const std::wstring& in,double from,double every,const std::wstring& out){Reader r;if(!r.open(in,true)){puts("no film");return 1;}const u32 w=640,h=360;Gdiplus::Bitmap b(w*3,h*4,PixelFormat32bppRGB);Gdiplus::Graphics g(&b);std::vector<u8> d(w*h*4);
    for(int i=0;i<12;i++){double t=from+every*i;r.seek(max(0.,t-.02));r.next=nullptr;r.show(t);if(r.end)break;draw(d,w,h,r.pic.data(),r.W,r.H,.5,.5,1);Gdiplus::Bitmap p(w,h,w*4,PixelFormat32bppRGB,d.data());g.DrawImage(&p,INT(i%3*w),INT(i/3*h),w,h);wchar_t n[32];swprintf(n,32,L"%.1f",t);words(g,n,26,0,i%3*w+4.f,i/3*h+4.f,90,34,Gdiplus::Color(255,255,230,0));}
    CLSID c;CLSIDFromString(L"{557CF401-1A04-11D3-9A73-0000F81EF32E}",&c);return b.Save(out.c_str(),&c)==Gdiplus::Ok?0:1;}
static int one(const std::wstring& in,double at,const std::wstring& out){Reader r;if(!r.open(in,true)){puts("no film");return 1;}r.seek(max(0.,at-.02));r.next=nullptr;r.show(at);if(r.pic.empty())return 1;
    Gdiplus::Bitmap p(r.W,r.H,r.W*4,PixelFormat32bppRGB,r.pic.data());CLSID c;CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&c);return p.Save(out.c_str(),&c)==Gdiplus::Ok?0:1;}
#pragma comment(lib,"winmm.lib")
#pragma comment(lib,"dwmapi.lib")
// How loud a film is: decibels of every piece of so many seconds
static int level(const std::wstring& f,double step){auto s=sound(f,0,36000);if(s.empty()){puts("no sound");return 1;}size_t n=size_t(step*48000)*2;double all=0;for(size_t i=0;i<s.size();i+=n){double e=0;size_t m=min(n,s.size()-i);for(size_t j=0;j<m;j++)e+=double(s[i+j])*s[i+j];all+=e;printf("%.0f ",10*log10(e/m/1073741824.+1e-10));}printf("\nall %.1f dB\n",10*log10(all/s.size()/1073741824.+1e-10));return 0;}
int wmain(int n,wchar_t** v){SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);winrt::init_apartment();MFStartup(MF_VERSION);ULONG_PTR g;Gdiplus::GdiplusStartupInput gi;Gdiplus::GdiplusStartup(&g,&gi,0);int r=2;
    try{if(n==6&&!wcscmp(v[1],L"record"))r=record(_wtoi(v[2]),v[3],_wtoi(v[4]),v[5]);else if(n==5&&!wcscmp(v[1],L"edit"))r=edit(v[2],!wcscmp(v[3],L"ru"),v[4]);else if(n==6&&!wcscmp(v[1],L"sheet"))r=sheet(v[2],_wtof(v[3]),_wtof(v[4]),v[5]);else if(n==5&&!wcscmp(v[1],L"frame"))r=one(v[2],_wtof(v[3]),v[4]);else if(n==4&&!wcscmp(v[1],L"level"))r=level(v[2],_wtof(v[3]));else puts("film record|edit|sheet|frame|level, see film.cpp");}
    catch(const winrt::hresult_error& e){wprintf(L"error %08X %s\n",(u32)e.code(),e.message().c_str());r=1;}fflush(stdout);TerminateProcess(GetCurrentProcess(),r);}
