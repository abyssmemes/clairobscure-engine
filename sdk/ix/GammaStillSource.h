#pragma once
// A model of the library that has no body for physics becomes a source object, so it can stand in the scene as a still
// thing and go into the build of the level like any other one.
#include <map>
#include "GammaSceneModel.h"
#include "GammaThumbnail.h"

namespace GammaSDK {
class StillSource {
    static std::string surface(size_t i,const std::string& texture) {
        const auto at=texture.find_last_of('\\');
        return (at==std::string::npos?texture:texture.substr(at+1))+"_"+std::to_string(i);
    }
public:
    static bool write(const std::string& ref,const char* file) {
        std::string material="default";
        const auto parts=Thumbnails::parts(ref,material);
        material=SceneModel::solid(material);
        struct Face { int v[6]; };
        std::vector<Fvector> points,normals;
        std::vector<Fvector2> uv;
        std::vector<int> owner; // the place that every point of the picture belongs to
        std::vector<Face> faces;
        std::vector<std::vector<int>> lists;
        std::map<std::array<float,3>,int> known;
        Fbox box;
        box.invalidate();
        for (auto& part:parts) {
            const int first=int(owner.size());
            for (size_t i=0;i+8<=part.points.size();i+=8) {
                const float* p=&part.points[i];
                const auto found=known.emplace(std::array<float,3>{p[0],p[1],p[2]},int(points.size()));
                if (found.second) { points.push_back(Fvector().set(p[0],p[1],p[2])); box.modify(points.back()); }
                owner.push_back(found.first->second);
                uv.push_back(Fvector2().set(p[6],p[7]));
            }
            auto& list=lists.emplace_back();
            for (size_t i=0;i+3<=part.faces.size();i+=3) {
                Face face;
                for (int k=0;k<3;++k) { face.v[k*2+1]=first+part.faces[i+k]; face.v[k*2]=owner[face.v[k*2+1]]; }
                if (face.v[0]==face.v[2] || face.v[2]==face.v[4] || face.v[4]==face.v[0]) continue;
                list.push_back(int(faces.size()));
                faces.push_back(face);
                for (int k=0;k<3;++k) { // the source keeps the normals turned round
                    const float* n=&part.points[size_t(part.faces[i+k])*8+3];
                    normals.push_back(Fvector().set(-n[0],n[1],-n[2]));
                }
            }
        }
        if (faces.empty()) return false;
        u32 used=0;
        for (auto& list:lists) used+=!list.empty();
        CMemoryWriter out;
        auto number=[&](u32 id,u32 value) { out.open_chunk(id); out.w_u32(value); out.close_chunk(); };
        out.open_chunk(0x7777);
        number(0x0900,0x0010);
        number(0x0903,0);
        out.open_chunk(0x0907);
        out.w_u32(used);
        for (size_t i=0;i<parts.size();++i) if (!lists[i].empty()) {
            out.w_stringZ(surface(i,parts[i].texture).c_str());
            out.w_stringZ(parts[i].holes?"def_shaders\\def_aref":"default");
            out.w_stringZ("default");
            out.w_stringZ(material.c_str());
            out.w_stringZ(parts[i].texture.c_str());
            out.w_stringZ("Texture");
            out.w_u32(0); out.w_u32(0x112); out.w_u32(1);
        }
        out.close_chunk();
        out.open_chunk(0x0910);
        out.open_chunk(0);
        out.open_chunk(0x1000); out.w_u32(0x0011); out.close_chunk();
        out.open_chunk(0x1001); out.w_stringZ("mesh"); out.close_chunk();
        out.open_chunk(0x1004); out.w(&box,sizeof(box)); out.close_chunk();
        out.open_chunk(0x1002); out.w_u8(1); out.close_chunk(); // it is seen
        out.open_chunk(0x1005); out.w_u32(u32(points.size())); out.w(points.data(),points.size()*sizeof(Fvector)); out.close_chunk();
        out.open_chunk(0x1006); out.w_u32(u32(faces.size())); out.w(faces.data(),faces.size()*sizeof(Face)); out.close_chunk();
        out.open_chunk(0x1014); out.w(normals.data(),normals.size()*sizeof(Fvector)); out.close_chunk();
        out.open_chunk(0x1008);
        out.w_u32(u32(uv.size()));
        for (u32 i=0;i<uv.size();++i) { out.w_u8(1); out.w_u32(0); out.w_u32(i); }
        out.close_chunk();
        out.open_chunk(0x1009);
        out.w_u16(u16(used));
        for (size_t i=0;i<parts.size();++i) if (!lists[i].empty()) {
            out.w_stringZ(surface(i,parts[i].texture).c_str());
            out.w_u32(u32(lists[i].size()));
            out.w(lists[i].data(),lists[i].size()*sizeof(int));
        }
        out.close_chunk();
        out.open_chunk(0x1012);
        out.w_u32(1); out.w_stringZ("Texture"); out.w_u8(2); out.w_u8(0); out.w_u8(0); out.w_u32(u32(uv.size()));
        out.w(uv.data(),uv.size()*sizeof(Fvector2)); out.w(owner.data(),owner.size()*sizeof(int));
        out.close_chunk();
        out.close_chunk();
        out.close_chunk();
        out.close_chunk();
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(file).parent_path(),error);
        return out.save_to(file);
    }
};
}
