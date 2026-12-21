#pragma once
namespace GammaSDK {
// Called inside the existing ImGui host window. Set up only the empty initial
// dockspace. Saved splits and custom tab arrangements belong to the user.
inline void initialLayout(ImGuiID dock) {
    static bool inspected=false;
    if (inspected) return;
    inspected=true;
    auto* root=ImGui::DockBuilderGetNode(dock);
    if (root && (root->IsSplitNode() || !root->Windows.empty())) return;
    if (!root) ImGui::DockBuilderAddNode(dock,ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dock,ImGui::GetContentRegionAvail());
    ImGuiID middle=dock,left,right,bottom,tools;
    ImGui::DockBuilderSplitNode(middle,ImGuiDir_Left,0.18f,&left,&middle);
    ImGui::DockBuilderSplitNode(middle,ImGuiDir_Right,0.25f,&right,&middle);
    ImGui::DockBuilderSplitNode(middle,ImGuiDir_Down,0.26f,&bottom,&middle);
    ImGui::DockBuilderSplitNode(left,ImGuiDir_Down,0.54f,&tools,&left);
    for (auto name : {"Edit Mode","Object List"}) ImGui::DockBuilderDockWindow(name,left);
    for (auto name : {"Object Tools","Edit Group Items","Snap List"}) ImGui::DockBuilderDockWindow(name,tools);
    for (auto name : {"Properties","World Properties","Asset"}) ImGui::DockBuilderDockWindow(name,right);
    for (auto name : {"Content Browser","Log"}) ImGui::DockBuilderDockWindow(name,bottom);
    ImGui::DockBuilderDockWindow("Render##0",middle);
    ImGui::DockBuilderFinish(dock);
}
}
