#pragma once
// From the library into the scene of the editor. While an entry is dragged, the real object already stands under the
// mouse, as in Unreal. Letting go keeps it in the level as one step of undo, Escape takes it back.
#include "GammaGame.h"
#include "GammaGltf.h"
#include "GammaStillSource.h"
#include "GammaThumbnail.h"
#include "../xrServerEntities/xrServer_Objects_Abstract.h"

namespace GammaSDK {
inline std::function<bool()> sceneShown;

class Placer {
    CCustomObject* ghost=nullptr;
    static bool ray(Fvector& start,Fvector& along,const Ivector2& at) {
        UI->CurrentView().m_Camera.MouseRayFromPoint(start,along,at);
        return true;
    }
    static CCustomObject* point(const char* section,const std::string& title,std::string& error) {
        string256 name;
        std::string prefix=title;
        std::replace_if(prefix.begin(),prefix.end(),[](char c) { return !isalnum(u8(c)) && c!='_'; },'_');
        if (prefix.size()>100) prefix.erase(0,prefix.size()-100);
        Scene->GenObjectName(OBJCLASS_SPAWNPOINT,name,prefix.c_str());
        auto* object=Scene->GetOTool(OBJCLASS_SPAWNPOINT)->CreateObject((void*)section,name);
        if (object && object->Valid()) return object;
        if (object) xr_delete(object);
        error=title+" can not stand in a level";
        return nullptr;
    }
    // kind: 0 a thing of the game, 1 a model, 2 a sound, 3 particles
    static CCustomObject* make(int kind,const std::string& ref,std::string& error) {
        string256 name;
        std::string prefix=ref;
        std::replace(prefix.begin(),prefix.end(),'\\','_');
        if (kind==0) {
            if (!pSettings->section_exist(ref.c_str()) || !pSettings->line_exist(ref.c_str(),"class")) {
                error=ref+" is not in the settings of the project"; return nullptr;
            }
            if (!strncmp(pSettings->r_string(ref.c_str(),"class"),"ON_OFF",6)) {
                error="A squad is made by the running game, put its people instead"; return nullptr;
            }
            return point(ref.c_str(),ref,error);
        }
        if (kind==1) {
            string_path file;
            FS.update_path(file,_objects_,(ref+".object").c_str());
            if (Thumbnails::solid(ref)) {
                auto* object=point("physic_object",prefix,error);
                auto* spawn=object?smart_cast<CSpawnPoint*>(object):nullptr;
                if (!spawn || !spawn->m_SpawnData.m_Visual) {
                    if (object) xr_delete(object);
                    error="physic_object is not in the settings of the project";
                    return nullptr;
                }
                spawn->m_SpawnData.m_Visual->source->set_visual(ref.c_str());
                const auto action=Gltf::action(ref); // the first one plays
                if (!action.empty()) spawn->m_SpawnData.m_Visual->source->startup_animation=action.c_str();
                spawn->m_SpawnData.m_Visual->OnChangeVisual();
                return object;
            }
            if (!FS.exist(file) && !StillSource::write(ref,file)) { error=ref+" can not be read as a still model"; return nullptr; }
            Scene->GenObjectName(OBJCLASS_SCENEOBJECT,name,prefix.c_str());
            auto* object=new CSceneObject(nullptr,name);
            object->SetReference(ref.c_str());
            if (object->Valid()) return object;
            xr_delete(object);
            error=ref+" could not be read";
            return nullptr;
        }
        if (kind==2) {
            Scene->GenObjectName(OBJCLASS_SOUND_SRC,name,prefix.c_str());
            auto* object=new ESoundSource(nullptr,name);
            object->SetSourceWAV(ref.c_str());
            return object;
        }
        Scene->GenObjectName(OBJCLASS_PS,name,prefix.c_str());
        auto* object=new EParticlesObject(nullptr,name);
        if (object->Compile(ref.c_str())) { object->Play(); return object; }
        xr_delete(object);
        error=ref+" could not be read";
        return nullptr;
    }
    bool move(const Ivector2& at) {
        Fvector start,along,p,n;
        ray(start,along,at);
        // It must not stand on itself
        ghost->Show(FALSE);
        const bool found=LUI->PickGround(p,start,along,1,&n);
        ghost->Show(TRUE);
        if (found) { ghost->NumSetPosition(p); ghost->UpdateTransform(true); }
        return found;
    }
public:
    static bool shown() { return sceneShown && sceneShown() && !UI->IsPlayInEditor(); }
    static bool under(Ivector2& at) {
        if (!shown()) return false;
        const auto& form=*MainForm->GetRenderForm();
        const auto& r=form.GetRect(); // left and top, then the size
        const auto mouse=ImGui::GetMousePos();
        at=form.GetMousePos();
        return mouse.x>=r.left && mouse.y>=r.top && mouse.x<r.left+r.right && mouse.y<r.top+r.bottom && at.x>=0 && at.y>=0;
    }
    bool carrying() const { return ghost!=nullptr; }
    bool carry(int kind,const std::string& ref,const Ivector2& at,std::string& error) {
        if (!ghost) {
            ghost=make(kind,ref,error);
            if (!ghost) return false;
            ghost->SetLoadedState();
            Scene->AppendObject(ghost,false);
        }
        move(at);
        return true;
    }
    void cancel() {
        if (!ghost) return;
        Scene->RemoveObject(ghost,false,true);
        xr_delete(ghost);
        UI->RedrawScene();
    }
    void drop() {
        if (!ghost) return;
        ExecCommand(COMMAND_CHANGE_TARGET,ghost->FClassID);
        Scene->SelectObjects(false,OBJCLASS_DUMMY);
        ghost->Select(TRUE);
        ghost=nullptr;
        Scene->UndoSave();
        ExecCommand(COMMAND_UPDATE_PROPERTIES);
        UI->RedrawScene();
    }
    bool put(int kind,const std::string& ref,float x,float y,std::string& error) {
        const auto& r=MainForm->GetRenderForm()->GetRect();
        Ivector2 at;
        at.set(int(r.right*x),int(r.bottom*y));
        if (!carry(kind,ref,at,error)) return false;
        drop();
        return true;
    }
};
}
