#pragma once
// Editor-only, device-independent views of the same level streams used by Frame12.
// The retained byte array owns all stream spans until the reader is released.
#include "GammaLevel12.h"
#include <map>
#include "core/math/geometry_3d.h"

class GammaLevelPreview {
    PackedByteArray buffers;
    GammaLevel12::Layout layout;
    GammaLevel12::Level scene;
    struct Batch {
        PackedVector3Array points, normals;
        PackedVector2Array uv;
        PackedInt32Array indices;
        unsigned material=0;
        int64_t visual=-1;
        Vector3 pivot;
    };

public:
    int open(const PackedByteArray &file, const PackedByteArray &geom) {
        if (!buffers.is_empty() || file.is_empty() || file.size() > (128 << 20) ||
                geom.is_empty() || geom.size() > (512 << 20)) return 0;
        GammaLevel12::Layout streams;
        GammaLevel12::Level data;
        if (!streams.parse({geom.ptr(), size_t(geom.size())}) ||
                !data.parse({file.ptr(), size_t(file.size())}, streams, true)) return 0;
        buffers = geom;
        scene = std::move(data);
        layout = std::move(streams);
        return int(scene.meshes.size());
    }

    Dictionary pick(const Vector3 &origin,const Vector3 &direction,const Vector3 &eye,float radius,
                    const Dictionary &placements) const {
        if (!origin.is_finite() || !direction.is_finite() || direction.is_zero_approx() ||
                !eye.is_finite() || !(radius>0 && radius<=256)) return {};
        const Vector3 ray=direction.normalized();
        float best=INFINITY;
        size_t hit=scene.meshes.size();
        for (size_t i=0;i<scene.meshes.size();++i) {
            const auto &part=scene.meshes[i];
            const auto &b=part.bounds;
            const Vector3 pivot(b.x,b.y,b.z);
            Transform3D placement;
            const Variant *value=placements.getptr(int64_t(scene.sources[i].id));
            if (value) {
                if (value->get_type()!=Variant::TRANSFORM3D) continue;
                placement=*value;
            } else if (eye.distance_to(pivot)>radius+b.w) continue;
            const Vector3 center=placement.xform(pivot)-origin;
            const float span=b.w*placement.basis.get_column(0).length();
            const float along=center.dot(ray);
            if (along < -span || along-span>best || (center-along*ray).length_squared()>span*span) continue;
            auto col=[&](int j){ const auto &v=part.model[j];return Vector3(v.x,v.y,v.z); };
            const Transform3D model=placement*Transform3D(Basis(col(0),col(1),col(2)),col(3));
            const auto &stream=layout.vb[part.vb];
            const auto *indices=layout.ib[part.ib].p+2ull*part.start;
            for (unsigned j=0;j<part.length;j+=3) {
                Vector3 tri[3],point;
                for (unsigned k=0;k<3;++k) {
                    unsigned id=indices[0]+256u*indices[1];
                    indices+=2;
                    if (id>=part.count) return {};
                    float pos[3];
                    std::memcpy(pos,stream.data.p+size_t(part.base+id)*stream.stride,sizeof(pos));
                    tri[k]=model.xform(Vector3(pos[0],pos[1],pos[2]));
                }
                if (!Geometry3D::ray_intersects_triangle(origin,ray,tri[0],tri[1],tri[2],&point)) continue;
                const float distance=ray.dot(point-origin);
                if (distance<best) { best=distance;hit=i; }
            }
        }
        if (hit==scene.meshes.size()) return {};
        Dictionary result;
        const auto &b=scene.meshes[hit].bounds;
        result["pivot"]=Vector3(b.x,b.y,b.z);
        result["id"]=int64_t(scene.sources[hit].id);
        result["stamp"]=int64_t(scene.stamp(hit,layout));
        result["radius"]=b.w;
        result["material"]=int64_t(scene.materialStamp(scene.meshes[hit].shader));
        return result;
    }

