#pragma once
#include "Viewports/ViewportMesh.h"
#include "GammaModel.h"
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
        Model* model;
    };
    xr_vector<Document> documents;
    IViewport* active = nullptr;
    IViewport* pending = nullptr;
    bool selectScene = false;

    Model* modelFor(IViewport* target) {
        for (auto& doc : documents) if (doc.viewport==target) return doc.model;
        return nullptr;
    }

    bool mayClose(Document& doc) {
        if (!doc.model || !doc.model->dirty()) return true;
        const auto title=xr_path(doc.key).xfilename();
        const int answer=ELog.DlgMsg(mtConfirmation,mbYes|mbNo|mbCancel,"Save changes to %s?",title.c_str());
        if (answer==mrNo) return true;
        if (answer!=mrYes) return false;
        if (doc.model->save()) return true;
        Msg("! GRE: could not save %s",doc.key.c_str());
        return false;
    }

    void select(IViewport* target) {
        if (target == active) return;
        active = target;
        UI->ViewID = active ? active->form().ViewportID : 0;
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
            if (doc.model && doc.model->dirty()) options |= ImGuiTabItemFlags_UnsavedDocument;
            if (ImGui::BeginTabItem(doc.title.c_str(), &open, options)) {
                if (!UI->IsPlayInEditor() && (!pending || focus)) {
                    select(doc.viewport);
                    pending = nullptr;
                }
                ImGui::EndTabItem();
            }
            if (!open && mayClose(doc)) close = doc.viewport;
        }
        if (close) remove(close);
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
        xr_delete(it->model);
        documents.erase(it);
        xr_delete(view);
    }

public:
    bool hasAsset() const { return active != nullptr; }
    bool saveActive() {
        auto* model=modelFor(active);
        if (!model) return false;
        if (model->save()) return true;
        Msg("! GRE: could not save asset");
        return false;
    }
    bool canQuit() {
        for (auto& doc : documents) if (!mayClose(doc)) return false;
        return Scene->IfModified();
    }
    // Opt-in integration check. Exercise real tabs across successive ImGui frames.
    int verifyStep(unsigned frame, const char* object) {
        static size_t originalViews;
        static int firstId;
        if (frame == 3) {
            originalViews = UI->Views.size();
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
            if (!modelFor(active) || !modelFor(active)->verifyEdit()) return 41;
            auto& lib=RImplementation.PSLibrary;
            if (lib.FirstPED()==lib.LastPED()) return 35;
            open((xr_string(*(*lib.FirstPED())->m_Name)+".pe").c_str());
            if (documents.size()!=2 || UI->Views.size()!=originalViews+2) return 36;
        }
        if (frame == 17) {
            if (active!=documents.back().viewport || UI->ViewID==firstId) return 37;
            pending=documents.front().viewport;
        }
        if (frame == 24) {
            if (active!=documents.front().viewport || UI->ViewID!=firstId) return 38;
            if (!modelFor(active)->dirty()) return 42;
            remove(active);
        }
        if (frame == 31) {
            if (active || UI->ViewID!=0 || UI->GetEState()!=esEditScene) return 39;
            remove(documents.back().viewport);
            if (UI->Views.size()!=originalViews || !documents.empty()) return 40;
            return 0;
        }
        return -1;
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
            return;
        }
        active->form().Draw();
        if (auto* model=modelFor(active)) model->draw();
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
        Model* model = nullptr;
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
            model = new Model(mesh->object());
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
            if (effect) particles->OpenModel(effect);
            else particles->OpenModel(group);
            view = particles;
        } else return;
        auto& form = view->form();
        xr_strcpy(form.ViewportName, MainForm->GetRenderForm()->ViewportName);
        xr_string title = path.xfilename() + "###gre-" + xr_string::ToString((u32)form.ViewportID);
        documents.push_back({key,title,view,model});
        pending = view;
    }
};
}
