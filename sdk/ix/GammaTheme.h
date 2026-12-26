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
// How bright the scene is drawn, 1 to 2: the textures count on the light of the game
inline float savedLight() { float v=1.8f; if (std::ifstream in(themeFile().replace_filename("brightness.txt")); in) in>>v; return v>=1 && v<=2 ? v : 1.8f; }
inline void keepLight(float v) { if (std::ofstream out(themeFile().replace_filename("brightness.txt")); out) out<<v; }
inline void keepTheme(int id) { if (std::ofstream out(themeFile()); out) out<<(id==1?"light":"dark"); }

inline void paintTheme(bool light) {
    auto& s=::ImGui::GetStyle();
    auto rgb=[](unsigned v,float a=1) { return ImVec4((v>>16&255)/255.f,(v>>8&255)/255.f,(v&255)/255.f,a); };
    auto set=[&](std::initializer_list<int> ids,unsigned dark,unsigned bright,float a=1,float b=-1) {
        for (int id:ids) s.Colors[id]=light?rgb(bright,b<0?a:b):rgb(dark,a);
    };
    set({ImGuiCol_Text,ImGuiCol_InputTextCursor},0xced0d6,0x313438);
    set({ImGuiCol_TextDisabled},0x9da0a8,0x5f636e);
    set({ImGuiCol_TextLink,ImGuiCol_CheckMark,ImGuiCol_NavCursor,ImGuiCol_DragDropTarget,ImGuiCol_PlotLines},0x6a94dd,0x3f6fc4);
    set({ImGuiCol_SliderGrab},0x6a94dd,0x88adf7,.6f);
    set({ImGuiCol_SliderGrabActive},0x6a94dd,0x88adf7,.85f);
    set({ImGuiCol_SeparatorActive,ImGuiCol_ResizeGripActive,ImGuiCol_PlotLinesHovered},0x3a6bc4,0x315fbd);
    set({ImGuiCol_WindowBg,ImGuiCol_ChildBg,ImGuiCol_TableRowBg,ImGuiCol_TabSelected,ImGuiCol_TabDimmedSelected},0x2b2d30,0xdfe1e5);
    set({ImGuiCol_FrameBg},0x232528,0xebecf0);
    set({ImGuiCol_PopupBg},0x323438,0xdfe1e5);
    set({ImGuiCol_FrameBgHovered,ImGuiCol_TableRowBgAlt,ImGuiCol_TableHeaderBg},0x323438,0xd3d5db);
    set({ImGuiCol_FrameBgActive},0x3a3c41,0xc9ccd3);
    set({ImGuiCol_Border,ImGuiCol_Separator,ImGuiCol_TableBorderStrong,ImGuiCol_TableBorderLight,ImGuiCol_TreeLines,ImGuiCol_TabDimmedSelectedOverline},0x43454a,0xb9bdc7);
    set({ImGuiCol_MenuBarBg,ImGuiCol_TitleBg,ImGuiCol_TitleBgActive,ImGuiCol_TitleBgCollapsed,ImGuiCol_DockingEmptyBg,ImGuiCol_Tab,ImGuiCol_TabDimmed},0x1e1f22,0xd3d5db);
    set({ImGuiCol_TabSelectedOverline},0x548af7,0x3574f0);
    set({ImGuiCol_Button},0x3a3c41,0xd3d5db);
    set({ImGuiCol_ButtonHovered},0x43454a,0xc9ccd3);
    set({ImGuiCol_ButtonActive},0x4e5157,0xbfc2ca);
    set({ImGuiCol_Header},0x4a78c8,0x88adf7,.22f,.28f);
    set({ImGuiCol_HeaderHovered,ImGuiCol_TabHovered},0x6f737a,0x818594,.25f,.2f);
    set({ImGuiCol_HeaderActive},0x6f737a,0x818594,.4f,.32f);
    set({ImGuiCol_ScrollbarBg},0x2b2d30,0xdfe1e5,0);
    set({ImGuiCol_ScrollbarGrab,ImGuiCol_ResizeGrip},0x5a5d63,0xa8adbd);
    set({ImGuiCol_ScrollbarGrabHovered,ImGuiCol_ScrollbarGrabActive,ImGuiCol_ResizeGripHovered,ImGuiCol_SeparatorHovered},0x6f737a,0x818594);
    set({ImGuiCol_TextSelectedBg,ImGuiCol_DockingPreview},0x4a78c8,0x88adf7,.4f);
    set({ImGuiCol_PlotHistogram,ImGuiCol_PlotHistogramHovered},0x549159,0x55a76a);
    set({ImGuiCol_NavWindowingHighlight,ImGuiCol_NavWindowingDimBg,ImGuiCol_ModalWindowDimBg},0x1e1f22,0x313438,.6f,.35f);
}
}
