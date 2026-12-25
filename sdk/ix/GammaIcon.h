#pragma once
#include <d3d9.h>
// Icons on the light look
namespace GammaSDK {
// The pictures of the bars have dark borders and stay as they are; the smallest ones are bare white lines
inline void drawIcon(ImDrawList* draw,ImTextureRef texture,ImVec2 from,ImVec2 to,bool pressed) {
    D3DSURFACE_DESC d{};
    auto* picture=(IDirect3DTexture9*)(intptr_t)texture.GetTexID();
    const bool bare=lightTheme() && !pressed && picture && SUCCEEDED(picture->GetLevelDesc(0,&d)) && d.Width<=16;
    draw->AddImage(texture,from,to,ImVec2(0,0),ImVec2(1,1),bare?::ImGui::GetColorU32(ImGuiCol_Text):IM_COL32_WHITE);
}
}
