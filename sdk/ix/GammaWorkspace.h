#pragma once
#include "Viewports/ViewportMesh.h"
#include "GammaModel.h"
#include "GammaProject.h"
#include "GammaParticles.h"
#include "Viewports/ViewportParticle.h"
#include "../xrECore/Editor/imgui_EditorEx.h"

namespace GammaSDK {
// One host, one selected document. IX owns the camera and rendering resources
// for each viewport. Only the selected form is drawn into the central dock.
class Workspace {
    struct Document {
        xr_string key;
        xr_string title;
        IViewport* viewport;
        Asset* asset;
    };
    xr_vector<Document> documents;
    IViewport* active = nullptr;
    IViewport* pending = nullptr;
    bool selectScene = false;
    IViewport* closing=nullptr;
    IViewport* releaseAfterFrame=nullptr;
    bool promptShown=false;
    enum class Choice { Wait, Save, Discard, Cancel };
    Choice closeChoice=Choice::Wait;

    void requestClose(IViewport* view) {
        if (closing || !view) return;
        if (!assetFor(view)->dirty()) { releaseAfterFrame=view; return; }
        closing=view;
        closeChoice=Choice::Wait;
        promptShown=false;
    }
    void prompt() {
        if (!closing) return;
        const char* title="Unsaved changes###gre-unsaved";
        if (!promptShown) ImGui::OpenPopup(title);
        if (!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
        promptShown=true;
        for (auto& doc : documents) if (doc.viewport==closing)
            ImGui::Text("Save changes to %s?",xr_path(doc.key).xfilename().c_str());
        if (ImGui::Button("Save")) closeChoice=Choice::Save;
        ImGui::SameLine();
        if (ImGui::Button("Discard")) closeChoice=Choice::Discard;
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) closeChoice=Choice::Cancel;
        if (closeChoice==Choice::Save && !assetFor(closing)->save()) {
            Msg("! GRE: asset save refused, keeping document open");
            closeChoice=Choice::Wait;
        }
        auto* discard=closeChoice==Choice::Save || closeChoice==Choice::Discard ? closing : nullptr;
        if (closeChoice!=Choice::Wait) {
            ImGui::CloseCurrentPopup();
            closing=nullptr;
            promptShown=false;
        }
        ImGui::EndPopup();
        if (discard) releaseAfterFrame=discard;
    }

    Asset* assetFor(IViewport* target) {
        for (auto& doc : documents) if (doc.viewport==target) return doc.asset;
        return nullptr;
    }

    bool mayClose(Document& doc) {
        if (!doc.asset || !doc.asset->dirty()) return true;
        const auto title=xr_path(doc.key).xfilename();
        const int answer=ELog.DlgMsg(mtConfirmation,mbYes|mbNo|mbCancel,"Save changes to %s?",title.c_str());
        if (answer==mrNo) return true;
        if (answer!=mrYes) return false;
        if (doc.asset->save()) return true;
        Msg("! GRE: could not save %s",doc.key.c_str());
        return false;
    }

    void select(IViewport* target) {
        if (target == active) return;
        active = target;
        UI->ViewID = active ? active->form().ViewportID : 0;
        // IX stores camera transforms per view, but renders with one device.
        UI->CurrentView().m_Camera.BuildCamera();
        UI->RedrawScene();
        // DrawVP is called every frame. Change the editor state exactly once.
        auto state = UI->GetEState();
        if (state == esEditCustom || state == esEditScene || state == esEditLibrary) {
            UI->EndEState();
            UI->BeginEState(active ? esEditCustom : esEditScene);
        }
    }

    void tabs() {
        if (UI->IsPlayInEditor()) {
            selectScene = active != nullptr;
            pending = nullptr;
            select(nullptr);
        }
        const auto& scene = UI->GeneralTabs.front();
        ImGuiTabItemFlags flags = selectScene ? ImGuiTabItemFlags_SetSelected : 0;
        if (scene.second && scene.second()) flags |= ImGuiTabItemFlags_UnsavedDocument;
        xr_string label = xr_string(*scene.first) + "###gre-scene";
        if (ImGui::BeginTabItem(label.c_str(), nullptr, flags)) {
            if (!pending) select(nullptr);
            ImGui::EndTabItem();
        }
        selectScene = false;
        IViewport* close = nullptr;
        for (auto& doc : documents) {
            bool open = true;
            const bool focus = pending == doc.viewport;
            ImGuiTabItemFlags options = focus ? ImGuiTabItemFlags_SetSelected : 0;
            if (doc.asset && doc.asset->dirty()) options |= ImGuiTabItemFlags_UnsavedDocument;
            if (ImGui::BeginTabItem(doc.title.c_str(), &open, options)) {
                if (!UI->IsPlayInEditor() && (!pending || focus)) {
                    select(doc.viewport);
                    pending = nullptr;
                }
                ImGui::EndTabItem();
            }
            if (!open) close = doc.viewport;
        }
        if (close) requestClose(close);
    }

