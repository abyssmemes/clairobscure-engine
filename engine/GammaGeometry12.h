#pragma once
#include "GammaLevel12.h"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace GammaGeometry12 {
// Slice large streams without changing the VB/IB numbering used by meshes.
struct Slice {
    static constexpr unsigned capacity=1u<<20;
    unsigned id=0,offset=0,total=0;
    std::vector<GammaFrame12::Vertex> vertices;
    std::vector<uint16_t> indices;
    bool vertex()const{return !vertices.empty();}
    unsigned size()const{return unsigned(vertices.size()*sizeof(GammaFrame12::Vertex)+indices.size()*2);}
    const void* data()const{return vertex()?static_cast<const void*>(vertices.data()):indices.data();}
};

class Decoder {
    // The consumer owns the mapping. Only the consumer closes the X-Ray
    // reader, after the worker has stopped accessing its immutable spans.
    std::shared_ptr<void> owner;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Slice> ready;
    bool stop=false,done=false,error=false;
    unsigned queued=0;
    std::thread worker;

    bool push(Slice& part){
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait(lock,[&](){return stop||(ready.size()<64&&queued+part.size()<=(16u<<20));});
        if(stop)return false;
        queued+=part.size();
        ready.push_back(std::move(part));
        return true;
    }
    bool decode(const GammaLevel12::Layout& layout){
        for(unsigned id=0;id<layout.vb.size();++id){
            auto stream=layout.vb[id];
            const auto total=stream.count*unsigned(sizeof(GammaFrame12::Vertex));
            for(unsigned offset=0;offset<total;){
                Slice part;
                part.id=id;part.total=total;part.offset=offset;
                stream.count=std::min(Slice::capacity,total-offset)/sizeof(GammaFrame12::Vertex);
                GammaLevel12::Bytes chunk;
                if(!stream.data.take(size_t(stream.stride)*stream.count,chunk))return false;
                auto range=stream;range.data=chunk;
                if(!GammaLevel12::Layout::unpack(range,part.vertices))return false;
                offset+=part.size();
                if(!push(part))return false;
            }
        }
        for(unsigned id=0;id<layout.ib.size();++id){
            auto span=layout.ib[id];
            const unsigned total=unsigned(span.n);
            while(span.n){
                Slice part;
                part.id=id;part.total=total;part.offset=total-unsigned(span.n);
                part.indices.resize(std::min(Slice::capacity,unsigned(span.n))/2);
                if(!span.copy(part.indices.data(),part.size())||!push(part))return false;
            }
        }
        return true;
    }
public:
    const unsigned vertexBuffers,indexBuffers;
    Decoder(std::shared_ptr<void> file,GammaLevel12::Layout layout):
        owner(std::move(file)),vertexBuffers(unsigned(layout.vb.size())),indexBuffers(unsigned(layout.ib.size())){
        worker=std::thread([this,layout=std::move(layout)](){
            bool ok=false;
            try{ok=decode(layout);}catch(...){ok=false;}
            std::lock_guard<std::mutex> guard(mutex);
            error=!ok;done=true;
        });
    }
    ~Decoder(){
        {std::lock_guard<std::mutex> guard(mutex);stop=true;}
        wake.notify_one();
        worker.join();
    }
    enum class State { Waiting, Ready, Complete, Invalid };
    State poll(Slice& part){
        std::lock_guard<std::mutex> guard(mutex);
        if(error)return State::Invalid;
        if(ready.empty())return done?State::Complete:State::Waiting;
        part=std::move(ready.front());
        queued-=part.size();
        ready.pop_front();
        wake.notify_one();
        return State::Ready;
    }
};
}

namespace GammaFrame12 {
void stageGeometry(std::shared_ptr<void>,GammaLevel12::Layout);
bool geometryQueued();
}
