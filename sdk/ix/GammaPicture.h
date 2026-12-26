#pragma once
// Pictures packed for newer cards (BC7 and others) that Direct3D 9 of the scene view does not know: unpacked with DirectXTex
#include <DirectXTex.h>

namespace GammaSDK {
inline IDirect3DTexture9* unpackPicture(IDirect3DDevice9* device,const void* data,size_t size) {
    using namespace DirectX;
    ScratchImage packed,plain;
    if (FAILED(LoadFromDDSMemory(data,size,DDS_FLAGS_NONE,nullptr,packed))) return nullptr;
    const auto& m=packed.GetMetadata();
    if (m.dimension!=TEX_DIMENSION_TEXTURE2D) return nullptr;
    const HRESULT done=IsCompressed(m.format)
        ? Decompress(packed.GetImages(),packed.GetImageCount(),m,DXGI_FORMAT_B8G8R8A8_UNORM,plain)
        : Convert(packed.GetImages(),packed.GetImageCount(),m,DXGI_FORMAT_B8G8R8A8_UNORM,TEX_FILTER_DEFAULT,TEX_THRESHOLD_DEFAULT,plain);
    if (FAILED(done) && m.format!=DXGI_FORMAT_B8G8R8A8_UNORM) return nullptr;
    const auto& from=FAILED(done)?packed:plain;
    IDirect3DTexture9* out=nullptr;
    if (FAILED(device->CreateTexture(UINT(m.width),UINT(m.height),UINT(m.mipLevels),0,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&out,nullptr))) return nullptr;
    for (UINT i=0;i<m.mipLevels;i++) {
        const auto* part=from.GetImage(i,0,0);
        D3DLOCKED_RECT to;
        if (!part || FAILED(out->LockRect(i,&to,nullptr,0))) { out->Release(); return nullptr; }
        for (size_t y=0;y<part->height;y++) memcpy(static_cast<uint8_t*>(to.pBits)+y*to.Pitch,part->pixels+y*part->rowPitch,part->width*4);
        out->UnlockRect(i);
    }
    return out;
}
}
