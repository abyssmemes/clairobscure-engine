#pragma once
#include "GammaMotion.h"
#include "GammaMaterial.h"
#include "Viewports/IViewport.h"

namespace GammaSDK {
// Runtime OGF/OMF are compiled assets. Inspect them through IX's native model
// pool. Preview edits affect this visual only until the shared OMF is saved.
class ActorView final : public IViewport {
public:
    IRenderVisual* visual=nullptr;
    IKinematics* rig=nullptr;
    CKinematicsAnimated* animated=nullptr;
    unsigned poses=0;
    bool joints=false;
    int selectedBone=-1;
    bool load(const char* name) {
        visual=::Render->model_Create(name);
        if (!visual) return false;
        rig=PKinematics(visual);
        animated=PKinematicsAnimated(visual);
        return true;
    }
    ~ActorView() override {
        if (visual) ::Render->model_Delete(visual,true);
    }
    void frame() {
        auto& camera=UI->Views.at(View.ViewportID).m_Camera;
        camera.ViewBack();
        camera.ZoomExtents(visual->getVisData().box);
        camera.SetStyle(cs3DArcBall);
        UI->CurrentView().m_Camera.BuildCamera();
        UI->RedrawScene();
    }
    void Draw() override { View.Draw(); }
    void Render() override {
        if (!visual || UI->ViewID!=View.ViewportID) return;
        if (rig) { rig->CalculateBones(true); ++poses; }
        for (int priority=0;priority<4;++priority) {
            RImplementation.model_Render(visual,Fidentity,priority,false,1.f);
            RImplementation.model_Render(visual,Fidentity,priority,true,1.f);
        }
        if (rig && (joints || selectedBone>=0)) {
            EDevice->SetShader(EDevice->m_WireShader);
            RCache.set_xform_world(Fidentity);
            for (u16 i=0;i<rig->LL_BoneCount();++i) {
                if (!joints && i!=selectedBone) continue;
                Fmatrix pose=rig->LL_GetTransform(i);
                DU_impl.DrawJoint(pose.c,i==selectedBone ? 0.024f : 0.012f,i==selectedBone ? 0xffff922b : 0xffb8cee3);
                if (i==selectedBone) DU_impl.DrawObjectAxis(pose,0.12f,false);
            }
        }
    }
};

inline std::function<void(const std::string& material)> tellGame; // the running game shows a changed material at once
class ActorPreview final : public Asset {
    ActorView& view;
    MotionSettings settings;
    Material material;
    std::string trouble;
    void applySpeed() {
        if (current<0) return;
        const float speed=settings.speed(view.animated,clips[current].id);
        blends([speed](CBlend& b){ b.speed=speed; });
        UI->RedrawScene();
    }
    struct Clip { xr_string name; MotionID id; };
    xr_vector<Clip> clips;
    int current=-1;
    xr_vector<int> matches;
    void search() {
        matches.clear();
        for (int i=0;i<int(clips.size());++i)
            if (filter.PassFilter(clips[i].name.c_str())) matches.push_back(i);
    }
    ImGuiTextFilter filter;
    template<typename Fn> void blends(Fn fn) {
        auto* a=view.animated;
        if (!a) return;
        for (u32 i=0;i<MAX_PARTS;++i)
            for (u32 j=0;j<a->LL_PartBlendsCount(i);++j)
                fn(*a->LL_PartBlend(i,j));
    }
    void play(int i) {
        auto* a=view.animated;
        for (u16 p=0;p<MAX_PARTS;++p) a->LL_CloseCycle(p,u8(-1));
        a->PlayCycle(clips[i].id,false);
        current=i;
        applySpeed();
        UI->RedrawScene();
    }
    void pause(bool paused) {
        blends([paused](CBlend& b){ b.playing=!paused; });
    }
    void seek(float t) {
        pause(true);
        blends([t](CBlend& b){ b.timeCurrent=std::clamp(t,0.f,(std::max)(0.f,b.timeTotal-0.0001f)); });
        UI->RedrawScene();
    }
public:
    Material& look() { return material; }
    bool play(const std::string& name) {
        for (int i=0;i<int(clips.size());++i) if (!_stricmp(clips[i].name.c_str(),name.c_str())) { play(i); return true; }
        return false;
    }
    ActorPreview(ActorView& source,const char* name):view(source),material(history,this,name) {
        auto* a=view.animated;
        if (!a) return;
        for (u16 slot=0;slot<a->LL_MotionsSlotCount();++slot) {
            auto* motions=a->LL_Motions(slot);
            if (!motions) continue;
            for (const auto& entry:*motions) {
                MotionID id(slot,entry.second);
                if (a->LL_GetMotionDef(id)->flags & esmFX) continue;
                clips.push_back({entry.first.c_str(),id});
            }
        }
        std::sort(clips.begin(),clips.end(),[](const Clip& a,const Clip& b){return a.name<b.name;});
        search();
        int selected=-1;
        int best=-1;
        for (int i=0;i<int(clips.size());++i) {
            if (a->LL_GetMotionDef(clips[i].id)->bone_or_part!=BI_NONE) continue;
            const auto& name=clips[i].name;
            int score=0;
            if (name=="$editor") score=100;
            else if (name.find("idle")!=xr_string::npos) {
                score=1;
                if (name.find("stand")!=xr_string::npos) score=2;
                if (name.find("guard")!=xr_string::npos) score=3;
                if (name.find("norm_idle")!=xr_string::npos) score=4;
                if (name.find("idle")==0) score=5;
            }
            if (score>best) { best=score; selected=i; }
        }
        if (!clips.empty()) play((std::max)(0,selected));
    }
    bool dirty() override { return settings.dirty() || material.dirty(); }
    bool save() override {
        if (settings.dirty() && !settings.write(view.animated,true)) return false;
        if (!material.dirty()) return true;
        trouble.clear();
        if (!material.save(trouble)) return false;
        for (auto& one:material.news) if (tellGame) tellGame(one);
        material.news.clear();
        // The view shows the model with its new pictures
        // So do the things of the scene: the old model leaves the memory with its last user
        std::vector<CLE_Visual*> users;
        for (auto* one:Scene->ListObj(OBJCLASS_SPAWNPOINT)) {
            auto* v=static_cast<CSpawnPoint*>(one)->m_SpawnData.m_Visual;
            if (v && v->source && v->source->visual_name.size() && !_stricmp(*v->source->visual_name,material.name().c_str())) users.push_back(v);
        }
        for (auto* v:users) ::Render->model_Delete(v->visual,true);
        ::Render->model_Delete(view.visual,true);
        view.load(material.name().c_str());
        for (auto* v:users) v->OnChangeVisual();
        if (view.animated && current>=0) play(current);
        UI->RedrawScene();
        return true;
    }
    void tools() override {
        if (ImGui::Button("Frame model")) view.frame();
        if (current<0) return;
        CBlend* active=nullptr;
        blends([&](CBlend& b){active=&b;});
        ImGui::SameLine();
        if (ImGui::Button("Replay")) { play(current); return; }
        if (!active) return;
        ImGui::SameLine();
        if (ImGui::Button(active->playing ? "Pause" : "Play")) pause(active->playing);
        ImGui::SameLine();
        float time=active->timeCurrent;
        ImGui::SetNextItemWidth(240.f);
        if (ImGui::SliderFloat("##clip-time",&time,0,active->timeTotal,"%.2f s")) seek(time);
        if (active->playing) UI->RedrawScene();
    }
    void inspect() override {
        if (!trouble.empty()) ImGui::TextWrapped("%s",trouble.c_str());
        if (!view.rig) { material.draw(); return; }
        if (ImGui::BeginTabBar("Actor tools")) {
            if (!material.empty() && ImGui::BeginTabItem("Materials")) {
                material.draw();
                ImGui::EndTabItem();
            }
            if (!clips.empty() && ImGui::BeginTabItem("Animations")) {
                ImGui::TextUnformatted(clips[current].name.c_str());
                const auto id=clips[current].id;
                if (settings.editable(view.animated,id)) {
                    auto value=settings.speed(view.animated,id);
                    const auto prior=value;
                    ImGui::SetNextItemWidth(136);
                    if (ImGui::DragFloat("Cycle speed",&value,0.01f,0.05f,10.f,"%.2f x",ImGuiSliderFlags_AlwaysClamp)) {
                        settings.set(view.animated,id,value);
                        applySpeed();
                    }
                    if (ImGui::Button("Reset speed")) {
                        settings.reset(id);
                        applySpeed();
                    }
                    const auto speed=settings.speed(view.animated,id);
                    if (speed!=prior) history.edit(this,current,prior,speed,[this,id](float next){
                        settings.set(view.animated,id,next);
                        applySpeed();
                    },ImGui::IsAnyItemActive());
                }
                if (filter.Draw("Filter",180)) search();
                if (ImGui::BeginChild("Cycles")) {
                    ImGuiListClipper rows;
                    rows.Begin(int(matches.size()));
                    while (rows.Step()) for (int row=rows.DisplayStart;row<rows.DisplayEnd;++row) {
                        int i=matches[row];
                        ImGui::PushID(i);
                        if (ImGui::Selectable(clips[i].name.c_str(),i==current)) play(i);
                        ImGui::PopID();
                    }
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Bones")) {
                if (ImGui::Checkbox("Show joints",&view.joints)) UI->RedrawScene();
                for (u16 i=0;i<view.rig->LL_BoneCount();++i) {
                    if (ImGui::Selectable(*view.rig->LL_GetData(i).name,view.selectedBone==i)) {
                        view.selectedBone=view.selectedBone==i ? -1 : int(i);
                        UI->RedrawScene();
                    }
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    bool verifyEdit() override {
        if (!view.animated || current<0 || !view.rig || !view.poses) return false;
        seek(0.125f);
        bool moved=false;
        blends([&](CBlend& b){ moved|=(!b.playing && b.timeCurrent>0); });
        pause(false);
        Msg("GRE animated model: bones=%u clips=%u poses=%u cycle=%s",unsigned(view.rig->LL_BoneCount()),unsigned(clips.size()),view.poses,clips[current].name.c_str());
        if (!moved || !view.rig->LL_BoneCount()) return false;
        for (int i=0;i<int(clips.size());++i) {
            const auto id=clips[i].id;
            auto* def=view.animated->LL_GetMotionDef(id);
            if (def->bone_or_part!=BI_NONE || !settings.editable(view.animated,id)) continue;
            play(i);
            const auto original=def->speed;
            settings.set(view.animated,id,def->Speed()+0.25f);
            applySpeed();
            const float speed=settings.speed(view.animated,id);
            bool applied=false;
            blends([&](CBlend& b){applied|=b.speed==speed;});
            Msg("GRE motion: source=%s cycle=%s",*view.animated->LL_MotionsSlot(id.slot).id(),clips[i].name.c_str());
            Msg("GRE reload speed=%.5f expected=%.5f",def->Speed(),speed);
            if (!applied || !dirty() || !settings.write(view.animated,false) || original!=def->speed) return false;
            if (strstr(Core.Params,"-gamma-verify-save")) return save() && !dirty() && def->Speed()==speed;
            settings.reset(id);
            applySpeed();
            return !dirty() && original==def->speed;
        }
        return false;
    }
};
}