    Array view(const Vector3 &eye, float radius,const Dictionary &separate) const {
        if (!eye.is_finite() || !std::isfinite(radius) || radius <= 0 || radius > 256) return {};
        std::map<uint64_t, Batch> groups;
        std::map<int64_t,unsigned> available;
        if (!separate.is_empty()) {
            for (unsigned i=1;i<scene.materials.size();++i)
                available.emplace(int64_t(scene.materialStamp(i)),i);
        }
        std::vector<GammaFrame12::Vertex> unpacked;
        uint64_t vertices = 0, indices = 0;
        for (size_t i=0;i<scene.meshes.size();++i) {
            const auto &part=scene.meshes[i];
            const auto &b = part.bounds;
            const int64_t id=scene.sources[i].id;
            const Variant *value=separate.getptr(id);
            bool split=false;
            unsigned material=part.shader;
            if (value && value->get_type()==Variant::ARRAY) {
                const Array edit=*value;
                if (edit.size()==3 && int64_t(edit[0])==int64_t(scene.stamp(i,layout))) {
                    const int64_t replacement=edit[1];
                    const auto found=available.find(replacement);
                    if (replacement==0 || found!=available.end()) {
                        if (!bool(edit[2])) continue;
                        split=true;
                        if (replacement) material=found->second;
                    }
                }
            }
            if (!split && eye.distance_to(Vector3(b.x,b.y,b.z)) > radius + b.w) continue;
            vertices += part.count;
            indices += part.length;
            if (vertices > 4000000 || indices > 16000000) return {};
            auto stream = layout.vb[part.vb];
            stream.data.p += size_t(part.base) * stream.stride;
            stream.count = part.count;
            if (!GammaLevel12::Layout::unpack(stream, unpacked)) return {};
            auto &batch = groups[split ? (1ull<<32)+id : part.shader];
            batch.material=material;
            if (split) {
                batch.visual=id;
                batch.pivot=Vector3(b.x,b.y,b.z);
            }
            const int first = int(batch.points.size());
            const int end = first + int(part.count);
            const int offset = int(batch.indices.size());
            if (batch.points.resize(end)!=OK || batch.normals.resize(end)!=OK || batch.uv.resize(end)!=OK ||
                    batch.indices.resize(offset+int(part.length))!=OK) return {};
            auto *points = batch.points.ptrw()+first;
            auto *normals = batch.normals.ptrw()+first;
            auto *uv = batch.uv.ptrw()+first;
            auto *out = batch.indices.ptrw()+offset;
            auto column = [&](int j) {
                const auto &v = part.model[j];
                return Vector3(v.x,v.y,v.z);
            };
            const Basis basis(column(0),column(1),column(2));
            if (Math::is_zero_approx(basis.determinant())) return {};
            const Basis normal = basis.inverse().transposed();
            const Vector3 shift = column(3);
            for (unsigned j=0; j<part.count; ++j) {
                const auto &p = unpacked[j];
                points[j] = basis.xform(Vector3(p.x,p.y,p.z)) + shift;
                normals[j] = normal.xform(Vector3(p.nx,p.ny,p.nz)).normalized();
                uv[j] = Vector2(p.u,p.v);
                if (!points[j].is_finite() || !normals[j].is_finite()) return {};
            }
            const auto *src = layout.ib[part.ib].p + 2ull*part.start;
            for (unsigned j=0; j<part.length; ++j) {
                unsigned index = src[2*j]+256u*src[2*j+1];
                if (index>=part.count) return {};
                out[j] = first+int(index);
            }
        }
        Array result;
        for (const auto &entry : groups) {
            const auto &mat = scene.materials[entry.second.material];
            const auto &batch = entry.second;
            Dictionary surface;
            surface["material"] = int(batch.material);
            surface["visual"] = batch.visual;
            surface["pivot"] = batch.pivot;
            surface["texture"] = String::latin1(Span(mat.texture.data(),mat.texture.size()));
            surface["shader"] = String::latin1(Span(mat.shader.data(),mat.shader.size()));
            surface["vertices"] = batch.points;
            surface["normals"] = batch.normals;
            surface["uv"] = batch.uv;
            surface["indices"] = batch.indices;
            result.push_back(surface);
        }
        return result;
    }
};
