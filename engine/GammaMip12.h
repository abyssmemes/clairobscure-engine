#pragma once
#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// One immutable request at a time. No VFS objects, archive mappings, renderer
// references or command lists ever cross the worker boundary.
namespace GammaMip12 {
struct Range {
    unsigned width=0,height=0,levels=0;
    size_t start=0,length=0;
    unsigned edge()const{return std::max(width,height);}
};

struct Source {
    std::string path;
    unsigned long long offset=0;
    std::array<unsigned,32> header{};
    std::vector<Range> chain;

    bool plan(const unsigned char* data,unsigned size,unsigned limit){
        chain.clear();
        if(!data||size<128||path.empty()||limit<=256)return false;
        std::memcpy(header.data(),data,128);
        const auto& h=header;
        if(h[0]!=0x20534444||h[1]!=124||h[19]!=32||(h[28]&0x20fe00))return false;
        unsigned w=h[4],y=h[3],n=h[7],block=0;
        if(!w||!y||w>16384||y>16384||n<2||n>15)return false;
        switch(h[21]){
            case 0x31545844:block=8;break;
            case 0x33545844:case 0x35545844:block=16;break;
            case 0:if(h[22]!=32||((h[2]&8)&&h[5]!=w*4))return false;break;
            default:return false;
        }
        size_t at=128;
        for(unsigned i=0;i<n;++i){
            const auto edge=std::max(w,y);
            if(edge==1&&i+1<n)return false;
            if(edge<=limit&&(!block||!((w|y)&3)))chain.push_back({w,y,n-i,at,0});
            at+=block?size_t((w+3)/4)*((y+3)/4)*block:size_t(w)*y*4;
            if(at>size)return false;
            w=std::max(1u,w/2);y=std::max(1u,y/2);
        }
        for(auto& m:chain)m.length=at-m.start;
        // The last entry stays resident. A truncated or oddly shaped chain
        // without a legal D3D12 base level is handled by the ordinary loader.
        while(chain.size()>1&&chain[chain.size()-2].edge()<=256)chain.pop_back();
        return chain.size()>1&&chain.back().edge()<=256&&chain.front().length<=(24u<<20);
    }
};

struct Job {
    unsigned slot=0,lod=0;
    std::string path;
    unsigned long long offset=0;
    std::array<unsigned,32> header{};
    Range range;
    std::vector<unsigned char> data;

    bool read(){
        FILE* file=nullptr;
        if(fopen_s(&file,path.c_str(),"rb")||!file)return false;
        struct Close { FILE* f; ~Close(){std::fclose(f);} } close{file};
        std::array<unsigned,32> disk{};
        if(_fseeki64(file,offset,SEEK_SET)||std::fread(disk.data(),1,128,file)!=128||
           disk!=header||_fseeki64(file,offset+range.start,SEEK_SET))return false;
        data.resize(128+range.length);
        if(std::fread(data.data()+128,1,range.length,file)!=range.length)return false;
        disk[4]=range.width;disk[3]=range.height;disk[7]=range.levels;
        if(!disk[21])disk[5]=range.width*4;
        std::memcpy(data.data(),disk.data(),128);
        return true;
    }
};

class Reader {
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    bool stop=false,queued=false,ready=false;
    Job job;

    void loop(){
        std::unique_lock<std::mutex> lock(mutex);
        for(;;){
            wake.wait(lock,[this](){return queued||stop;});
            if(stop)return;
            queued=false;
            lock.unlock();
            try{if(!job.read())job.data.clear();}
            catch(...){job.data.clear();}
            lock.lock();
            ready=true;
        }
    }
public:
    ~Reader(){
        if(!worker.joinable())return;
        {std::lock_guard<std::mutex> guard(mutex);stop=true;}
        wake.notify_one();
        worker.join();
    }
    // Only the render thread can issue requests. slot remains nonzero
    // through I/O and until the consumer takes the result.
    bool poll(Job& result){
        std::lock_guard<std::mutex> guard(mutex);
        if(ready){
            result=std::move(job);
            job={};
            ready=false;
        }
        return !job.slot;
    }
    void issue(unsigned slot,unsigned lod,const Source& source){
        if(!worker.joinable())worker=std::thread(&Reader::loop,this);
        std::lock_guard<std::mutex> guard(mutex);
        if(job.slot)return;
        job={slot,lod,source.path,source.offset,source.header,source.chain[lod],{}};
        queued=true;
        wake.notify_one();
    }
};
}
