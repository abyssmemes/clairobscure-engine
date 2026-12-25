#pragma once
#include <filesystem>
#include <fstream>
// Two looks of the editor, dark and light. The choice belongs to the person, not to a project
namespace GammaSDK {
inline bool lightTheme() { return ::ImGui::GetStyle().Colors[ImGuiCol_WindowBg].x>.5f; }
// A colour written for the dark look: on the light one bright and dark change places, the hue stays
inline ImVec4 ink(ImVec4 c) {
    if (!lightTheme()) return c;
    const float move=1-std::max({c.x,c.y,c.z})-std::min({c.x,c.y,c.z});
    return ImVec4(c.x+move,c.y+move,c.z+move,c.w);
}
inline ImU32 ink(ImU32 c) { return ::ImGui::ColorConvertFloat4ToU32(ink(::ImGui::ColorConvertU32ToFloat4(c))); }
inline ImU32 tone(ImU32 dark,ImU32 light) { return lightTheme()?light:dark; }

inline void drawSun(ImDrawList* draw,ImVec2 at,float r) {
    const ImU32 c=::ImGui::GetColorU32(ImGuiCol_Text);
    draw->AddCircleFilled(at,r,c);
    for (int i=0;i<8;++i) {
        const float x=cosf(i*.7853982f),y=sinf(i*.7853982f);
        draw->AddLine(ImVec2(at.x+x*r*1.6f,at.y+y*r*1.6f),ImVec2(at.x+x*r*2.3f,at.y+y*r*2.3f),c,r*.45f);
    }
}

inline std::filesystem::path themeFile() {
    char* folder=SDL_GetPrefPath("Clair Obscure","Editor");
    std::filesystem::path path=folder?std::filesystem::u8path(folder)/"theme.txt":std::filesystem::path();
    SDL_free(folder);
    return path;
}
inline int savedTheme(int none) {
    std::string word;
    if (std::ifstream in(themeFile()); in>>word) return word=="light"?1:word=="dark"?0:none;
    return none;
}
inline void keepTheme(int id) { if (std::ofstream out(themeFile()); out) out<<(id==1?"light":"dark"); }

inline void paintTheme(bool light) {
    auto& s=::ImGui::GetStyle();
    auto rgb=[](unsigned v,float a=1) { return ImVec4((v>>16&255)/255.f,(v>>8&255)/255.f,(v&255)/255.f,a); };
    auto set=[&](std::initializer_list<int> ids,unsigned dark,unsigned bright,float a=1,float b=-1) {
        for (int id:ids) s.Colors[id]=light?rgb(bright,b<0?a:b):rgb(dark,a);
    };
    set({ImGuiCol_Text,ImGuiCol_InputTextCursor},0xf0f6fc,0x1f2328);
    set({ImGuiCol_TextDisabled},0x9198a1,0x59636e);
    set({ImGuiCol_TextLink,ImGuiCol_CheckMark,ImGuiCol_NavCursor,ImGuiCol_DragDropTarget,ImGuiCol_PlotLines},0x4493f8,0x0969da);
    set({ImGuiCol_SliderGrab},0x4493f8,0x54aeff,.6f);
    set({ImGuiCol_SliderGrabActive},0x4493f8,0x54aeff,.85f);
    set({ImGuiCol_SeparatorActive,ImGuiCol_ResizeGripActive,ImGuiCol_PlotLinesHovered},0x1f6feb,0x0550ae);
    set({ImGuiCol_WindowBg,ImGuiCol_ChildBg,ImGuiCol_FrameBg,ImGuiCol_TableRowBg,ImGuiCol_TabSelected,ImGuiCol_TabDimmedSelected},0x0d1117,0xffffff);
    set({ImGuiCol_PopupBg},0x151b23,0xffffff);
    set({ImGuiCol_FrameBgHovered,ImGuiCol_TableRowBgAlt,ImGuiCol_TableHeaderBg},0x151b23,0xf6f8fa);
    set({ImGuiCol_FrameBgActive},0x212830,0xeff2f5);
    set({ImGuiCol_Border,ImGuiCol_Separator,ImGuiCol_TableBorderStrong,ImGuiCol_TableBorderLight,ImGuiCol_TreeLines,ImGuiCol_TabDimmedSelectedOverline},0x30363d,0xd1d9e0);
    set({ImGuiCol_MenuBarBg,ImGuiCol_TitleBg,ImGuiCol_TitleBgActive,ImGuiCol_TitleBgCollapsed,ImGuiCol_DockingEmptyBg,ImGuiCol_Tab,ImGuiCol_TabDimmed},0x010409,0xf6f8fa);
    set({ImGuiCol_TabSelectedOverline},0xf78166,0xfd8c73);
    set({ImGuiCol_Button},0x212830,0xf6f8fa);
    set({ImGuiCol_ButtonHovered},0x2a313c,0xeff2f5);
    set({ImGuiCol_ButtonActive},0x343b45,0xe6eaef);
    set({ImGuiCol_Header},0x388bfd,0x54aeff,.22f,.28f);
    set({ImGuiCol_HeaderHovered,ImGuiCol_TabHovered},0x656c76,0x818b98,.25f,.2f);
    set({ImGuiCol_HeaderActive},0x656c76,0x818b98,.4f,.32f);
    set({ImGuiCol_ScrollbarBg},0x0d1117,0xffffff,0);
    set({ImGuiCol_ScrollbarGrab,ImGuiCol_ResizeGrip},0x3d444d,0xc3cbd3);
    set({ImGuiCol_ScrollbarGrabHovered,ImGuiCol_ScrollbarGrabActive,ImGuiCol_ResizeGripHovered,ImGuiCol_SeparatorHovered},0x656c76,0x818b98);
    set({ImGuiCol_TextSelectedBg,ImGuiCol_DockingPreview},0x388bfd,0x54aeff,.4f);
    set({ImGuiCol_PlotHistogram,ImGuiCol_PlotHistogramHovered},0x238636,0x1f883d);
    set({ImGuiCol_NavWindowingHighlight,ImGuiCol_NavWindowingDimBg,ImGuiCol_ModalWindowDimBg},0x010409,0x25292e,.6f,.35f);
}
}
