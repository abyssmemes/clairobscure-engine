#pragma once
#include <stb/stb_image.h>
extern HINSTANCE hInstanceG;

namespace GammaSDK {
inline CTexture* headerLogo() {
    const auto res = FindResourceA(hInstanceG,MAKEINTRESOURCEA(112),"PNG");
    const auto data = res ? LoadResource(hInstanceG,res) : nullptr;
    if (!data) throw std::runtime_error("GRE icon resource missing");
    int w=0,h=0,n=0;
    auto* rgba=stbi_load_from_memory(static_cast<const stbi_uc*>(LockResource(data)),
        SizeofResource(hInstanceG,res),&w,&h,&n,STBI_rgb_alpha);
    if (!rgba) throw std::runtime_error("GRE icon decode failed");
    auto* pixels=SDL_CreateSurfaceFrom(w,h,SDL_PIXELFORMAT_RGBA32,rgba,w*4);
    auto* icon=pixels ? SDL_ScaleSurface(pixels,96,96,SDL_SCALEMODE_LINEAR) : nullptr;
    SDL_DestroySurface(pixels);
    stbi_image_free(rgba);
    if (!icon) throw std::runtime_error("GRE icon conversion failed");
    SDL_SetWindowIcon(g_AppInfo.Window,icon);
    auto* bgra=SDL_ConvertSurface(icon,SDL_PIXELFORMAT_BGRA32);
    SDL_DestroySurface(icon);
    if (!bgra) throw std::runtime_error("GRE icon format conversion failed");
    icon=bgra;
    RHITextureDesc desc;
    desc.Width=icon->w;
    desc.Height=icon->h;
    desc.Format=ERHI_FORMAT::B8G8R8A8_UNORM;
    RHISubResource source{};
    source.Width=icon->w;
    source.Height=icon->h;
    source.TextureFormat=desc.Format;
    source.RowPitch=icon->pitch;
    source.Data=static_cast<u8*>(icon->pixels);
    auto* surface=GRHI->CreateTexture2D(desc,source);
    SDL_DestroySurface(icon);
    auto* texture=new CTexture();
    texture->surface_set(surface);
    return texture;
}
}
