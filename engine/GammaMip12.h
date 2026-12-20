#pragma once
#include "GammaLzo.h"
#include <deque>
#include <memory>
#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// No VFS objects, archive mappings, renderer
// references or command lists ever cross the worker boundary.
namespace GammaMip12 {
struct Range {
    unsigned width=0,height=0,levels=0;
    size_t start=0,length=0;
    unsigned edge()const{return std::max(width,height);}
};

struct File {
    std::string path;
    unsigned offset=0,size=0,stored=0,id=0;
    bool pinned=false;
    bool compressed()const{return size!=stored;}
};
struct Source : File {
    std::array<unsigned,32> header{};
    std::vector<Range> chain;

    bool plan(unsigned limit){
        chain.clear();
        if(size<128||path.empty())return false;
        const auto& h=header;
        if(h[0]!=0x20534444||h[1]!=124||h[19]!=32||(h[28]&0x20fe00))return false;
        unsigned w=h[4],y=h[3],n=std::max(1u,h[7]),block=0;
        if(!w||!y||w>16384||y>16384||n>15)return false;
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
            if((edge<=limit||i+1==n)&&(!block||!((w|y)&3)))chain.push_back({w,y,n-i,at,0});
            at+=block?size_t((w+3)/4)*((y+3)/4)*block:size_t(w)*y*4;
            if(at>size)return false;
            w=std::max(1u,w/2);y=std::max(1u,y/2);
        }
        for(auto& m:chain)m.length=at-m.start;
        if(chain.empty()||chain.front().length>(32u<<20))return false;
        // A special fixed SRV or a chain with no legal small mip stays at
        // the configured resolution. Other materials keep only the tail.
        if(pinned||chain.back().edge()>256||chain.front().length>(24u<<20))chain.resize(1);
        while(chain.size()>1&&chain[chain.size()-2].edge()<=256)chain.pop_back();
        return true;
    }
};

struct Job {
    unsigned slot=0,lod=0;
    Source source;
    std::vector<unsigned char> data;
    bool unsupported=false;

    // The initial job discovers the mip layout. Later reads verify the same
    // header before accepting a replacement from the mounted file.
    bool read(unsigned limit=0){
        auto& f=source;
        if(f.size<128||!f.stored||f.size>(128u<<20)||f.stored>(128u<<20))return false;
        FILE* file=nullptr;
        if(fopen_s(&file,f.path.c_str(),"rb")||!file)return false;
        struct Close { FILE* f; ~Close(){std::fclose(f);} } close{file};
        std::array<unsigned,32> disk{};
        if(_fseeki64(file,f.offset,SEEK_SET))return false;
        GammaLzo::Bytes decoded;
        if(f.compressed()){
            GammaLzo::Bytes packed(f.stored);
            if(std::fread(packed.data(),1,packed.size(),file)!=packed.size())return false;
            decoded.resize(f.size);
            GammaLzo::expand(packed,decoded.data(),decoded.size());
            std::memcpy(disk.data(),decoded.data(),128);
        }else if(std::fread(disk.data(),1,128,file)!=128)return false;
        if(limit){
            f.header=disk;
            if(!f.plan(limit)){unsupported=true;return false;}
            lod=unsigned(f.chain.size()-1);
        }else if(disk!=f.header||lod>=f.chain.size())return false;
        const auto& range=f.chain[lod];
        if(range.start>f.size||range.length>f.size-range.start)return false;
        data.resize(128+range.length);
        if(!decoded.empty())std::memcpy(data.data()+128,decoded.data()+range.start,range.length);
        else if(_fseeki64(file,f.offset+range.start,SEEK_SET)||
                std::fread(data.data()+128,1,range.length,file)!=range.length)return false;
        disk[4]=range.width;disk[3]=range.height;disk[7]=range.levels;
        if(!disk[21])disk[5]=range.width*4;
        std::memcpy(data.data(),disk.data(),128);
        return true;
    }
    void run(unsigned limit=0){
        try{if(!read(limit))data.clear();}
        catch(...){data.clear();}
    }
};

// Start reading as soon as the level's material table is decoded. Backpressure
// only blocks the producer. One large legal image can occupy the queue alone.
class Bases {
    static constexpr size_t capacity=16u<<20;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> ready;
    size_t queued=0;
    bool stop=false,done=false;
    std::thread worker;

    void loop(const std::vector<File>& entries){
        for(const auto& f:entries){
            {std::lock_guard<std::mutex> guard(mutex);if(stop)return;}
            Job job;
            static_cast<File&>(job.source)=f;
            job.run(limit);
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock,[&](){return stop||ready.empty()||
                (ready.size()<256&&queued+job.data.size()<=capacity);});
            if(stop)return;
            queued+=job.data.size();
            ready.push_back(std::move(job));
        }
        std::lock_guard<std::mutex> guard(mutex);
        done=true;
    }
public:
    const unsigned limit;
    Bases(const std::vector<File>& entries,unsigned edge):limit(edge){
        worker=std::thread([this,files=entries](){loop(files);});
    }
    ~Bases(){
        {std::lock_guard<std::mutex> guard(mutex);stop=true;}
        wake.notify_one();
        worker.join();
    }
    bool poll(Job& job,bool& finished){
        std::lock_guard<std::mutex> guard(mutex);
        finished=done&&ready.empty();
        if(ready.empty())return false;
        job=std::move(ready.front());
        queued-=job.data.size();
        ready.pop_front();
        wake.notify_one();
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
            job.run();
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
        job={slot,lod,source};
        queued=true;
        wake.notify_one();
    }
};
}
