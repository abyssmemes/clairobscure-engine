#include "GammaBudget.h"
#include <cstdlib>
#include <memory>
#include <vector>

// Boot-only fixture. Budgets cover the upload payload and immutable GPU
// buffer, excluding the readback instrument and driver bookkeeping.
namespace GammaResourceProbe {
using namespace GammaMemory;
constexpr unsigned size=64*1024;
struct Heap {
    static void* get(std::size_t bytes){return std::malloc(bytes);}
    static void drop(void* p){std::free(p);}
};
// Only the isolated startup probe waits on the GPU. The game queue is never
// borrowed for diagnostics. One allocator is reused after its fence completes.
struct Probe {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 serial=0;
    bool open(){
        D3D12_COMMAND_QUEUE_DESC desc{};
        const auto type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        desc.Type=type;
        return SUCCEEDED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))) &&
            SUCCEEDED(device->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue))) &&
            SUCCEEDED(device->CreateCommandAllocator(type,IID_PPV_ARGS(&allocator))) &&
            SUCCEEDED(device->CreateCommandList(0,type,allocator.Get(),nullptr,IID_PPV_ARGS(&list))) &&
            SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    }
    bool submit(){
        if(FAILED(list->Close()))return false;
        ID3D12CommandList* commands[]={list.Get()};
        queue->ExecuteCommandLists(1,commands);
        if(FAILED(queue->Signal(fence.Get(),++serial)) ||
           FAILED(fence->SetEventOnCompletion(serial,nullptr)) ||
           fence->GetCompletedValue()!=serial)return false;
        return SUCCEEDED(allocator->Reset())&&SUCCEEDED(list->Reset(allocator.Get(),nullptr));
    }
    bool allocate(D3D12_HEAP_TYPE heap,const D3D12_RESOURCE_DESC& desc,D3D12_RESOURCE_STATES state,
                  ComPtr<ID3D12Resource>& out){
        D3D12_HEAP_PROPERTIES props{};
        props.Type=heap;
        props.CreationNodeMask=props.VisibleNodeMask=1;
        return SUCCEEDED(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&out)));
    }
    bool buffer(D3D12_HEAP_TYPE heap,UINT64 bytes,ComPtr<ID3D12Resource>& out){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=bytes;
        d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return allocate(heap,d,heap==D3D12_HEAP_TYPE_UPLOAD?D3D12_RESOURCE_STATE_GENERIC_READ:D3D12_RESOURCE_STATE_COPY_DEST,out);
    }
    void transition(ID3D12Resource* resource,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        list->ResourceBarrier(1,&barrier);
    }
    int colors(Trace& trace){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=d.Height=16;
        d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> target,readback;
        if(!allocate(D3D12_HEAP_TYPE_DEFAULT,d,D3D12_RESOURCE_STATE_RENDER_TARGET,target))return 12;
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors=1;
        ComPtr<ID3D12DescriptorHeap> views;
        if(FAILED(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&views))))return 13;
        auto rtv=views->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(target.Get(),nullptr,rtv);
        D3D12_TEXTURE_COPY_LOCATION dest{},source{};
        dest.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        UINT64 bytes=0;
        device->GetCopyableFootprints(&d,0,1,0,&dest.PlacedFootprint,nullptr,nullptr,&bytes);
        if(!buffer(D3D12_HEAP_TYPE_READBACK,bytes,readback))return 14;
        dest.pResource=readback.Get();
        source.pResource=target.Get();
        source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        for(unsigned i=0;i<3;++i){
            trace.begin();
            const float rgba[]={float(i==0),float(i==1),float(i==2),1.f};
            list->ClearRenderTargetView(rtv,rgba,0,nullptr);
            transition(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->CopyTextureRegion(&dest,0,0,0,&source,nullptr);
            transition(target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            if(!submit())return 15;
            void* data=nullptr;
            D3D12_RANGE range{0,bytes},none{};
            if(FAILED(readback->Map(0,&range,&data)))return 15;
            bool ok=true;
            for(unsigned y=0;y<d.Height;++y){
                auto row=static_cast<const unsigned char*>(data)+y*dest.PlacedFootprint.Footprint.RowPitch;
                for(unsigned x=0;x<d.Width*4;++x)ok &= row[x]==(x%4==i||x%4==3?255:0);
            }
            readback->Unmap(0,&none);
            if(!ok)return 16;
            trace.finish(i+1,"dx12-probe",0,0,false);
        }
        return ferror(trace.out)||fflush(trace.out)?17:0;
    }
};
struct Version {
    Owner owner;
    ComPtr<ID3D12Resource> data;
    explicit Version(Ledger& ledger,unsigned id):owner(ledger,id){}
    ~Version(){
        if(data){
            data.Reset();
            if(!owner.release({0,size}))std::terminate();
        }
    }
};
using Handle=std::shared_ptr<Version>;
static bool replace(Probe& gpu,Ledger& ledger,Handle& current,unsigned id,bool cancel=false){
    auto next=std::make_shared<Version>(ledger,id);
    if(!next->owner.ensure({size,size}))return false;
    std::vector<unsigned char,Allocator<unsigned char,Heap>> payload(size,static_cast<unsigned char>(id),
        Allocator<unsigned char,Heap>(next->owner));
    if(cancel)return false;
    ComPtr<ID3D12Resource> upload,buffer;
    if(!gpu.buffer(D3D12_HEAP_TYPE_UPLOAD,size,upload)||!gpu.buffer(D3D12_HEAP_TYPE_DEFAULT,size,buffer))return false;
    void* data=nullptr;
    D3D12_RANGE none{};
    if(FAILED(upload->Map(0,&none,&data)))return false;
    memcpy(data,payload.data(),size);
    upload->Unmap(0,nullptr);
    gpu.list->CopyResource(buffer.Get(),upload.Get());
    gpu.transition(buffer.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    if(!gpu.submit()||!next->owner.commit({0,size}))return false;
    next->data=std::move(buffer);
    current=std::move(next);
    return true;
}
static bool verify(Probe& gpu,const Handle& item,unsigned id){
    if(!item||item->owner.id!=id)return false;
    ComPtr<ID3D12Resource> copy;
    if(!gpu.buffer(D3D12_HEAP_TYPE_READBACK,size,copy))return false;
    gpu.list->CopyResource(copy.Get(),item->data.Get());
    if(!gpu.submit())return false;
    D3D12_RANGE read{0,size},none{};
    void* data=nullptr;
    if(FAILED(copy->Map(0,&read,&data)))return false;
    const auto* bytes=static_cast<const unsigned char*>(data);
    bool valid=true;
    for(unsigned i=0;i<size;++i)if(bytes[i]!=id){valid=false;break;}
    copy->Unmap(0,&none);
    return valid;
}
static int test(Probe& gpu){
    Ledger ledger({size,2*size});
    Handle current;
    if(!replace(gpu,ledger,current,1))return 21;
    Handle reader=current;
    ledger.resize({size-1,2*size});
    if(replace(gpu,ledger,current,2)||current!=reader)return 22;
    ledger.resize({size,2*size-1});
    if(replace(gpu,ledger,current,2)||current!=reader)return 23;
    auto before=ledger.snapshot();
    if(before.denied!=2||before.total.allocations!=2||before.total.held.ram||before.total.held.video)return 24;
    ledger.resize({size,2*size});
    if(replace(gpu,ledger,current,2,true)||!verify(gpu,current,1))return 25;
    if(!replace(gpu,ledger,current,2)||!verify(gpu,current,2)||!verify(gpu,reader,1))return 26;
    if(ledger.snapshot().total.live.video!=2*size)return 27;
    reader.reset();
    if(ledger.snapshot().total.live.video!=size)return 28;
    current.reset();
    const auto s=ledger.snapshot();
    if(!s.total.empty()||s.total.allocations!=s.total.frees||s.total.peak.ram!=size||s.total.peak.video!=2*size)return 29;
    return 0;
}
}
