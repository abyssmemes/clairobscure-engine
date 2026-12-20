// FrameDriver owns one bank for promoted level textures. Base descriptors are
// immutable and shared by all shader variants referring to the same image.
static constexpr unsigned mipCapacity=512;
static constexpr UINT64 imageLimit=512ull<<20;
unsigned mipStart()const{return extra()+6+(shared?3*bankSize:0u);}
struct Stream {
    GammaMip12::Source file;
    unsigned base=0,high=0,lod=0,lastSeen=0,lastLarge=0,retry=0;
    float demand=0.f;
    unsigned wanted()const{
        unsigned i=unsigned(file.chain.size()-1);
        while(i&&demand>file.chain[i].edge()*(lod<i?.64f:.9f))--i;
        return i;
    }
};
struct Promotion {
    Resource image;
    UINT64 bytes=0,used=0;
    bool retired=false;
};
Promotion promoted[mipCapacity];
std::vector<Stream> streams;
std::vector<unsigned> streamIndex;
GammaMip12::Reader reader;
UINT64 promotedBytes=0;
unsigned upgrades=0,released=0,obsolete=0,ioFailures=0;

void registerStream(unsigned base,GammaMip12::Source&& source){
    if(streamIndex.size()<=base)streamIndex.resize(base+1);
    if(streamIndex[base])return;
    const unsigned initial=unsigned(source.chain.size()-1);
    streams.push_back({std::move(source),base,0,initial});
    streamIndex[base]=unsigned(streams.size());
}
Stream* streamed(unsigned slot){
    if(slot>=streamIndex.size()||!streamIndex[slot])return nullptr;
    return &streams[streamIndex[slot]-1];
}
void requestMip(unsigned slot,float pixels){
    if(auto* s=streamed(slot)){
        s->demand=std::max(s->demand,pixels);
        s->lastSeen=stats.frames;
    }
}
unsigned resident(unsigned slot){
    auto* s=streamed(slot);
    if(!s||!s->high)return slot;
    auto& image=promoted[s->high-mipStart()];
    image.used=serial+1;
    return s->high;
}
void releaseMip(Stream& s){
    promoted[s.high-mipStart()].retired=true;
    s.high=0;
    s.lod=unsigned(s.file.chain.size()-1);
    ++released;
}
void recycleMips(){
    const UINT64 done=fence->GetCompletedValue();
    for(auto& image:promoted)if(image.retired&&image.used<=done){
        promotedBytes-=image.bytes;
        image={};
    }
}
void updateMips(){
    if(streams.empty())return;
    const auto frame=stats.frames;
    for(auto& s:streams){
        if(!s.high)continue;
        if(s.demand&&s.wanted()<=s.lod)s.lastLarge=frame;
        // Allow a quick turn back before reclaiming high mips.
        if(frame-s.lastSeen>90||frame-s.lastLarge>180)releaseMip(s);
    }
    recycleMips();
    GammaMip12::Job job;
    if(!reader.poll(job))return;
    if(auto* s=streamed(job.slot)){
        if(job.data.empty()){
            ++ioFailures;
            s->retry=frame+300;
        }else if(!s->demand||job.lod>=s->lod||job.lod<s->wanted()){
            ++obsolete;
        }else{
            unsigned id=0;
            while(id<mipCapacity&&promoted[id].image)++id;
            Material temp;
            if(id<mipCapacity){
                auto& image=promoted[id];
                dds(temp,job.data.data(),unsigned(job.data.size()),&image.image,mipStart()+id,&image.bytes);
                if(temp.slot){
                    if(s->high)releaseMip(*s);
                    promotedBytes+=image.bytes;
                    image.used=serial+1;
                    s->high=temp.slot;s->lod=job.lod;s->lastLarge=frame;
                    ++upgrades;
                }
            }
            if(!temp.slot){
                // Do not churn between equally important visible materials.
                Stream* victim=nullptr;
                for(auto& v:streams)if(v.high&&v.demand<s->demand*.5f&&
                    (!victim||v.demand<victim->demand))victim=&v;
                if(victim){releaseMip(*victim);victim->retry=frame+90;}
                s->retry=frame+(victim?4:90);
            }
        }
    }
    Stream* best=nullptr;
    float priority=0;
    for(auto& s:streams){
        if(!s.demand||s.retry>frame||s.wanted()>=s.lod)continue;
        const float score=s.demand/s.file.chain[s.lod].edge();
        if(score>priority){priority=score;best=&s;}
    }
    if(best)reader.issue(best->base,best->wanted(),best->file);
}
