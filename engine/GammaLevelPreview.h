#pragma once
// Editor-only, device-independent views of the same level streams used by Frame12.
// The retained byte array owns all stream spans until the reader is released.
#include "GammaLevel12.h"
#include <map>

class GammaLevelPreview {
    PackedByteArray buffers;
    GammaLevel12::Layout layout;
    GammaLevel12::Level scene;
    struct Batch {
        PackedVector3Array points, normals;
        PackedVector2Array uv;
        PackedInt32Array indices;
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

    Array view(const Vector3 &eye, float radius) const {
        if (!eye.is_finite() || !std::isfinite(radius) || radius <= 0 || radius > 256) return {};
        std::map<unsigned, Batch> groups;
        std::vector<GammaFrame12::Vertex> unpacked;
        uint64_t vertices = 0, indices = 0;
        for (const auto &part : scene.meshes) {
            const auto &b = part.bounds;
            if (eye.distance_to(Vector3(b.x,b.y,b.z)) > radius + b.w) continue;
            vertices += part.count;
            indices += part.length;
            if (vertices > 4000000 || indices > 16000000) return {};
            auto stream = layout.vb[part.vb];
            stream.data.p += size_t(part.base) * stream.stride;
            stream.count = part.count;
            if (!GammaLevel12::Layout::unpack(stream, unpacked)) return {};
            auto &batch = groups[part.shader];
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
            const auto &mat = scene.materials[entry.first];
            const auto &batch = entry.second;
            Dictionary surface;
            surface["material"] = int(entry.first);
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
