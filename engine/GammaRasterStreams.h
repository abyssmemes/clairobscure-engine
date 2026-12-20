#pragma once

// Preserve the intended index source even when all GPU buffer pointers
// are still null. The declaration and vertex stride are available at load.
namespace GammaRaster {
enum class Indices { None, Dynamic, Quad };
inline ID3DIndexBuffer* indexBuffer(Indices type){
    return type==Indices::Quad?RCache.QuadIB:type==Indices::Dynamic?RCache.Index.Buffer():nullptr;
}
void remember(SGeometry*,Indices);
void forget(const SGeometry*);
template<class Declaration>
void bind(ref_geom& geom,Declaration decl,Indices type){
    geom.create(decl,RCache.Vertex.Buffer(),indexBuffer(type));
    if(!HW.pDevice)remember(geom.operator->(),type);
}
}
