#pragma once
// A still model of the scene for the running game: the picture is a skeleton of one bone, the form that every shader of
// the game knows, and behind it stand the triangles for walls. The build of the level makes better light of it later.
#include <filesystem>
#include <map>
#include "../xrECore/Editor/EditObject.h"
#include "../xrECore/Editor/EditMesh.h"

namespace GammaSDK {
class SceneModel {
    struct Vertex { Fvector p,n,t,b; float u,v; u32 bone; };
    struct Part { std::string texture,shader; std::vector<Vertex> verts; std::vector<u16> faces; };
    struct Key {
        float f[8];
        bool operator<(const Key& o) const { return memcmp(f,o.f,sizeof(f))<0; }
    };
    static void header(CMemoryWriter& out,u8 type,const Fbox& box) {
        Fsphere ball;
        box.getsphere(ball.P,ball.R);
        out.open_chunk(1);
        out.w_u8(4); out.w_u8(type); out.w_u16(0);
        out.w(&box,sizeof(box)); out.w(&ball,sizeof(ball));
        out.close_chunk();
    }
    // Leaves and glass are cut by the picture, everything else is solid
    static const char* shader(const std::string& from) {
        for (auto* word:{"aref","leaf","trans","alpha","glass","branch","window"}) if (from.find(word)!=std::string::npos) return "models\\model_aref";
        return "models\\model";
    }
public:
    // Things that move have their own materials, a wall takes the sister of the same matter
    static std::string solid(const std::string& name) {
        auto still=[](const std::string& n) { auto* m=PGMLib->GetMaterial(n.c_str()); return m && !m->Flags.test(SGameMtl::flDynamic); };
        if (still(name)) return name;
        const auto wall="materials\\"+name.substr(name.find_last_of('\\')+1);
        return still(wall)?wall:"default";
    }
    static bool write(CEditableObject& object,const std::filesystem::path& to) {
        std::vector<Part> parts;
        std::vector<Fvector> walls;
        std::vector<u32> tris; // three numbers of points and the material
        Fbox all;
        all.invalidate();
        for (auto* mesh:object.Meshes()) {
            const u32 base=u32(walls.size());
            for (int i=0;i<mesh->GetVertexCount();++i) walls.push_back(mesh->Vertices()[i]);
            const auto* faces=mesh->Faces();
            // Neighbours of one smoothing group share the normal
            mesh->GenerateVNormals(nullptr);
            const auto* smooth=mesh->GetNormals()?mesh->GetNormals():mesh->GetVNormals();
            for (auto& [surface,list]:mesh->Surfaces()) {
                std::string kind=surface->_ShaderName();
                _strlwr(kind.data());
                const u32 material=PGMLib->GetMaterialID(solid(surface->_GameMtlName()).c_str());
                for (int id:list) {
                    for (int k=0;k<3;++k) tris.push_back(base+faces[id].pv[k].pindex);
                    tris.push_back(material&0x3FFF);
                }
                if (kind.find("clip")!=std::string::npos || kind.find("invisible")!=std::string::npos) continue;
                const bool both=surface->m_Flags.is(CSurface::sf2Sided);
                std::map<Key,u16> known;
                Part* part=nullptr;
                for (int side=0;side<(both?2:1);++side) for (int id:list) {
                    if (!part || part->verts.size()>60000) {
                        parts.push_back({surface->_Texture(),shader(kind),{},{}});
                        part=&parts.back();
                        known.clear();
                    }
                    const Fvector* p[3];
                    const Fvector2* uv[3];
                    mesh->GetFacePT(id,p);
                    mesh->GetFaceTC(id,uv);
                    Fvector flat;
                    flat.mknormal(*p[0],*p[1],*p[2]);
                    Fvector a,b,t,s;
                    a.sub(*p[1],*p[0]); b.sub(*p[2],*p[0]);
                    const float u1=uv[1]->x-uv[0]->x,v1=uv[1]->y-uv[0]->y,u2=uv[2]->x-uv[0]->x,v2=uv[2]->y-uv[0]->y;
                    const float d=u1*v2-u2*v1,r=fabsf(d)<1e-12f?0.f:1.f/d;
                    t.set((a.x*v2-b.x*v1)*r,(a.y*v2-b.y*v1)*r,(a.z*v2-b.z*v1)*r);
                    s.set((b.x*u1-a.x*u2)*r,(b.y*u1-a.y*u2)*r,(b.z*u1-a.z*u2)*r);
                    if (t.square_magnitude()<1e-12f) t.set(1,0,0);
                    if (s.square_magnitude()<1e-12f) s.set(0,1,0);
                    t.normalize(); s.normalize();
                    u16 at[3];
                    for (int k=0;k<3;++k) {
                        Vertex v{*p[k],smooth && smooth[id*3+k].square_magnitude()>.5f?smooth[id*3+k]:flat,t,s,uv[k]->x,uv[k]->y,0};
                        if (side) v.n.invert();
                        Key key{{v.p.x,v.p.y,v.p.z,v.n.x,v.n.y,v.n.z,v.u,v.v}};
                        const auto found=known.emplace(key,u16(part->verts.size()));
                        if (found.second) { part->verts.push_back(v); all.modify(v.p); }
                        else { auto& old=part->verts[found.first->second]; old.t.add(t); old.b.add(s); }
                        at[k]=found.first->second;
                    }
                    if (side) std::swap(at[1],at[2]);
                    part->faces.insert(part->faces.end(),at,at+3);
                }
            }
            mesh->UnloadVNormals();
        }
        if (parts.empty()) return false;
        CMemoryWriter out;
        header(out,10,all); // a skeleton that does not move
        out.open_chunk(9);
        for (size_t i=0;i<parts.size();++i) {
            auto& part=parts[i];
            Fbox box;
            box.invalidate();
            for (auto& v:part.verts) { box.modify(v.p); v.t.normalize_safe(); v.b.normalize_safe(); }
            out.open_chunk(u32(i));
            header(out,5,box);
            out.open_chunk(2); out.w_stringZ(part.texture.c_str()); out.w_stringZ(part.shader.c_str()); out.close_chunk();
            out.open_chunk(3); out.w_u32(0x12071980); out.w_u32(u32(part.verts.size())); out.w(part.verts.data(),part.verts.size()*sizeof(Vertex)); out.close_chunk();
            out.open_chunk(4); out.w_u32(u32(part.faces.size())); out.w(part.faces.data(),part.faces.size()*2); out.close_chunk();
            out.close_chunk();
        }
        out.close_chunk();
        out.open_chunk(13);
        Fobb whole;
        whole.m_rotate.identity();
        all.getcenter(whole.m_translate);
        all.getradius(whole.m_halfsize);
        out.w_u32(1); out.w_stringZ("root"); out.w_stringZ(""); out.w(&whole,sizeof(whole));
        out.close_chunk();
        out.open_chunk(16);
        const std::vector<u8> nothing(112+76+24,0); // no shape, a joint that holds, the bone in the middle
        out.w_u32(1); out.w_stringZ("default"); out.w(nothing.data(),nothing.size());
        out.w_float(10.f); out.w_fvector3(whole.m_translate);
        out.close_chunk();
        out.open_chunk(0x47524543);
        out.w_u32(u32(walls.size())); out.w(walls.data(),walls.size()*sizeof(Fvector));
        out.w_u32(u32(tris.size()/4)); out.w(tris.data(),tris.size()*4);
        out.close_chunk();
        std::error_code error;
        std::filesystem::create_directories(to.parent_path(),error);
        return out.save_to(to.string().c_str());
    }
};
}
