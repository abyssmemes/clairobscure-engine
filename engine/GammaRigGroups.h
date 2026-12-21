#pragma once
#include "GammaPlay.h"

namespace GammaPlay {
// Physical components of a committed rig. The world is a support, never a
// bridge between two independently suspended parts. No entity owns this cache.
struct RigGroups {
    unsigned root[32]{};
    unsigned supported=0;
    double mass[32]{};

    bool build(const Dynamics* parts,unsigned count,const Articulation* links,unsigned joints,
               unsigned fixed,unsigned broken){
        if(!count||count>32||joints>32)return false;
        supported=0;
        for(unsigned i=0;i<count;++i){root[i]=i;mass[i]=0.0;}
        // Always keep the lowest part index. Traversal order and joint
        // orientation then have no effect on the representative bone.
        for(unsigned j=0;j<joints;++j){
            if(broken&(1u<<j))continue;
            const auto& link=links[j];
            if(link.a>=count)return false;
            if(link.b==worldAnchor){fixed|=1u<<link.a;continue;}
            if(link.b>=count)return false;
            const unsigned a=find(link.a),b=find(link.b);
            if(a<b)root[b]=a;
            else root[a]=b;
        }
        for(unsigned i=0;i<count;++i){
            root[i]=find(i);
            mass[root[i]]+=parts[i].mass;
            if(fixed&(1u<<i))supported|=1u<<root[i];
        }
        return true;
    }
    bool anchored(unsigned part) const{return (supported&(1u<<root[part]))!=0;}
private:
    unsigned find(unsigned part) const{
        while(part!=root[part])part=root[part];
        return part;
    }
};
}
