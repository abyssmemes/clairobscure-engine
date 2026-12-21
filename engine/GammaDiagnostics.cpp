// Compiled into the engine, without the AXR precompiled header.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <share.h>
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace {
using Microsoft::WRL::ComPtr;
LUID adapterId{};
bool haveAdapter=false;

struct Trace {
    FILE* out = nullptr;
    LARGE_INTEGER frequency{}, start{};
    unsigned rows = 0;
    explicit Trace(const char* path) {
        if (QueryPerformanceFrequency(&frequency) && (out = _fsopen(path, "wb", _SH_DENYWR)) != nullptr)
            fputs("tick,world,objects,frame_us,renderer,paused\n", out);
    }
    ~Trace() { if (out) fclose(out); }
    void begin() { if (out) QueryPerformanceCounter(&start); }
    void finish(unsigned tick, const char* world, unsigned objects, int renderer, bool paused) {
        if (!out) return;
        LARGE_INTEGER end;
        QueryPerformanceCounter(&end);
        auto us = (end.QuadPart - start.QuadPart) * 1000000LL / frequency.QuadPart;
        fprintf(out,"%u,\"",tick);
        for (; *world; ++world) {
            if (*world == '"') fputc('"',out);
            fputc((*world == '\r' || *world == '\n') ? '_' : *world,out);
        }
        fprintf(out,"\",%u,%lld,%d,%d\n",objects,us,renderer,int(paused));
        if ((rows++ % 60) == 0) fflush(out);
    }
};
Trace& frameTrace() {
    static Trace log("gamma-frames.csv");
    return log;
}
}

// Only called on the main thread when -gamma_trace is active.
void GammaBeginFrame() { frameTrace().begin(); }
void GammaEndFrame(unsigned tick, const char* world, unsigned objects, int renderer, bool paused) {
    frameTrace().finish(tick,world,objects,renderer,paused);
}

// Remember the adapter used by the R4 renderer, never a second test device.
// Do not retain any COM references across level teardown or device reset.
extern "C" __declspec(dllexport) void GammaIdentifyGpu(IUnknown* device) {
    ComPtr<ID3D12Device> native;
    ComPtr<ID3D12CommandQueue> queue;
    if(device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&queue))) &&
       SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(&native)))){
        adapterId=native->GetAdapterLuid();
        haveAdapter=true;
        return;
    }
    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC info{};
    haveAdapter=device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dx))) &&
        SUCCEEDED(dx->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&info));
    if(haveAdapter)adapterId=info.AdapterLuid;
}
bool GammaVideoMemory(unsigned long long& used,unsigned long long& budget) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter3> adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if(!haveAdapter || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(adapterId,IID_PPV_ARGS(&adapter))) ||
        FAILED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))return false;
    used=info.CurrentUsage;
    budget=info.Budget;
    return true;
}

namespace GammaNavSession {
bool optimizeProcessHeap(DWORD& error){
    HEAP_OPTIMIZE_RESOURCES_INFORMATION request{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION,0};
    const BOOL ok=HeapSetInformation(GetProcessHeap(),HeapOptimizeResources,&request,sizeof request);
    error=ok?0:GetLastError();
    return !!ok;
}
}
#include "GammaResourceProbe.inl"
// Boot diagnostic, before the splash, game archives and engine console.
// Exercise a real hardware device and verify a GPU readback. No world is loaded.
int GammaProbe() {
    static_assert(sizeof(void*) == 8,"Gamma-Ray needs x64");
    Trace trace("gamma-probe.csv");
    if (!trace.out) return 10;
    GammaResourceProbe::Probe gpu;
    if(!gpu.open())return 11;
    if(const int error=gpu.colors(trace))return error;
    return GammaResourceProbe::test(gpu);
}
