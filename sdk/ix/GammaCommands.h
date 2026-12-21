#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace GammaSDK {
// Build from the same command and argument records used by native shortcuts.
// Only expose interactive scene actions. Internal commands can require pointers.
class Commands {
public:
    enum class Action { None, Native, Source, Shaders, Materials, Compiler, Model, Objects, Save, Level };
    struct Entry {
        std::string label;
        Action action=Action::None;
        SESubCommand* sub=nullptr;
    };
private:
    std::vector<Entry> items;
    char query[128]{};
    int index=0;
    bool requested=false;
    bool visible=false;
    static bool interactive(u32 command) {
        switch (command) {
        case COMMAND_ZOOM_EXTENTS: case COMMAND_SHOW_PROPERTIES: case COMMAND_CHANGE_ACTION:
        case COMMAND_CHANGE_AXIS: case COMMAND_TOGGLE_RENDER_WIRE: case COMMAND_TOGGLE_GRID:
        case COMMAND_GRID_SLOT_SIZE: case COMMAND_OPTIONS: case COMMAND_TOGGLE_SAFE_RECT:
        case COMMAND_INVERT_SELECTION_ALL: case COMMAND_DESELECT_ALL: case COMMAND_SELECT_ALL:
        case COMMAND_HIDE_SEL: case COMMAND_HIDE_UNSEL: case COMMAND_TOGGLE_AIMAP_VISIBILITY:
        case COMMAND_UNDO: case COMMAND_REDO: case COMMAND_COPY: case COMMAND_PASTE:
        case COMMAND_DUPLICATE: case COMMAND_SAVE: return true;
        default: return false;
        }
    }
    static bool match(const std::string& label,const char* words) {
        size_t pos=0;
        while (*words) {
            if (*words==' ') {++words;continue;}
            const auto length=strcspn(words," ");
            while (pos<label.size() && _strnicmp(label.c_str()+pos,words,length)) ++pos;
            if (pos==label.size()) return false;
            pos+=length;
            words+=length;
        }
        return true;
    }
    void collect(bool asset) {
        items.clear();
        auto add=[this](std::string label,Action action,SESubCommand* sub=nullptr) {
            if (match(label,query)) items.push_back({std::move(label),action,sub});
        };
        add("Find objects",Action::Objects);
        add("New source",Action::Source);
        add("Game model",Action::Model);
        add("Game materials",Action::Materials);
        add("Compile materials",Action::Compiler);
        add("Shaders",Action::Shaders);
        if (asset) {
            add("Save asset",Action::Save);
            add("Return to level",Action::Level);
        } else {
            for (auto* cmd:GetEditorCommands()) {
                if (!cmd || !cmd->editable || !interactive(cmd->idx)) continue;
                for (auto* sub:cmd->sub_commands) {
                    std::string label=cmd->Desc();
                    if (!sub->desc.empty()) label+=" / "+std::string(sub->desc.c_str());
                    std::replace(label.begin(),label.end(),'\\',' ');
                    add(std::move(label),Action::Native,sub);
                }
            }
        }
        std::sort(items.begin(),items.end(),[](auto& a,auto& b){return a.label<b.label;});
        index=0;
    }
public:
    bool busy() const { return requested || visible; }
    void show() { requested=true; }
    Entry draw(bool asset) {
        if (requested) {
            ImGui::OpenPopup("Commands");
            requested=false;
            query[0]=0;
            collect(asset);
        }
        Entry selected;
        ImGui::SetNextWindowSize(ImVec2(450,355),ImGuiCond_Appearing);
        visible=ImGui::BeginPopupModal("Commands",nullptr,ImGuiWindowFlags_NoResize);
        if (!visible) return selected;
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1);
        const bool enter=ImGui::InputTextWithHint("##query","Search commands",query,sizeof(query),ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::IsItemEdited()) collect(asset);
        const bool up=ImGui::IsKeyPressed(ImGuiKey_UpArrow);
        const bool down=ImGui::IsKeyPressed(ImGuiKey_DownArrow);
        if (!items.empty()) {
            index=(index+int(items.size())+int(down)-int(up))%int(items.size());
            if (enter) selected=items[index];
        }
        if (ImGui::BeginChild("##actions",ImVec2(0,-ImGui::GetFrameHeightWithSpacing()))) {
            for (int i=0;i<int(items.size());++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(items[i].label.c_str(),i==index,ImGuiSelectableFlags_NoAutoClosePopups)) selected=items[i];
                if (i==index && (up || down || ImGui::IsWindowAppearing())) ImGui::SetScrollHereY();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape) || selected.action!=Action::None) {
            ImGui::CloseCurrentPopup();
            visible=false;
        }
        ImGui::EndPopup();
        return selected;
    }
    bool check() {
        xr_strcpy(query,"zo sel");
        collect(false);
        if (items.size()!=1 || !items[0].sub || items[0].sub->parent->idx!=COMMAND_ZOOM_EXTENTS ||
            !items[0].sub->p0.IsInteger() || u32(items[0].sub->p0)!=1) return false;
        collect(true);
        if (!items.empty()) return false;
        xr_strcpy(query,"FIND obj");
        collect(true);
        return items.size()==1 && items[0].action==Action::Objects;
    }
};
}