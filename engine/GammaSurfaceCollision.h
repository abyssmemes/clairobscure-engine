#pragma once
// CPU-only bridge between a compiled level visual and the matching faces of
// the original CFORM. Keep all on-disk IDs, flags and vertex order intact.
#include "GammaLevel12.h"
#include <array>
#include <algorithm>
#include <unordered_map>

namespace GammaSurface {
using GammaLevel12::Level;
using GammaLevel12::Layout;
using GammaLevel12::Bytes;
struct Point {float x,y,z;};
struct Face {uint32_t v[3],flags;};
struct Header {uint32_t version,vertices,faces;Point low,high;};
static_assert(sizeof(Point)==12 && sizeof(Header)==36 && sizeof(Face)==16);

struct Edit {
    unsigned id;
    uint64_t stamp,material;
    float pose[12];
};
struct Moved {
    unsigned id;
    Point vertices[3];
};
using Patch=std::vector<Moved>;
struct Match {
    unsigned visual=0,triangles=0,linked=0,ambiguous=0;
};
struct Form {
    const Point* points=nullptr;
    const Face* faces=nullptr;
    unsigned vertexCount=0,faceCount=0;
    bool read(Bytes data){
        Header h;
        if(!data.copy(&h,sizeof(h))||h.version!=4||!h.faces||h.vertices<3||
           h.vertices*12ull+h.faces*16ull!=data.n)return false;
        vertexCount=h.vertices;faceCount=h.faces;
        points=reinterpret_cast<const Point*>(data.p);
        faces=reinterpret_cast<const Face*>(data.p+12ull*vertexCount);
        return true;
    }
};

using Key=std::array<std::array<int,3>,3>;
struct Hash {
    size_t operator()(const Key& k)const{
        uint64_t h=14695981039346656037ull;
        for(const auto& v:k)for(int c:v)h=(h^uint32_t(c))*1099511628211ull;
        return size_t(h);
    }
};
inline bool key(const Point* p,Key& k){
    for(int i=0;i<3;++i){
        const auto& a=p[i];
        if(!(std::abs(a.x)<=50000&&std::abs(a.y)<=50000&&std::abs(a.z)<=50000))return false;
        k[i]={int(std::round(double(a.x)*1000)),int(std::round(double(a.y)*1000)),int(std::round(double(a.z)*1000))};
    }
    std::sort(k.begin(),k.end());
    return k[0]!=k[1] && k[1]!=k[2];
}
inline Point transform(const Edit& e,Point pivot,Point p){
    const auto* m=e.pose;
    const float x=p.x-pivot.x,y=p.y-pivot.y,z=pivot.z-p.z;
    return {m[0]*x+m[3]*y+m[6]*z+m[9],m[1]*x+m[4]*y+m[7]*z+m[10],-(m[2]*x+m[5]*y+m[8]*z+m[11])};
}

inline bool build(const Level& scene,const Layout& layout,bool reflected,const Form& form,
                  const std::vector<Edit>& edits,Patch& output,std::vector<Match>& stats){
    output.clear();
    stats.assign(edits.size(),Match{});
    if(edits.empty())return true;
    std::unordered_map<unsigned,unsigned> requested;
    for(unsigned j=0;j<edits.size();++j){
        stats[j].visual=edits[j].id;
        if(!requested.emplace(edits[j].id,j).second)return false;
    }
    std::unordered_map<uint64_t,unsigned> materials;
    for(unsigned j=1;j<scene.materials.size();++j)materials.emplace(scene.materialStamp(j),j);
    struct Owner {unsigned edit,face=UINT32_MAX;bool conflict=false;};
    std::unordered_map<Key,Owner,Hash> candidates;
    std::vector<Point> pivots(edits.size());
    const float sign=reflected?-1.f:1.f;
    for(size_t i=0;i<scene.meshes.size();++i){
        auto it=requested.find(scene.sources[i].id);
        if(it==requested.end())continue;
        const auto index=it->second;
        const auto& e=edits[index];
        if(scene.stamp(i,layout)!=e.stamp||(e.material&&!materials.count(e.material)))continue;
        const auto& part=scene.meshes[i];
        const auto& b=part.bounds;
        pivots[index]={b.x,b.y,b.z*sign};
        const auto& stream=layout.vb[part.vb];
        const auto* ids=layout.ib[part.ib].p+2ull*part.start;
        const auto* m=part.model;
        for(unsigned j=0;j<part.length;j+=3){
            Point points[3];
            for(auto& p:points){
                unsigned v=ids[0]+256u*ids[1];ids+=2;
                if(v>=part.count)return false;
                Point a;
                std::memcpy(&a,stream.data.p+size_t(part.base+v)*stream.stride,12);
                p={m[0].x*a.x+m[1].x*a.y+m[2].x*a.z+m[3].x,
                   m[0].y*a.x+m[1].y*a.y+m[2].y*a.z+m[3].y,
                   (m[0].z*a.x+m[1].z*a.y+m[2].z*a.z+m[3].z)*sign};
            }
            Key k;
            if(!key(points,k))continue;
            if(candidates.size()>=1048576)return false;
            auto added=candidates.emplace(k,Owner{index});
            if(!added.second&&added.first->second.edit!=index)added.first->second.conflict=true;
            ++stats[index].triangles;
        }
    }
    if(candidates.empty())return true;
    for(unsigned i=0;i<form.faceCount;++i){
        Point p[3];
        for(int k=0;k<3;++k){
            const auto v=form.faces[i].v[k];
            if(v>=form.vertexCount)return false;
            p[k]=form.points[v];
        }
        Key k;
        if(!key(p,k))continue;
        auto it=candidates.find(k);
        if(it==candidates.end())continue;
        auto& link=it->second;
        if(link.face!=UINT32_MAX)link.conflict=true;
        link.face=i;
    }
    for(const auto& item:candidates){
        const auto& link=item.second;
        if(link.face==UINT32_MAX)continue;
        if(link.conflict){++stats[link.edit].ambiguous;continue;}
        Moved out{link.face};
        const auto& face=form.faces[link.face];
        for(int k=0;k<3;++k){
            const auto v=transform(edits[link.edit],pivots[link.edit],form.points[face.v[k]]);
            if(!(std::abs(v.x)<=50000&&std::abs(v.y)<=50000&&std::abs(v.z)<=50000))return false;
            out.vertices[k]=v;
        }
        ++stats[link.edit].linked;
        output.push_back(out);
    }
    std::sort(output.begin(),output.end(),[](const Moved& a,const Moved& b){return a.id<b.id;});
    return true;
}
}