    void remove(IViewport* view) {
        if (pending == view) pending = nullptr;
        if (active == view) {
            select(nullptr);
            selectScene = true;
        }
        const auto it = std::find_if(documents.begin(),documents.end(),
            [view](const Document& doc){ return doc.viewport == view; });
        if (it == documents.end()) return;
        auto* asset=it->asset;
        asset->unbind();
        documents.erase(it);
        xr_delete(view);
        xr_delete(asset);
    }

public:
    void finishFrame() {
        // ImGui draw commands retain the viewport texture until Present.
        if (releaseAfterFrame) remove(releaseAfterFrame);
        releaseAfterFrame=nullptr;
    }
    bool hasAsset() const { return active != nullptr; }
    void toolbar() {
        auto* asset=assetFor(active);
        if (!asset) return;
        ImGui::BeginDisabled(!asset->dirty());
        if (ImGui::Button("Save")) saveActive();
        ImGui::EndDisabled();
        ImGui::SameLine();
        asset->tools();
        ImGui::SameLine();
        if (ImGui::Button("Back to level")) selectScene=true;
    }
    bool saveActive() {
        auto* asset=assetFor(active);
        if (!asset) return false;
        if (asset->save()) return true;
        Msg("! GRE: could not save asset");
        return false;
    }
    bool canQuit() {
        if (closing) return false;
        for (auto& doc : documents) if (!mayClose(doc)) return false;
        return Scene->IfModified();
    }
    // Opt-in integration check. Exercise real tabs across successive ImGui frames.
    int verifyStep(unsigned frame, const char* object) {
        static size_t originalViews;
        static int firstId;
        static Fvector modelEye, sceneEye;
        if (frame == 3) {
            if (strstr(Core.Params,"-gamma-load-start")) {
                Msg("GRE level: static=%u objects=%d",unsigned(Scene->ObjCount(OBJCLASS_SCENEOBJECT)),Scene->ObjCount());
                if (LTools->m_LastFileName.empty() || !Scene->ObjCount(OBJCLASS_SCENEOBJECT)) return 50;
            }
            originalViews = UI->Views.size();
            sceneEye=UI->CurrentView().m_Camera.GetPosition();
            string_path file;
            FS.update_path(file, "$objects$", object);
            if (!FS.exist(file)) return 31;
            open(file);
            if (documents.size()!=1 || UI->Views.size()!=originalViews+1) return 32;
            firstId=documents.front().viewport->form().ViewportID;
            open(file);
            if (documents.size()!=1 || UI->Views.size()!=originalViews+1) return 33;
        }
        if (frame == 10) {
            if (!active || UI->ViewID!=firstId || UI->GetEState()!=esEditCustom) return 34;
            modelEye=UI->CurrentView().m_Camera.GetPosition();
            if (!modelEye.similar(EDevice->vCameraPosition)) return 47;
            if (!assetFor(active) || !assetFor(active)->verifyEdit()) return 41;
            auto& lib=RImplementation.PSLibrary;
            if (lib.FirstPED()==lib.LastPED()) return 35;
            open((xr_string(*(*lib.FirstPED())->m_Name)+".pe").c_str());
            if (documents.size()!=2 || UI->Views.size()!=originalViews+2) return 36;
        }
        if (frame == 17) {
            if (active!=documents.back().viewport || UI->ViewID==firstId) return 37;
            if (!assetFor(active)->verifyEdit()) return 43;
            auto& lib=RImplementation.PSLibrary;
            if (lib.FirstPGD()==lib.LastPGD()) return 44;
            open((xr_string(*(*lib.FirstPGD())->m_Name)+".pg").c_str());
            if (documents.size()!=3 || UI->Views.size()!=originalViews+3) return 45;
        }
        if (frame == 21) {
            if (active!=documents.back().viewport || !assetFor(active)->verifyEdit()) return 46;
            pending=documents.front().viewport;
        }
        if (frame == 24) {
            if (active!=documents.front().viewport || UI->ViewID!=firstId) return 38;
            if (!modelEye.similar(EDevice->vCameraPosition)) return 48;
            if (!assetFor(active)->dirty()) return 42;
            requestClose(active);
        }
        if (frame==25) {
            if (!promptShown || closing!=active) return 53;
            closeChoice=Choice::Cancel;
        }
        if (frame==26) {
            if (closing || active!=documents.front().viewport || !assetFor(active)->dirty()) return 54;
            requestClose(active);
        }
        if (frame==27) {
            if (!promptShown || closing!=active) return 55;
            closeChoice=Choice::Discard;
        }
        if (frame == 31) {
            if (active || UI->ViewID!=0 || UI->GetEState()!=esEditScene) return 39;
            if (!sceneEye.similar(EDevice->vCameraPosition)) return 49;
            if (strstr(Core.Params,"-gamma-load-start") && !verifyPlacement(object)) return 52;
            remove(documents.back().viewport);
            remove(documents.back().viewport);
            if (UI->Views.size()!=originalViews || !documents.empty()) return 40;
            return 0;
        }
        return -1;
    }

