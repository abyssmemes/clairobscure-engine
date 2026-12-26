#pragma once
#include "Viewports/ViewportMesh.h"
#include "GammaModel.h"
#include "GammaProject.h"
#include "GammaText.h"
#include "GammaBlueprint.h"
#include "GammaInterface.h"
#include "GammaTimeline.h"
#include "GammaMixer.h"
#include "GammaGraphCompiler.h"
#include "GammaCommands.h"
#include "GammaWeatherFields.h"
#include "GammaReimport.h"
#include "GammaPrefabCheck.h"
#include "GammaCompiler.h"
#include "GammaGameMaterials.h"
#include "GammaShaders.h"
#include "GammaActor.h"
#include "GammaGame.h"
#include "GammaCatalog.h"
#include "GammaImport.h"
#include "GammaSceneSync.h"
#include "GammaParticles.h"
#include "Viewports/ViewportParticle.h"
#include "../xrECore/Editor/imgui_EditorEx.h"

namespace GammaSDK {
void shutdownGame();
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
    Asset* active = nullptr;
    Asset* pending = nullptr;
    bool selectScene = false;
    std::string replaced; // a page that gives its place to the copy in the project
    struct { std::string name; int line=0; std::string mark; } wanted;
    Asset* closing=nullptr;
    Asset* releaseAfterFrame=nullptr;
    bool promptShown=false;
    bool choosingVisual=false;
    enum class Page { None, Selection, Thing, World, Weather };
    Page requestedPage=Page::None;
    Page currentPage=Page::None;
    Asset* inspected=nullptr;
    Commands commands;
    bool findPending=false;
    void commandDialog() {
        if (findPending && !active) {
            UIObjectList::Search();
            findPending=false;
        }
        auto entry=commands.draw(active!=nullptr);
        using Action=Commands::Action;
        switch (entry.action) {
        case Action::Native:
            if (!active && !Scene->locked() && entry.sub)
                ExecCommand(entry.sub->parent->idx,entry.sub->p0,entry.sub->p1);
            break;
        case Action::Source: createText(); break;
        case Action::Model: chooseVisual(); break;
        case Action::Materials: openMaterials(); break;
        case Action::Compiler: openCompiler(); break;
        case Action::Shaders: openShaders(); break;
        case Action::Objects: findObjects(); break;
        case Action::Level: selectScene=true; pending=nullptr; break;
        case Action::Save: if (active) saveActive(); break;
        default: break;
        }
    }
    bool newText=false;
    int textKind=0,textExample=-1;
    char textName[64]{};
    void textDialog() {
        if (newText) {
            ImGui::OpenPopup("New source");
            newText=false;
            textName[0]=0;
        }
        if (!ImGui::BeginPopupModal("New source",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Combo("Type",&textKind,"Lua script (.script)\0Configuration (.ltx)\0Gameplay Blueprint (.grbp)\0Interface (.xml)\0");
        if (textKind==2) {
            // A graph may begin with a ready one
            const auto& ready=Blueprint::examples();
            if (textExample>=int(ready.size())) textExample=-1;
            if (ImGui::BeginCombo("Example",textExample<0?"Empty":ready[textExample].first.c_str(),ImGuiComboFlags_HeightLarge)) {
                if (ImGui::Selectable("Empty",textExample<0)) textExample=-1;
                for (int i=0;i<int(ready.size());++i) {
                    if (ImGui::Selectable(ready[i].first.c_str(),i==textExample)) textExample=i;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",ready[i].second.c_str());
                }
                ImGui::EndCombo();
            }
            if (textExample>=0) ImGui::TextDisabled("%s",ready[textExample].second.c_str());
        }
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter=ImGui::InputTextWithHint("Name","lowercase_name",textName,sizeof(textName),ImGuiInputTextFlags_EnterReturnsTrue);
        const bool ok=!(textKind==3?Interface::destination(textName):textKind==2?Blueprint::destination(textName):TextDocument::destination(textName,textKind==0)).empty();
        ImGui::BeginDisabled(!ok);
        if ((ImGui::Button("Create") || enter) && ok) {
            const auto path=textKind==3?Interface::create(textName):textKind==2?Blueprint::create(textName,textExample<0?"":Blueprint::examples()[textExample].first):TextDocument::create(textName,textKind==0);
            if (!path.empty()) {
                open(path.string().c_str());
                ImGui::CloseCurrentPopup();
            } else Msg("! GRE cannot create source %s",textName);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    enum class Choice { Wait, Save, Discard, Cancel };
    Choice closeChoice=Choice::Wait;

    void requestClose(Asset* view) {
        if (closing || !view) return;
        if (!view->dirty()) { releaseAfterFrame=view; return; }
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
        for (auto& doc : documents) if (doc.asset==closing)
            ImGui::Text("Save changes to %s?",xr_path(doc.key).xfilename().c_str());
        if (ImGui::Button("Save")) closeChoice=Choice::Save;
        ImGui::SameLine();
        if (ImGui::Button("Discard")) closeChoice=Choice::Discard;
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) closeChoice=Choice::Cancel;
        if (closeChoice==Choice::Save && !closing->save()) {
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

    IViewport* viewFor(Asset* target) {
        for (auto& doc : documents) if (doc.asset==target) return doc.viewport;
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

    void select(Asset* target) {
        if (target == active) return;
        active = target;
        requestedPage=Page::Selection;
        auto* current=viewFor(active);
        UI->ViewID = current ? current->form().ViewportID : 0;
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
        Asset* close = nullptr;
        for (auto& doc : documents) {
            bool open = true;
            const bool focus = pending == doc.asset;
            ImGuiTabItemFlags options = focus ? ImGuiTabItemFlags_SetSelected : 0;
            if (doc.asset && doc.asset->dirty()) options |= ImGuiTabItemFlags_UnsavedDocument;
            if (ImGui::BeginTabItem(doc.title.c_str(), &open, options)) {
                if (!UI->IsPlayInEditor() && (!pending || focus)) {
                    select(doc.asset);
                    pending = nullptr;
                }
                ImGui::EndTabItem();
            }
            if (!open) close = doc.asset;
        }
        if (!replaced.empty()) {
            const auto old=std::find_if(documents.begin(),documents.end(),[&](const Document& d){ return d.key==replaced.c_str(); });
            if (old==documents.end()) replaced.clear();
            else if (active!=old->asset && !pending) { close=old->asset; replaced.clear(); } // the copy is in front already
        }
        if (close) requestClose(close);
    }
    // A script named by the running game. The own one of the project is opened to be changed, any other only to look at.
    void script(const std::string& name,const std::string& path,int line,const std::string& mark) {
        namespace fs=std::filesystem;
        if (name.empty() || name.find("..")!=std::string::npos || fs::path(name).has_root_path()) return;
        std::error_code error;
        // A built blueprint: its node is shown, not the text
        const auto stem=fs::path(name).stem().string();
        const auto drawn=BP::sources()/((stem.size()>3?stem.substr(3):stem)+".grbp");
        if (!stem.compare(0,3,"bp_") && fs::exists(drawn,error)) {
            open(xr_path(drawn.string().c_str()));
            xr_string key=drawn.lexically_normal().string().c_str();
            xr_strlwr(key);
            for (auto& doc:documents) if (doc.key==key) static_cast<Blueprint*>(doc.asset)->show(BP::nodeAt(BP::target(drawn),line));
            return;
        }
        const auto own=fs::current_path(error)/"gamedata"/"scripts"/name;
        std::string key;
        if (fs::exists(own,error)) {
            const xr_path file(own.string().c_str());
            open(file);
            xr_string plain=file.lexically_normal().string().c_str();
            xr_strlwr(plain);
            key=plain.c_str();
        } else {
            key="look:"+name;
            const auto known=std::find_if(documents.begin(),documents.end(),[&](const Document& d){ return d.key==key.c_str(); });
            if (known!=documents.end()) pending=known->asset;
            else {
                std::string bytes;
                std::ifstream input(path,std::ios::binary);
                if (!path.empty() && input) bytes.assign(std::istreambuf_iterator<char>(input),{});
                else {
                    string_path place; // the game reads its own set, the editor another
                    FS.update_path(place,"$game_data$",("scripts\\"+name).c_str());
                    if (!FS.exist(place)) FS.update_path(place,"$game_scripts$",name.c_str());
                    if (auto* r=FS.exist(place)?FS.r_open(place):nullptr) {
                        bytes.assign(static_cast<const char*>(r->pointer()),r->elapsed());
                        FS.r_close(r);
                    }
                }
                auto* view=new TextDocument;
                if (bytes.empty() || !view->look(name,bytes)) { xr_delete(view); Msg("! GRE: no text of %s",name.c_str()); return; }
                view->adopt=[this,name,key,line,mark,bytes]() {
                    std::error_code bad;
                    const auto file=std::filesystem::current_path(bad)/"gamedata"/"scripts"/name;
                    std::filesystem::create_directories(file.parent_path(),bad);
                    std::string text;
                    for (size_t i=0;i<bytes.size();++i) if (bytes[i]!='\r') { if (bytes[i]=='\n') text+='\r'; text+=bytes[i]; }
                    if (std::filesystem::exists(file,bad)) return;
                    std::ofstream out(file,std::ios::binary);
                    if (!out.write(text.data(),text.size())) return;
                    out.close();
                    replaced=key;
                    wanted={name,line,mark};
                };
                documents.push_back({key.c_str(),(name+"###gre-look-"+name).c_str(),nullptr,view});
                pending=view;
            }
        }
        for (auto& doc:documents) if (doc.key==key.c_str()) static_cast<TextDocument*>(doc.asset)->jump(line,mark);
    }

    void remove(Asset* view) {
        if (pending == view) pending = nullptr;
        if (active == view) {
            select(nullptr);
            selectScene = true;
        }
        const auto it = std::find_if(documents.begin(),documents.end(),
            [view](const Document& doc){ return doc.asset == view; });
        if (it == documents.end()) return;
        auto* viewport=it->viewport;
        auto* asset=it->asset;
        asset->unbind();
        documents.erase(it);
        if (viewport) xr_delete(viewport);
        xr_delete(asset);
    }

public:
    // Requests from outside must not act while a dialog or worker owns the scene.
    std::string busy() const {
        if (UI->IsPlayInEditor()) return "The game is running";
        if (Scene->locked()) return "The scene is locked";
        if (closing || newText || commands.busy() || ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup))
            return "A dialog is open in the editor";
        if (LTools->IsCompilerRunning() || LTools->IsGameRunning()) return "The level is being built";
        return {};
    }
    void showScene() { selectScene=true; pending=nullptr; }
    bool opening() const { return pending!=nullptr; }
    nlohmann::json describe() const {
        auto list=nlohmann::json::array();
        for (const auto& doc:documents) list.push_back({{"file",doc.key.c_str()},
            {"active",doc.asset==active},{"unsaved",doc.asset->dirty()}});
        return list;
    }
    bool ready(bool saved=true) const {
        if (playing() || UI->IsPlayInEditor() || Scene->locked() || active || closing ||
            LTools->IsCompilerRunning() || LTools->IsGameRunning()) return false;
        if (saved && Scene->IsUnsaved()) { Msg("! GRE Play: unsaved level"); return false; }
        for (const auto& doc:documents) if (doc.asset->dirty()) {
            Msg("! GRE Play: unsaved asset %s",doc.title.c_str());
            return false;
        }
        return true;
    }
    bool compile(const char* mode) {
        unsigned count=0;
        return ready() && BP::build(count) && LTools->GammaCompile(mode,Project::get().currentRegion());
    }
    void compileMenu() {
        ImGui::BeginDisabled(playing() || LTools->IsCompilerRunning() || LTools->IsGameRunning() ||
            Scene->IsUnsaved() || !Project::get().currentRegion());
        if (ImGui::MenuItem("Build level")) compile("build");
        if (ImGui::MenuItem("Build with lighting")) compile("light");
        if (ImGui::MenuItem("Build with new paths")) compile("ways");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("For a game of your own, after the walking map was found anew: makes the graph of the location too");
        if (ImGui::MenuItem("Verify level")) compile("verify");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(playing() || LTools->IsCompilerRunning() || LTools->IsGameRunning() || !Project::get().currentRegion());
        if (ImGui::MenuItem("Find where people walk")) {
            nlohmann::json reply;
            std::string error;
            Ways::find(reply,error);
            Catalog::get().say(error.empty()?std::to_string(reply["cells"].get<size_t>())+" cells to walk on. Save the level and build it with new paths":error);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The walking map is made anew from the start points of players");
        ImGui::EndDisabled();
        ImGui::Separator();
    }
    // The game gets the scene as it is now, saved or not
    bool play() {
        // The game runs what is drawn and written now, as in Godot
        for (auto& doc:documents) if (doc.asset->dirty() && !viewFor(doc.asset)) doc.asset->save();
        if (!ready(false)) return false;
        const auto* region=Project::get().playRegion();
        if (!region) return false;
        openGame()->start(region);
        return true;
    }
    // The page of the running game, one for the whole editor
    GameView* openGame() {
        for (auto& doc:documents) if (doc.key=="game") { pending=doc.asset; return static_cast<GameView*>(doc.asset); }
        auto* view=new GameView;
        view->level_(Project::get().currentRegion());
        documents.push_back({"game","Game###gre-game-view",nullptr,view});
        pending=view;
        return view;
    }
    void finishFrame() {
        if (!wanted.name.empty()) {
            const auto now=wanted;
            wanted={};
            script(now.name,"",now.line,now.mark);
        }
        for (auto& doc:documents) if (doc.key=="game") {
            auto* view=static_cast<GameView*>(doc.asset);
            view->tick();
            if (doc.asset!=active) view->hide();
        }
        Properties::get().tick();
        sceneSync.tick(Catalog::get().carrying());
        if (!Catalog::get().carrying() && !Scene->locked() && !LTools->IsCompilerRunning()) Importer::get().tick();
        if (!ImGui::IsAnyItemActive()) history.endDrag();
        // ImGui draw commands retain the viewport texture until Present.
        if (!changedShaders.empty()) {
            auto refresh=[](auto& surfaces) {
                for (auto* surface:surfaces) {
                    auto* name=surface->_ShaderName();
                    if (name && changedShaders.count(name)) surface->OnDeviceDestroy();
                }
            };
            std::set<CEditableObject*> references;
            for (auto* base:Scene->ListObj(OBJCLASS_SCENEOBJECT)) {
                auto* object=static_cast<CSceneObject*>(base)->GetReference();
                if (object && references.insert(object).second) refresh(object->Surfaces());
            }
            for (auto& doc:documents) if (doc.asset->compilerShader())
                refresh(static_cast<Model*>(doc.asset)->surfaces());
            changedShaders.clear();
            UI->RedrawScene();
        }
        if (releaseAfterFrame) remove(releaseAfterFrame);
        releaseAfterFrame=nullptr;
        if (!UI->IsPlayInEditor() && !closing && !Scene->locked() &&
            !LTools->IsCompilerRunning() && !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive()) {
            reimport.drain(!active && UI->GetEState()==esEditScene && MainForm->GetPropertiesForm()->PropUpdateIsCompleted,
                [this](const fs::path& path,fs::file_time_type time) {
                    if (!_wcsicmp(path.extension().c_str(),L".grw")) {
                        for (auto& item:environment.drafts) {
                            auto& state=item.second;
                            if (_wcsicmp(path.c_str(),item.first.c_str()) || time==state.stamp) continue;
                            if (state.modified() || !state.load(path))
                                Msg("! GRE reimport: weather draft preserved");
                            else { history.forget(&state); Msg("GRE reimport: weather updated"); }
                        }
                    } else for (auto& doc:documents) doc.asset->changedOnDisk(path,time);
                });
        }
    }
    void showWeather() { requestedPage=Page::Weather; }
    void showWorld() { requestedPage=Page::World; }
    void showThing() { requestedPage=Page::Thing; }
    void inspector(UILPropertiesForm& form) {
        if (requestedPage!=Page::None) {
            form.Open();
            ImGui::SetNextWindowFocus();
        }
        inspected=nullptr;
        currentPage=Page::None;
        form.Draw();
    }
    // Graphs of the thing that is chosen in the scene, as components of Unreal and scripts of Godot
    struct Bound { std::string kind,name; std::filesystem::path file; };
    std::vector<Bound> bound;
    ULONGLONG nextBound=0;
    void blueprints() {
        CSpawnPoint* point=nullptr;
        for (auto* object:Scene->ListObj(OBJCLASS_SPAWNPOINT)) if (object->Selected()) {
            if (point) return;
            point=smart_cast<CSpawnPoint*>(object);
        }
        if (!point || !point->m_SpawnData.Valid()) return;
        const std::string name=point->GetName(),section=point->m_SpawnData.m_Data->name();
        if (GetTickCount64()>nextBound) {
            nextBound=GetTickCount64()+2000;
            bound.clear();
            std::error_code error;
            for (std::filesystem::directory_iterator it(BP::sources(),error),end;!error && it!=end;it.increment(error)) {
                BP::Graph graph;
                if (it->path().extension()==".grbp" && BP::Graph::read(it->path(),graph)) bound.push_back({graph.kind,graph.name,it->path()});
            }
        }
        std::filesystem::path wanted;
        ImGui::SeparatorText("Blueprints");
        for (auto& b:bound) if (b.kind=="name" && b.name==name || b.kind=="section" && b.name==section) {
            if (ImGui::Button(b.file.stem().string().c_str())) wanted=b.file;
            ImGui::SameLine();
            ImGui::TextDisabled(b.kind=="name"?"this one":"every %s",section.c_str());
        }
        if (ImGui::Button("Add blueprint")) ImGui::OpenPopup("##attach");
        if (ImGui::BeginPopup("##attach")) {
            if (ImGui::MenuItem("For this one")) wanted=Blueprint::attach(name,section,false);
            if (ImGui::MenuItem(("For every "+section).c_str())) wanted=Blueprint::attach(name,section,true);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Properties of its kind")) Catalog::get().inspect(section);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s: they are the same for all of them",section.c_str());
        ImGui::Separator();
        if (!wanted.empty()) { nextBound=0; open(xr_path(wanted.string().c_str())); }
    }
    void inspect(bool ready) {
        if (!ImGui::BeginTabBar("##gre-inspector")) return;
        auto tab=[this](const char* name,Page page) {
            const bool show=ImGui::BeginTabItem(name,nullptr,requestedPage==page?ImGuiTabItemFlags_SetSelected:0);
            if (show) {
                currentPage=page;
                if (requestedPage==page) requestedPage=Page::None;
            }
            return show;
        };
        if (tab(active?"Asset###selection":"Selection###selection",Page::Selection)) {
            if (active) {
                inspected=active;
                ImGui::PushID(active);
                active->inspect();
                ImGui::PopID();
            } else if (ready) {
                blueprints();
                LTools->GetProperties()->Draw();
            }
            ImGui::EndTabItem();
        }
        if (Properties::get().shown() && tab("Thing",Page::Thing)) {
            Properties::get().draw();
            ImGui::EndTabItem();
        }
        if (tab("World",Page::World)) {
            if (ready) LTools->GetWorldProperties()->Draw();
            ImGui::EndTabItem();
        }
        if (tab("Weather",Page::Weather)) {
            drawWeatherProperties();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    bool usesViewport() { return viewFor(active)!=nullptr; }
    bool hasAsset() const { return active != nullptr; }
    void toolbar() {
        auto* asset=active;
        if (!asset) return;
        ImGui::BeginDisabled(!asset->dirty());
        if (ImGui::Button("Save")) saveActive();
        ImGui::EndDisabled();
        ImGui::SameLine();
        asset->tools();
        if (asset->compilerShader()) {
            ImGui::SameLine();
            if (ImGui::Button("Shaders")) ImGui::OpenPopup("##surface-shader");
            if (ImGui::BeginPopup("##surface-shader")) {
                for (auto* surface:static_cast<Model*>(asset)->surfaces()) {
                    ImGui::PushID(surface);
                    const char* name=surface->_ShaderName();
                    if (ImGui::MenuItem(surface->_Name(),name)) openShaders(name);
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Game materials")) ImGui::OpenPopup("##surface-game");
            if (ImGui::BeginPopup("##surface-game")) {
                for (auto* surface:static_cast<Model*>(asset)->surfaces()) {
                    ImGui::PushID(surface);
                    const char* name=surface->_GameMtlName();
                    if (ImGui::MenuItem(surface->_Name(),name)) openMaterials(name);
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Compile materials")) ImGui::OpenPopup("##surface-compiler");
            if (ImGui::BeginPopup("##surface-compiler")) {
                for (auto* surface:static_cast<Model*>(asset)->surfaces()) {
                    ImGui::PushID(surface);
                    const char* shader=surface->_ShaderXRLCName();
                    if (ImGui::MenuItem(surface->_Name(),shader)) openCompiler(shader);
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Back to level")) selectScene=true;
    }
    bool saveActive() {
        auto* asset=active;
        if (!asset) return false;
        if (asset->save()) {
            for (auto& doc:documents) if (doc.asset==asset) GameView::saved(std::filesystem::path(doc.key.c_str()));
            return true;
        }
        Msg("! GRE: could not save asset");
        return false;
    }
    bool canQuit() {
        if (closing || LTools->GammaStatus==STILL_ACTIVE) return false;
        for (auto& doc : documents) if (!mayClose(doc)) return false;
        return environment.canQuit() && Scene->IfModified();
    }
    // Opt-in integration check. Exercise real tabs across successive ImGui frames.
    int verifyStep(unsigned frame, const char* object) {
        const bool writing=strstr(Core.Params,"-gamma-verify-save")!=nullptr;
        if (strstr(Core.Params,"-gamma-verify-commands")) {
            auto& io=ImGui::GetIO();
            if (frame==3) {
                SDL_KeyboardEvent key{};
                key.scancode=SDL_SCANCODE_P;
                key.mod=SDL_KMOD_CTRL | SDL_KMOD_SHIFT;
                if (!commandKey(key) || !commands.busy()) return 81;
            }
            if (frame==6) io.AddInputCharactersUTF8("game mat");
            if (frame==9) io.AddKeyEvent(ImGuiKey_Enter,true);
            if (frame==10) io.AddKeyEvent(ImGuiKey_Enter,false);
            if (frame==13) {
                if (commands.busy() || !active || documents.size()!=1 ||
                    documents.front().key!=GAMEMTL_FILENAME || active!=documents.front().asset) return 82;
                Msg("GRE commands: opened Game materials from search");
                return 0;
            }
            return -1;
        }
        if (frame==3 && strstr(Core.Params,"-gamma-load-start")) {
            Msg("GRE level: static=%u objects=%d",unsigned(Scene->ObjCount(OBJCLASS_SCENEOBJECT)),Scene->ObjCount());
            if (LTools->m_LastFileName.empty() || !Scene->ObjCount(OBJCLASS_SCENEOBJECT)) return 50;
        }
        if (strstr(Core.Params,"-gamma-verify-text")) {
            if (frame==3) {
                std::error_code ec;
                const auto dir=fs::current_path(ec);
                const auto allowed=std::getenv("GRE_SAVE_CHECK");
                const auto file=dir/"gamedata"/"scripts"/"loadscreen.script";
                if (ec || !allowed || dir!=fs::path(allowed) || fs::canonical(file,ec)!=file || ec ||
                    dir.filename()!="project" || !sdkTestFolder(dir.parent_path())) return 68;
                if (!TextDocument::create("loadscreen",true).empty() ||
                    !TextDocument::create("../outside",false).empty() ||
                    !TextDocument::destination("con",false).empty()) return 79;
                if (!fs::exists(dir/"gamedata"/"configs"/"loadscreen.ltx") &&
                    TextDocument::create("loadscreen",false).empty()) return 79;
                open(file.string().c_str());
                open(file.string().c_str());
                if (documents.size()!=1) return 77;
            }
            if (frame==6 && (!active || usesViewport() || !active->verifyEdit() || !active->dirty() ||
                !active->save() || active->dirty())) return 78;
            if (frame==9 && !static_cast<TextDocument*>(active)->verifyConflict(reimport)) return 88;
            return frame==10 ? 0 : -1;
        }
        if (strstr(Core.Params,"-gamma-verify-inspector")) {
            if (frame==2) showWorld();
            if (frame==5) {
                if (currentPage!=Page::World) return 84;
                showWeather();
            }
            if (frame==9) {
                if (currentPage!=Page::Weather || !environment.selected) return 85;
                string_path file;
                FS.update_path(file,"$objects$",object);
                open(file);
            }
            if (frame==13) {
                if (!active || inspected!=active || currentPage!=Page::Selection) return 86;
                selectScene=true;
            }
            if (frame==17) {
                if (active || inspected || currentPage!=Page::Selection) return 87;
                Msg("GRE inspector: world, weather, mesh, selection verified");
                return 0;
            }
            return -1;
        }
        static size_t originalViews;
        static int firstId;
        static Fvector modelEye, sceneEye;
        const bool checkBuild=strstr(Core.Params,"-gamma-verify-build")!=nullptr;
        const unsigned last=strstr(Core.Params,"-gamma-verify-actor")?40:31;
        if (checkBuild && frame>last) {
            if (frame==last+1) {
                if (!compile("verify") || play() || compile("verify")) return 66;
                return -1;
            }
            if (LTools->IsCompilerRunning()) return -1;
            if (LTools->GammaStatus!=0) return 67;
            return 0;
        }
        if (frame == 3) {
            originalViews = UI->Views.size();
            sceneEye=UI->CurrentView().m_Camera.GetPosition();
            string_path file;
            FS.update_path(file, "$objects$", object);
            if (!FS.exist(file)) return 31;
            if (writing) {
                std::error_code ec;
                const auto dir=fs::current_path(ec);
                const auto allowed=std::getenv("GRE_SAVE_CHECK");
                if (ec || !allowed || dir!=fs::path(allowed) || fs::canonical(dir,ec)!=dir || ec ||
                    dir.filename()!="project" || !sdkTestFolder(dir.parent_path()) ||
                    !Project::get().currentRegion() ||
                    fs::canonical(file,ec)!=dir/"rawdata"/"objects"/object || ec) return 68;
            }
            open(file);
            if (documents.size()!=1 || UI->Views.size()!=originalViews+1) return 32;
            firstId=documents.front().viewport->form().ViewportID;
            open(file);
            if (documents.size()!=1 || UI->Views.size()!=originalViews+1) return 33;
        }
        if (frame==5) {
            if (active!=documents.front().asset || !active->compilerShader()) return 71;
            auto& surfaces=static_cast<Model*>(active)->surfaces();
            if (surfaces.empty()) return 72;
            openShaders(surfaces.front()->_ShaderName());
            openShaders(surfaces.front()->_ShaderName());
            if (documents.size()!=2 || UI->Views.size()!=originalViews+1) return 75;
        }
        if (frame==7) {
            if (active!=documents.back().asset || !active->verifyEdit()) return 76;
            const auto* material=static_cast<Model*>(documents.front().asset)->surfaces().front()->_GameMtlName();
            openMaterials(material);
            openMaterials(material);
            if (documents.size()!=3 || UI->Views.size()!=originalViews+1) return 73;
        }
        if (frame==9) {
            if (active!=documents.back().asset || !active->verifyEdit()) return 74;
            pending=documents.front().asset;
        }
        if (frame == 11) {
            if (!active || UI->ViewID!=firstId || UI->GetEState()!=esEditCustom) return 34;
            modelEye=UI->CurrentView().m_Camera.GetPosition();
            if (!modelEye.similar(EDevice->vCameraPosition)) return 47;
            if (!active || !active->verifyEdit()) return 41;
            openCompiler(active->compilerShader());
            openCompiler(active->compilerShader());
            if (documents.size()!=4 || UI->Views.size()!=originalViews+1) return 56;
        }
        if (frame==13) {
            if (active!=documents.back().asset || viewFor(active) || !active->verifyEdit()) return 57;
            auto* material=active;
            auto* mesh=documents.front().asset;
            if (!travel(false) || active!=material || material->dirty() || !mesh->dirty()) return 90;
            if (!travel(false) || active!=mesh || mesh->dirty()) return 91;
            if (!travel(true) || active!=mesh || !mesh->dirty()) return 92;
            if (!travel(true) || active!=material || !material->dirty()) return 93;
            Msg("GRE history: model and material undo/redo verified");
            auto& lib=RImplementation.PSLibrary;
            if (lib.FirstPED()==lib.LastPED()) return 35;
            open((xr_string(*(*lib.FirstPED())->m_Name)+".pe").c_str());
            if (documents.size()!=5 || UI->Views.size()!=originalViews+2) return 36;
        }
        if (frame == 17) {
            if (active!=documents.back().asset || UI->ViewID==firstId) return 37;
            if (!active->verifyEdit()) return 43;
            auto& lib=RImplementation.PSLibrary;
            if (lib.FirstPGD()==lib.LastPGD()) return 44;
            open((xr_string(*(*lib.FirstPGD())->m_Name)+".pg").c_str());
            if (documents.size()!=6 || UI->Views.size()!=originalViews+3) return 45;
        }
        if (frame == 21) {
            if (active!=documents.back().asset || !active->verifyEdit()) return 46;
            pending=documents.front().asset;
        }
        if (frame == 24) {
            if (active!=documents.front().asset || UI->ViewID!=firstId) return 38;
            if (!modelEye.similar(EDevice->vCameraPosition)) return 48;
            if (!active->dirty()) return 42;
            requestClose(active);
        }
        if (frame==25) {
            if (!promptShown || closing!=active) return 53;
            closeChoice=Choice::Cancel;
        }
        if (frame==26) {
            if (closing || active!=documents.front().asset || !active->dirty()) return 54;
            requestClose(active);
        }
        if (frame==27) {
            if (!promptShown || closing!=active) return 55;
            closeChoice=writing ? Choice::Save : Choice::Discard;
        }
        if (frame==28 && strstr(Core.Params,"-gamma-verify-hierarchy")) {
            if (!commands.check()) return 80;
            Msg("GRE commands: scoped search and native zoom argument verified");
            findObjects();
        }
        if (frame==29 && strstr(Core.Params,"-gamma-verify-hierarchy") &&
            !UIObjectList::CheckHierarchy()) return 76;
        if (frame == 31) {
            if (strstr(Core.Params,"-gamma-verify-hierarchy")) UIObjectList::Close();
            if (active || UI->ViewID!=0 || UI->GetEState()!=esEditScene) return 39;
            if (!sceneEye.similar(EDevice->vCameraPosition)) return 49;
            if (documents.size()!=5) return 69;
            if (writing) for (auto& doc:documents) {
                if (!doc.asset->dirty() || !doc.asset->save() || doc.asset->dirty()) return 70;
            }
            if (!checkPrefabFiles(writing)) return 77;
            if (strstr(Core.Params,"-gamma-load-start") && !verifyPlacement(object,writing)) return 52;
            while (documents.size()>1) remove(documents.back().asset);
            if (documents.size()!=1 || documents.front().asset->dirty()==writing) return 58;
            remove(documents.front().asset);
            if (UI->Views.size()!=originalViews || !documents.empty()) return 40;
            if (!strstr(Core.Params,"-gamma-verify-actor")) return checkBuild ? -1 : 0;
            openVisual("actors\\stalker_neutral\\stalker_neutral_1");
            if (documents.size()!=1 || UI->Views.size()!=originalViews+1) return 59;
        }
        if (frame==37) {
            if (!active || !active->verifyEdit()) return 60;
            requestClose(active);
        }
        if (frame==40) {
            if (active || !documents.empty() || UI->Views.size()!=originalViews) return 61;
            return checkBuild ? -1 : 0;
        }
        return -1;
    }

    // Disk writes are restricted to the dedicated import check above.
    // Use the complete level-object serializer, including the library reference.
    static bool verifyPlacement(const char* path,bool writing) {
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
            char guid[40];
            generate_guid(item->GammaId,guid,sizeof(guid));
            Msg("GRE reload placement=%s/%s/%.5f expected=%s/%s/%.5f",item->GetName(),
                guid,origin.x,item->GetName(),guid,moved.x);
            if (writing) {
                item->NumSetPosition(moved);
                ExecCommand(COMMAND_SAVE);
            }
            Msg("GRE native placement: reference=%s passes=2",name.c_str());
            return true;
        }
        return false;
    }

    Asset* current() const { return active; }
    static Workspace& get() {
        static Workspace workspace;
        return workspace;
    }
    bool travel(bool redo) {
        if (closing || UI->IsPlayInEditor() || Scene->locked() || LTools->IsCompilerRunning()) return false;
        return history.move(redo,[&](const History::Step& s) {
            if (s.kind==History::Kind::Environment) {
                if (!environment.selectScene() || environment.selected!=s.owner) return false;
                showWeather();
                return true;
            }
            if (s.kind==History::Kind::Property) { if (s.owner!=&Timeline::get() && s.owner!=&Mixer::get() && !panelOwners.count(s.owner)) showThing(); return true; }
            auto* target=static_cast<Asset*>(s.owner);
            if (target && std::none_of(documents.begin(),documents.end(),
                [target](const auto& doc){return doc.asset==target;})) return false;
            select(target);
            pending=target;
            selectScene=!target;
            return true;
        },[](bool forward){
            LTools->GetProperties()->ClearProperties();
            if (!(forward?Scene->Redo():Scene->Undo())) return false;
            LTools->Reset();
            UIObjectList::Refresh();
            ExecCommand(COMMAND_CHANGE_ACTION,etaSelect);
            return true;
        });
    }
    void attach() {
        history.command=[](bool forward){return get().travel(forward);};
        reimport.start();
        IXSetDocumentTabs([](){ get().tabs(); });
        openScript=[](const std::string& file,const std::string& path,int line,const std::string& mark){ get().script(file,path,line,mark); };
    }
    void detach() {
        history.command=nullptr;
        reimport.stop();
        shutdownGame();
        Properties::get().finish();
        Timeline::get().close();
        Catalog::get().close();
        IXSetDocumentTabs(nullptr);
        while (!documents.empty()) remove(documents.back().asset);
    }
    void searchCommands() { if (!closing && !UI->IsPlayInEditor()) commands.show(); }
    void findObjects() {
        if (closing || UI->IsPlayInEditor()) return;
        selectScene=true;
        pending=nullptr;
        findPending=true;
    }
    bool commandKey(const SDL_KeyboardEvent& event) {
        if (commands.busy()) return true;
        if (!UI->IsPlayInEditor() && (event.mod&SDL_KMOD_CTRL) &&
            (event.scancode==SDL_SCANCODE_Z || event.scancode==SDL_SCANCODE_Y) &&
            (!ImGui::GetIO().WantTextInput || (active && active->editingSource())) &&
            !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) {
            if (!event.repeat) travel(event.scancode==SDL_SCANCODE_Y || (event.mod&SDL_KMOD_SHIFT));
            return true;
        }
        if (UI->IsPlayInEditor()) return false;
        if ((event.mod & SDL_KMOD_CTRL) && (event.mod & SDL_KMOD_SHIFT) &&
            (event.scancode==SDL_SCANCODE_P || event.scancode==SDL_SCANCODE_O)) {
            if (!event.repeat && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) {
                if (event.scancode==SDL_SCANCODE_P) searchCommands();
                else findObjects();
            }
            return true;
        }
        return !active && ImGui::GetIO().WantTextInput;
    }
    void createText(int kind=0) { textKind=kind; newText=true; }
    void chooseVisual() {
        if (UI->IsPlayInEditor() || choosingVisual) return;
        UIChooseForm::SelectItem(smVisual,1);
        choosingVisual=true;
    }
    Material* material() { auto* one=dynamic_cast<ActorPreview*>(active); return one?&one->look():nullptr; }
    void openVisual(const char* name) {
        if (!name || !*name || UI->IsPlayInEditor()) return;
        xr_string key=xr_string(name)+".ogf";
        xr_strlwr(key);
        if (!FS.exist(_game_meshes_,key.c_str())) return;
        for (auto& doc:documents) if (doc.key==key) {
            pending=doc.asset;
            return;
        }
        auto* view=new ActorView;
        if (!view->load(name)) {
            xr_delete(view);
            UI->CurrentView().m_Camera.BuildCamera();
            return;
        }
        auto* asset=new ActorPreview(*view,xr_path(key).replace_extension().string().c_str());
        view->frame();
        auto& form=view->form();
        xr_strcpy(form.ViewportName,MainForm->GetRenderForm()->ViewportName);
        xr_string title=xr_path(key).xfilename()+"###gre-"+xr_string::ToString((u32)form.ViewportID);
        documents.push_back({key,title,view,asset});
        pending=asset;
    }
    void draw(UIRenderForm& scene) {
        if (!UI->IsPlayInEditor()) commandDialog();
        tellGame=[](const std::string& material) {
            std::string text;
            for (char c:"gre_material "+material) { if (!c) continue; if (c=='\\' || c=='"') text+='\\'; text+=c; }
            GameView::tell("exec_console_cmd(\""+text+"\")");
        };
        openMotion=[this](const std::string& name,const std::string& from) {
            auto there=[&] {
                for (auto& doc:documents) if (doc.asset==(pending?pending:active)) if (auto* actor=dynamic_cast<ActorPreview*>(doc.asset)) return actor->play(name);
                return false;
            };
            if (there()) return true;
            // Whoever names this file. People have one list of animations for all
            const auto stem=from.substr(0,from.find_last_of('.'));
            const auto until=GetTickCount64()+6000;
            auto list=Catalog::get().beside(from);
            if (stem.find("stalker")!=std::string::npos || stem.find("critical")!=std::string::npos) list.insert(list.begin(),"actors\\stalker_neutral\\stalker_neutral_1");
            for (auto& model:list) {
                if (GetTickCount64()>until) break;
                Thumbnails::Bytes b;
                if (!Thumbnails::read(_game_meshes_,model+".ogf",b)) continue;
                for (auto& c:b) if (c>='A' && c<='Z') c+=32;
                if (std::search(b.begin(),b.end(),stem.begin(),stem.end())==b.end()) {
                    // meshes\\actors\\*.omf: a whole folder
                    const auto all=stem.substr(0,stem.find_last_of('\\')+1)+"*";
                    if (std::search(b.begin(),b.end(),all.begin(),all.end())==b.end()) continue;
                }
                openVisual(model.c_str());
                if (there()) return true;
            }
            return false;
        };
        wearMatter=[this](const std::string& texture) {
            auto* look=material();
            if (!look) return false;
            std::string error;
            return look->set(std::max(0,look->surface()),{{"texture",texture}},error);
        };
        openModel=[this](const std::string& name) { openVisual(name.c_str()); };
        sceneShown=[this] { return !active; };
        openWindow=[this](const std::string& name) { open(xr_path((Interface::sources()/(name+".xml")).string().c_str())); };
        Interface::openFile=[this](const std::filesystem::path& file) {
            // A graph that is open already is read anew when nothing would be lost
            open(xr_path(file.string().c_str()));
        };
        showProperties=[this] { showThing(); };
        Properties::get().renewed=[] { Catalog::get().renew(); };
        Properties::get().painter([](const std::string& name,ImVec2 at,float side) { Catalog::get().image(name,at,side); });
        importFile=[] {
            wchar_t name[MAX_PATH]{};
            OPENFILENAMEW ask{sizeof(ask)};
            ask.hwndOwner=GetActiveWindow();
            ask.lpstrFilter=L"Blender (*.glb, *.blend)\0*.glb;*.blend\0";
            ask.lpstrFile=name;
            ask.nMaxFile=MAX_PATH;
            ask.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
            if (GetOpenFileNameW(&ask)) Importer::get().drop(name);
        };
        Catalog::get().draw();
        // As the user has it in Windows: in a heavy scene the short time of ImGui loses double clicks
        ImGui::GetIO().MouseDoubleClickTime=GetDoubleClickTime()/1000.f;
        Timeline::get().draw();
        Mixer::get().draw();
        for (auto& panel:drawPanels) panel();
        textDialog();
        if (choosingVisual) {
            bool ok=false;
            shared_str name;
            if (UIChooseForm::GetResult(ok,name)) {
                choosingVisual=false;
                if (ok) openVisual(name.c_str());
            }
            UIChooseForm::Update();
        }
        if (!active || UI->IsPlayInEditor()) {
            scene.Draw();
            prompt();
            return;
        }
        if (auto* viewport=viewFor(active)) viewport->form().Draw();
        else {
            if (ImGui::Begin(scene.ViewportName)) active->center();
            ImGui::End();
        }

        prompt();
    }
    template<class Editor>
    void openLibrary(const char* key,const char* title,const char* name) {
        if (UI->IsPlayInEditor()) return;
        for (auto& doc:documents) if (doc.key==key) {
            static_cast<Editor*>(doc.asset)->focus(name);
            pending=doc.asset;
            return;
        }
        auto* editor=new Editor();
        if (!editor->initialize()) {
            Msg("! GRE: cannot load %s",key);
            xr_delete(editor);
            return;
        }
        editor->focus(name);
        documents.push_back({key,title,nullptr,editor});
        pending=editor;
    }
    void openShaders(const char* name=nullptr) {
        openLibrary<EngineShaders>("shaders.xr","Shaders###gre-shaders",name);
    }
    void openMaterials(const char* name=nullptr) {
        openLibrary<GameMaterials>(GAMEMTL_FILENAME,"Game materials###gre-game",name);
    }
    void openCompiler(const char* name=nullptr) {
        openLibrary<CompilerMaterials>("shaders_xrlc.xr","Compile materials###gre-compiler",name);
    }
    void open(const xr_path& path) {
        if (UI->IsPlayInEditor()) return;
        if (path.extension()==".level") {
            if (Project::get().request(path)) {
                selectScene=true;
                pending=nullptr;
            } else Msg("! GRE: level outside project %s",path.xstring().c_str());
            return;
        }
        xr_string key = path.lexically_normal().string().c_str();
        xr_strlwr(key);
        for (auto& doc : documents) {
            if (doc.key == key) {
                pending = doc.asset;
                return;
            }
        }
        if (path.extension()==".grbp") {
            auto* editor=new Blueprint;
            if (!editor->load(path)) {
                xr_delete(editor);
                Msg("! GRE cannot open graph %s",key.c_str());
                return;
            }
            xr_string title=path.xfilename()+"###gre-graph-"+key;
            documents.push_back({key,title,nullptr,editor});
            pending=editor;
            return;
        }
        if (Interface::accepts(std::filesystem::path(path.c_str()))) {
            auto* editor=new Interface;
            if (!editor->load(std::filesystem::path(path.c_str()))) {
                xr_delete(editor);
                Msg("! GRE cannot open interface %s",key.c_str());
                return;
            }
            xr_string title=path.xfilename()+"###gre-interface-"+key;
            documents.push_back({key,title,nullptr,editor});
            pending=editor;
            return;
        }
        if (TextDocument::accepts(path)) {
            auto* editor=new TextDocument;
            if (!editor->load(path)) {
                xr_delete(editor);
                Msg("! GRE cannot open text %s",key.c_str());
                return;
            }
            xr_string title=path.xfilename()+"###gre-text-"+key;
            documents.push_back({key,title,nullptr,editor});
            pending=editor;
            return;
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
        pending = asset;
    }
};
}