    // Move an actual placement through IX, then restore it before the next frame.
    // Use the complete level-object serializer, including the library reference.
    static bool verifyPlacement(const char* path) {
        xr_path ref(path);
        ref.replace_extension();
        const auto name=ref.xstring();
        for (auto* base : Scene->ListObj(OBJCLASS_SCENEOBJECT)) {
            auto* item=static_cast<CSceneObject*>(base);
            if (!item->RefCompare(name.c_str())) continue;
            const Fvector origin=item->GetPosition();
            Fvector moved=origin;
            moved.x+=1.25f;
            CInifile first("",false,false,false);
            item->NumSetPosition(moved);
            item->SaveLTX(first,"placement");
            item->NumSetPosition(origin);
            auto read=[&](CInifile& from,CSceneObject& into) {
                CMemoryWriter bytes;
                from.save_as(bytes);
                IReader buffer(bytes.pointer(),bytes.size());
                CInifile disk(&buffer);
                return into.LoadLTX(disk,"placement") && into.GammaId==item->GammaId &&
                    into.GetPosition().similar(moved,0.0002f) && into.RefCompare(item->GetReference()) &&
                    strcmp(into.GetName(),item->GetName())==0;
            };
            CSceneObject one(nullptr,nullptr),two(nullptr,nullptr);
            if (!read(first,one)) return false;
            CInifile next("",false,false,false);
            one.SaveLTX(next,"placement");
            if (!read(next,two) || !item->GetPosition().similar(origin)) return false;
            Msg("GRE native placement: reference=%s passes=2",name.c_str());
            return true;
        }
        return false;
    }

    static Workspace& get() {
        static Workspace workspace;
        return workspace;
    }
    void attach() {
        IXSetDocumentTabs([](){ get().tabs(); });
    }
    void detach() {
        IXSetDocumentTabs(nullptr);
        while (!documents.empty()) remove(documents.back().viewport);
    }
    void draw(UIRenderForm& scene) {
        if (!active || UI->IsPlayInEditor()) {
            scene.Draw();
            prompt();
            return;
        }
        active->form().Draw();
        if (auto* asset=assetFor(active)) asset->draw();
        prompt();
    }
    void open(const xr_path& path) {
        if (UI->IsPlayInEditor()) return;
        xr_string key = path.lexically_normal().string().c_str();
        xr_strlwr(key);
        for (auto& doc : documents) {
            if (doc.key == key) {
                pending = doc.viewport;
                return;
            }
        }
        IViewport* view = nullptr;
        Asset* asset = nullptr;
        const auto ext = path.extension().string();
        if (ext == ".object") {
            string_path root;
            FS.update_path(root, "$objects$", "");
            std::error_code ec;
            auto relative=std::filesystem::relative(path,root,ec);
            if (ec || relative.empty() || *relative.begin()=="..") return;
            relative.replace_extension();
            auto* mesh = new CViewportMesh;
            if (!mesh->OpenModel(path,relative.string().c_str())) {
                xr_delete(mesh);
                Msg("! GRE: unable to load object %s", key.c_str());
                return;
            }
            auto& camera=UI->Views.at(mesh->form().ViewportID).m_Camera;
            camera.SetStyle(cs3DArcBall);
            camera.ZoomExtents(mesh->object().GetBox());
            UI->CurrentView().m_Camera.BuildCamera();
            asset = new Model(mesh->object());
            view = mesh;
        } else if (ext == ".pe" || ext == ".pg") {
            xr_path particle = path;
            particle.replace_extension();
            const xr_string name = particle.xstring();
            auto* effect = ext == ".pe" ? RImplementation.PSLibrary.FindPED(name.c_str()) : nullptr;
            auto* group = ext == ".pg" ? RImplementation.PSLibrary.FindPGD(name.c_str()) : nullptr;
            if (!effect && !group) {
                Msg("! GRE: particle not found %s", key.c_str());
                return;
            }
            auto* particles = new CViewportParticle;
            auto* edit = new Particles(*particles,effect,group);
            if (!edit->initialize()) {
                xr_delete(particles);
                xr_delete(edit);
                return;
            }
            asset=edit;
            view = particles;
        } else return;
        auto& form = view->form();
        xr_strcpy(form.ViewportName, MainForm->GetRenderForm()->ViewportName);
        xr_string title = path.xfilename() + "###gre-" + xr_string::ToString((u32)form.ViewportID);
        documents.push_back({key,title,view,asset});
        pending = view;
    }
};
}
