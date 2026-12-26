#pragma once
// Local MCP bridge. One JSON object per line over a named pipe. Requests run
// on the editor thread between frames, through the same scene, history and
// document API as the user's own actions.
#include "../xrEUI/xrUITheme.h"
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

ECORE_API void IXCaptureFrame(const char* path);
ECORE_API int IXCaptureResult();
ECORE_API void IXQuietDialogs(bool quiet);

namespace GammaSDK {
class Bridge {
    using Json=nlohmann::json;
public:
    // Release code has no unwinding, so report failures by value.
    using Task=std::function<bool(Json& reply,std::string& error)>;
    static Task placesTask(const Json& args); // GammaPlaces.h
    static Task landTask(const Json& args); // GammaLand.h
    static Task handTask(const Json& args); // GammaHand.h
    static void fly(const Fvector& to,const Fvector& angles,double seconds); // GammaHand.h
    static Task regionsTask(const Json& args); // GammaWorld.h
    static Task natureTask(const Json& args); // GammaNature.h
    static Task modsTask(const Json& args); // GammaMods.h
    static Task tuningTask(const Json& args); // GammaTuning.h
    static Task factionsTask(const Json& args); // GammaFactions.h
    static inline std::map<std::string,std::function<Task(const Json&)>> more; // operations of the files that stand above
private:
    HANDLE pipe=INVALID_HANDLE_VALUE;
    bool connected=false,awake=false;
    std::string input,output;
    Task task;
    Json id;
    ULONGLONG started=0;
    static constexpr size_t limit=1024*1024;
    static inline std::mutex logLock;
    static inline std::vector<std::string> problems;

public:
    static std::string utf8(const char* text) {
        if (!text) return {};
        const int size=int(strlen(text));
        if (!size) return {};
        const UINT page=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,size,nullptr,0)?CP_UTF8:1251;
        std::wstring wide(MultiByteToWideChar(page,0,text,size,nullptr,0),0);
        MultiByteToWideChar(page,0,text,size,wide.data(),int(wide.size()));
        std::string out(WideCharToMultiByte(CP_UTF8,0,wide.data(),int(wide.size()),nullptr,0,nullptr,nullptr),0);
        WideCharToMultiByte(CP_UTF8,0,wide.data(),int(wide.size()),out.data(),int(out.size()),nullptr,nullptr);
        return out;
    }
private:
    static std::string native(const std::string& text) {
        return Platform::UTF8_to_CP1251(xr_string(text.c_str())).c_str();
    }
    static void onLog(const char* text) {
        if (!text || (*text!='!' && !strstr(text,"FATAL"))) return;
        std::lock_guard guard(logLock);
        if (problems.size()<20) problems.push_back(utf8(text));
    }
    static std::string text(const Json& from,const char* key) {
        auto it=from.find(key);
        return it!=from.end() && it->is_string() ? it->get<std::string>() : std::string();
    }
    static int number(const Json& from,const char* key,int fallback,int low,int high) {
        auto it=from.find(key);
        if (it==from.end() || !it->is_number()) return fallback;
        return int(std::clamp(it->get<double>(),double(low),double(high)));
    }
    static bool vector(const Json& from,const char* key,Fvector& out) {
        auto it=from.find(key);
        if (it==from.end() || !it->is_array() || it->size()!=3) return false;
        float value[3];
        for (int i=0;i<3;++i) {
            if (!(*it)[i].is_number()) return false;
            value[i]=(*it)[i].get<float>();
            if (!std::isfinite(value[i]) || fabsf(value[i])>1e6f) return false;
        }
        out.set(value[0],value[1],value[2]);
        return true;
    }
    static Json array(const Fvector& v,float scale=1.f) {
        auto round=[scale](float f){ return std::round(double(f)*scale*1e4)/1e4; };
        return Json::array({round(v.x),round(v.y),round(v.z)});
    }
    static std::string key(const xrGUID& guid) {
        char buffer[40];
        return generate_guid(guid,buffer,sizeof(buffer));
    }
    static std::string lower(std::string s) {
        for (auto& c:s) c=char(tolower((unsigned char)c));
        return s;
    }

    template<class F> static void each(F visit) {
        for (auto it=Scene->FirstTool();it!=Scene->LastTool();++it) {
            auto* tool=it->second ? Scene->GetOTool(it->first) : nullptr;
            if (!tool) continue;
            for (auto* object:tool->GetObjects()) visit(*tool,*object);
        }
    }
    static CCustomObject* locate(const Json& from,std::string& error) {
        const auto wanted=text(from,"id");
        xrGUID guid{};
        CCustomObject* found=nullptr;
        if (parseId(guid,wanted.c_str()))
            each([&](auto&,CCustomObject& object){ if (object.GammaId==guid) found=&object; });
        if (!found) error="No object with id '"+wanted+"'";
        return found;
    }
    static std::string reference(CCustomObject& object) {
        switch (object.FClassID) {
        case OBJCLASS_SCENEOBJECT: return utf8(static_cast<CSceneObject&>(object).RefName());
        case OBJCLASS_GROUP: return utf8(static_cast<CGroupObject&>(object).RefName());
        case OBJCLASS_SPAWNPOINT: return utf8(static_cast<CSpawnPoint&>(object).RefName());
        default: return {};
        }
    }
    static Json brief(ESceneCustomOTool& tool,CCustomObject& object) {
        Json out={{"id",key(object.GammaId)},{"name",utf8(object.GetName())},{"type",tool.ClassName()},
            {"position",array(object.GetPosition())}};
        if (auto ref=reference(object);!ref.empty()) out["reference"]=ref;
        if (object.Selected()) out["selected"]=true;
        if (!object.Visible()) out["visible"]=false;
        if (auto* owner=object.GetOwner()) out["group"]=key(owner->GammaId);
        return out;
    }
    static Json summary() {
        Json types=Json::object();
        unsigned selected=0;
        each([&](auto& tool,CCustomObject& object) {
            auto& count=types[tool.ClassName()];
            count=count.is_null()?1:count.template get<int>()+1;
            if (object.Selected()) ++selected;
        });
        auto& camera=UI->CurrentView().m_Camera;
        auto& workspace=Workspace::get();
        const char* level=Project::get().currentRegion();
        return {{"pid",unsigned(GetCurrentProcessId())},{"project",utf8(std::filesystem::current_path().string().c_str())},
            {"levels",Project::get().levels()},{"level",level?Json(level):Json()},
            {"unsaved",Scene->IsUnsaved()},{"revision",history.revision},
            {"objects",types},{"selected",selected},
            {"documents",workspace.describe()},{"playing",playing()},
            {"compiling",LTools->IsCompilerRunning()},{"lastCompileExit",unsigned(LTools->GammaStatus)},
            {"camera",{{"position",array(camera.GetPosition())},{"direction",array(camera.GetDirection())}}}};
    }

    // Property edits use the inspector's own before, after and change events.
    template<class V,class T> static bool put(PropItem& item,T value,std::string& error) {
        if (!item.AfterEdit<V,T>(value)) { error="The editor rejected this value"; return false; }
        item.ApplyValue<V,T>(value);
        return true;
    }
    template<class T> static int numeric(PropItem& item,const Json& value,std::string& error) {
        using V=NumericValue<T>;
        if (!dynamic_cast<V*>(item.GetFrontValue())) return -1;
        if (!value.is_number()) { error="Expected a number"; return 0; }
        const double number=value.get<double>();
        if (number<double(std::numeric_limits<T>::lowest()) || number>double((std::numeric_limits<T>::max)())) {
            error="Number out of range"; return 0;
        }
        return put<V,T>(item,T(number),error);
    }
    template<class T> static int flag(PropItem& item,const Json& value,std::string& error) {
        using V=FlagValue<T>;
        auto* front=dynamic_cast<V*>(item.GetFrontValue());
        if (!front) return -1;
        if (!value.is_boolean()) { error="Expected true or false"; return 0; }
        T edit=front->GetValue();
        edit.set(front->mask,value.get<bool>());
        return put<V,T>(item,edit,error);
    }
    template<class T> static int token(PropItem& item,const Json& value,std::string& error) {
        using V=TokenValue<T>;
        auto* front=dynamic_cast<V*>(item.GetFrontValue());
        if (!front) return -1;
        std::string names;
        if (value.is_string()) for (int i=0;front->token[i].name;++i) {
            const auto name=utf8(front->token[i].name);
            if (name==value.get<std::string>()) return put<V,T>(item,T(front->token[i].id),error);
            names+=(i?", ":"")+name;
        }
        error="Expected one of: "+names;
        return 0;
    }
    static bool assign(PropItem& item,const Json& value,std::string& error) {
        if (!item.Enabled()) { error="Property is read-only"; return false; }
        int result=-1;
        auto attempt=[&](int next){ if (result<0) result=next; };
        if (dynamic_cast<RTextValue*>(item.GetFrontValue())) {
            if (!value.is_string()) { error="Expected text"; return false; }
            return put<RTextValue,shared_str>(item,shared_str(native(value.get<std::string>()).c_str()),error);
        }
        attempt(numeric<float>(item,value,error));
        attempt(numeric<u32>(item,value,error));
        attempt(numeric<s32>(item,value,error));
        attempt(numeric<u16>(item,value,error));
        attempt(numeric<s16>(item,value,error));
        attempt(numeric<u8>(item,value,error));
        attempt(numeric<s8>(item,value,error));
        attempt(flag<Flags32>(item,value,error));
        attempt(flag<Flags16>(item,value,error));
        attempt(flag<Flags8>(item,value,error));
        attempt(token<u32>(item,value,error));
        attempt(token<u16>(item,value,error));
        attempt(token<u8>(item,value,error));
        if (result<0 && dynamic_cast<BOOLValue*>(item.GetFrontValue()) && value.is_boolean())
            result=put<BOOLValue,int>(item,value.get<bool>(),error);
        if (result<0) error="This property type is edited in the inspector only";
        return result>0;
    }
    struct Properties {
        PropItemVec items;
        explicit Properties(CCustomObject& object) { object.FillProp("",items); }
        Properties(const Properties&)=delete;
        ~Properties() { for (auto* item:items) xr_delete(item); }
    };

    static bool transform(CCustomObject& object,const Json& op,std::string& error) {
        Fvector value;
        struct Part { const char* key; int kind; };
        for (auto part:{Part{"scale",0},Part{"rotation",1},Part{"position",2}}) {
            if (!op.contains(part.key)) continue;
            if (!vector(op,part.key,value)) { error=std::string(part.key)+" needs three numbers"; return false; }
            if (part.kind==0) {
                if (value.x<=0 || value.y<=0 || value.z<=0) { error="Scale must be positive"; return false; }
                object.NumSetScale(value);
            } else if (part.kind==1) {
                value.mul(PI/180.f);
                object.NumSetRotation(value);
            } else object.NumSetPosition(value);
        }
        if (op.value("ground",Json()).is_boolean() && op["ground"].get<bool>()) {
            auto from=object.GetPosition();
            from.y+=1.f;
            SRayPickInfo hit;
            hit.inf.range=500.f;
            ObjectList others;
            for (auto* item:Scene->ListObj(OBJCLASS_SCENEOBJECT)) if (item!=&object && item->Visible()) others.push_back(item);
            if (!Scene->RayPickObject(500.f,from,Fvector().set(0,-1,0),OBJCLASS_SCENEOBJECT,&hit,&others)) {
                error="No surface below this position"; return false;
            }
            object.NumSetPosition(hit.pt);
        }
        object.UpdateTransform(true);
        return true;
    }
    static CCustomObject* create(const Json& op,std::string& error) {
        const auto type=text(op,"type"),ref=lower(native(text(op,"reference")));
        if (ref.empty() || ref.size()>200 || ref.find("..")!=std::string::npos || ref.find(':')!=std::string::npos) {
            error="Give a library reference"; return nullptr;
        }
        std::string prefix=text(op,"name").empty()?ref:lower(native(text(op,"name")));
        if (prefix.size()>200) { error="Name is too long"; return nullptr; }
        string256 name;
        CCustomObject* object=nullptr;
        if (type=="scene_object") {
            string_path file;
            FS.update_path(file,_objects_,(ref+".object").c_str());
            if (!FS.exist(file)) { error="No library object '"+ref+"'"; return nullptr; }
            Scene->GenObjectName(OBJCLASS_SCENEOBJECT,name,prefix.c_str());
            auto* item=new CSceneObject(nullptr,name);
            item->SetReference(ref.c_str());
            object=item;
        } else if (type=="group") {
            string_path file;
            FS.update_path(file,"$groups$",(ref+".group").c_str());
            if (!FS.exist(file)) { error="No group template '"+ref+"'"; return nullptr; }
            Scene->GenObjectName(OBJCLASS_GROUP,name,prefix.c_str());
            auto* item=new CGroupObject(nullptr,name);
            if (!item->SetReference(ref.c_str())) { xr_delete(item); error="Group could not be read"; return nullptr; }
            item->SetName(name);
            object=item;
        } else if (type=="spawn") {
            if (!pSettings->section_exist(ref.c_str()) || !pSettings->line_exist(ref.c_str(),"$spawn") ||
                !pSettings->line_exist(ref.c_str(),"class")) {
                error="No spawn section '"+ref+"'"; return nullptr;
            }
            Scene->GenObjectName(OBJCLASS_SPAWNPOINT,name,prefix.c_str());
            object=Scene->GetOTool(OBJCLASS_SPAWNPOINT)->CreateObject((void*)ref.c_str(),name);
        } else { error="type must be scene_object, spawn or group"; return nullptr; }
        if (!object || !object->Valid()) {
            if (object) xr_delete(object);
            error="The editor could not create '"+ref+"'";
            return nullptr;
        }
        return object;
    }
    static bool apply(const Json& op,Json& result,std::string& error) {
        if (!op.is_object()) { error="Operation must be an object"; return false; }
        const auto kind=text(op,"op");
        if (kind=="add") {
            Fvector position;
            if (!vector(op,"position",position)) { error="position needs three numbers"; return false; }
            auto* object=create(op,error);
            if (!object) return false;
            object->SetLoadedState();
            Scene->AppendObject(object,false);
            result=key(object->GammaId);
            return transform(*object,op,error);
        }
        auto* object=locate(op,error);
        if (!object) return false;
        result=key(object->GammaId);
        if (object->GetOwner() && kind!="set") { error="Edit the group that contains this object"; return false; }
        if (kind=="transform") return transform(*object,op,error);
        if (kind=="delete") {
            Scene->RemoveObject(object,false,true);
            xr_delete(object);
            return true;
        }
        if (kind=="rename") {
            const auto name=lower(native(text(op,"name")));
            if (name.empty() || name.size()>200) { error="Give a name"; return false; }
            if (Scene->FindObjectByName(name.c_str(),object)) { error="Name '"+name+"' is taken"; return false; }
            object->SetName(name.c_str());
            return true;
        }
        if (kind=="set") {
            const auto property=text(op,"property");
            if (!op.contains("value")) { error="Give a value"; return false; }
            Properties properties(*object);
            for (auto* item:properties.items) if (utf8(item->Key())==property) {
                if (!assign(*item,op["value"],error)) { error=property+": "+error; return false; }
                return true;
            }
            error="No property '"+property+"'. Read the object first";
            return false;
        }
        error="Unknown operation '"+kind+"'";
        return false;
    }
    static void refresh() {
        LTools->GetProperties()->ClearProperties();
        UIObjectList::Refresh();
        ExecCommand(COMMAND_UPDATE_PROPERTIES);
        UI->RedrawScene();
    }
    static bool edit(const Json& args,Json& reply,std::string& error) {
        const auto it=args.find("operations");
        if (it==args.end() || !it->is_array() || it->empty() || it->size()>500) {
            error="Give 1 to 500 operations"; return false;
        }
        if (auto expected=args.find("revision");expected!=args.end() && expected->is_number_unsigned() &&
            expected->get<unsigned long long>()!=history.revision) {
            error="The scene changed since revision "+expected->dump()+". Read it again";
            return false;
        }
        LTools->GetProperties()->ClearProperties();
        Json results=Json::array();
        for (size_t i=0;i<it->size();++i) {
            Json result;
            if (!apply((*it)[i],result,error)) {
                // Restore the last snapshot, the same way Ctrl+Z does.
                Scene->UndoSave();
                const bool restored=Workspace::get().travel(false);
                error="Operation "+std::to_string(i)+": "+error+(restored?". Nothing was changed":". Undo the partial edit");
                refresh();
                return false;
            }
            results.push_back(std::move(result));
        }
        Scene->UndoSave();
        refresh();
        reply={{"ids",results},{"revision",history.revision},{"unsaved",Scene->IsUnsaved()}};
        return true;
    }
    static bool find(const Json& args,Json& reply,std::string&) {
        const auto wanted=lower(text(args,"text")),type=text(args,"type");
        const bool selected=args.value("selected",Json())==true;
        const int offset=number(args,"offset",0,0,1000000),count=number(args,"limit",50,1,200);
        Fvector center{};
        const bool near_=vector(args,"near",center);
        const float radius=float(number(args,"radius",50,1,100000));
        std::vector<std::pair<float,Json>> hits;
        int total=0;
        each([&](auto& tool,CCustomObject& object) {
            if (selected && !object.Selected()) return;
            if (!type.empty() && type!=tool.ClassName()) return;
            const float distance=near_?center.distance_to(object.GetPosition()):0.f;
            if (near_ && distance>radius) return;
            if (!wanted.empty() && lower(utf8(object.GetName())).find(wanted)==std::string::npos &&
                lower(reference(object)).find(wanted)==std::string::npos) return;
            ++total;
            // Nearest results need all candidates, a plain list only its page.
            if (near_ || (total>offset && total<=offset+count)) hits.emplace_back(distance,brief(tool,object));
        });
        if (near_) {
            std::stable_sort(hits.begin(),hits.end(),[](auto& a,auto& b){return a.first<b.first;});
            hits.erase(hits.begin(),hits.begin()+(std::min)(size_t(offset),hits.size()));
            if (hits.size()>size_t(count)) hits.resize(count);
        }
        Json objects=Json::array();
        for (auto& hit:hits) objects.push_back(std::move(hit.second));
        reply={{"total",total},{"objects",objects},{"revision",history.revision}};
        return true;
    }
    static bool inspect(const Json& args,Json& reply,std::string& error) {
        auto* object=locate(args,error);
        if (!object) return false;
        reply=brief(*Scene->GetOTool(object->FClassID),*object);
        reply["rotation"]=array(object->GetRotation(),180.f/PI);
        reply["scale"]=array(object->GetScale());
        Fbox box;
        if (object->GetBox(box)) reply["box"]={{"min",array(box.min)},{"max",array(box.max)}};
        reply["revision"]=history.revision;
        Properties properties(*object);
        Json list=Json::array();
        for (auto* item:properties.items) {
            const auto type=item->Type();
            if (type==PROP_BUTTON || type==PROP_CANVAS || item->Values().empty()) continue;
            Json entry={{"key",utf8(item->Key())},{"value",utf8(item->GetDrawText().c_str())}};
            if (auto* f32=dynamic_cast<Flag32Value*>(item->GetFrontValue())) entry["value"]=f32->GetValueEx();
            else if (auto* f16=dynamic_cast<Flag16Value*>(item->GetFrontValue())) entry["value"]=f16->GetValueEx();
            else if (auto* f8=dynamic_cast<Flag8Value*>(item->GetFrontValue())) entry["value"]=f8->GetValueEx();
            else if (auto* on=dynamic_cast<BOOLValue*>(item->GetFrontValue())) entry["value"]=on->GetValue()!=0;
            if (!item->Enabled() || type==PROP_CAPTION) entry["readOnly"]=true;
            list.push_back(std::move(entry));
        }
        reply["properties"]=std::move(list);
        return true;
    }
    static bool library(const Json& args,Json& reply,std::string& error) {
        const auto type=text(args,"type"),wanted=lower(text(args,"text"));
        const int offset=number(args,"offset",0,0,1000000),count=number(args,"limit",50,1,200);
        std::vector<std::string> names;
        auto take=[&](const char* name){ if (lower(utf8(name)).find(wanted)!=std::string::npos) names.push_back(utf8(name)); };
        if (type=="scene_object" || type=="group") {
            FS_FileSet files;
            const bool objects=type=="scene_object";
            FS.file_list(files,objects?_objects_:"$groups$",FS_ListFiles|FS_ClampExt,objects?"*.object":"*.group");
            for (auto& file:files) take(file.name.c_str());
        } else if (type=="spawn") {
            for (auto& section:pSettings->sections())
                if (section.line_exist("$spawn")) take(section.Name.c_str());
        } else { error="type must be scene_object, spawn or group"; return false; }
        std::sort(names.begin(),names.end());
        Json page=Json::array();
        for (size_t i=offset;i<names.size() && page.size()<size_t(count);++i) page.push_back(names[i]);
        reply={{"total",names.size()},{"names",page}};
        return true;
    }
    static bool select(const Json& args,Json& reply,std::string& error) {
        const auto it=args.find("ids");
        if (it==args.end() || !it->is_array() || it->size()>500) { error="Give up to 500 ids"; return false; }
        std::vector<CCustomObject*> objects;
        for (auto& entry:*it) {
            auto* object=locate({{"id",entry}},error);
            if (!object) return false;
            objects.push_back(object);
        }
        Scene->SelectObjects(false,OBJCLASS_DUMMY);
        Fbox all;
        all.invalidate();
        for (auto* object:objects) {
            object->Select(true);
            Fbox box;
            if (object->GetBox(box)) all.merge(box);
            else all.modify(object->GetPosition());
        }
        if (!objects.empty() && args.value("focus",Json())==true) UI->CurrentView().m_Camera.ZoomExtents(all);
        if (!objects.empty()) ExecCommand(COMMAND_CHANGE_TARGET,objects.front()->FClassID);
        ExecCommand(COMMAND_UPDATE_PROPERTIES);
        UI->RedrawScene();
        reply={{"selected",objects.size()}};
        return true;
    }
    static bool look(const Json& args,Json& reply,std::string& error) {
        auto& camera=UI->CurrentView().m_Camera;
        Fvector position=camera.GetPosition(),target;
        if (args.contains("position") && !vector(args,"position",position)) { error="position needs three numbers"; return false; }
        Fvector angles=camera.GetHPB();
        if (args.contains("target")) {
            if (!vector(args,"target",target)) { error="target needs three numbers"; return false; }
            Fvector direction;
            direction.sub(target,position);
            if (direction.magnitude()<.01f) { error="target equals position"; return false; }
            float h,p;
            direction.normalize().getHP(h,p);
            angles.set(h,p,0);
        }
        if (args.contains("seconds") && args["seconds"].is_number() && args["seconds"]>0.) { fly(position,angles,args["seconds"]); reply={{"flies",true}}; return true; }
        camera.Set(angles,position);
        UI->RedrawScene();
        reply={{"position",array(camera.GetPosition())},{"direction",array(camera.GetDirection())}};
        return true;
    }

    // Wait for the scene tab, idle tools and the asynchronous inspector.
    static Task scene(std::function<bool(Json&,std::string&)> run) {
        return [run,shown=false](Json& reply,std::string& error) mutable {
            auto& workspace=Workspace::get();
            if (auto reason=workspace.busy();!reason.empty()) { error=reason; return true; }
            if (!Project::get().currentRegion()) { error="Open a level first"; return true; }
            if (workspace.hasAsset()) {
                if (!shown) workspace.showScene();
                shown=true;
                return false;
            }
            if (UI->GetEState()!=esEditScene || !MainForm->GetPropertiesForm()->PropUpdateIsCompleted) return false;
            run(reply,error);
            return true;
        };
    }
    static Task once(std::function<void(Json&,std::string&)> run) {
        return [run](Json& reply,std::string& error){ run(reply,error); return true; };
    }
    static bool inside(const std::string& path,std::filesystem::path& out) {
        namespace fs=std::filesystem;
        std::error_code ec;
        const auto root=fs::weakly_canonical(fs::current_path(ec),ec);
        out=fs::weakly_canonical(root/fs::u8path(path),ec);
        if (ec || !fs::is_regular_file(out,ec)) return false;
        const auto relative=out.lexically_relative(root);
        return !relative.empty() && *relative.begin()!=".." && !relative.is_absolute();
    }
    static Task open(const Json& args) {
        const auto level=text(args,"level"),model=text(args,"model");
        auto file=text(args,"file");
        // A new blueprint, empty or from a ready one
        if (const auto fresh=text(args,"blueprint");!fresh.empty()) {
            const auto path=Blueprint::create(fresh.c_str(),text(args,"example"));
            if (path.empty()) return once([](Json&,std::string& error) {
                error="A new blueprint needs a free name of small Latin letters, an example is one of:";
                for (auto& e:Blueprint::examples()) error+=" "+e.first;
            });
            file="rawdata/blueprints/"+path.filename().string();
        }
        if (!level.empty()) return [level,requested=false](Json& reply,std::string& error) mutable {
            if (!requested) {
                if (auto reason=Workspace::get().busy();!reason.empty()) { error=reason; return true; }
                if (Scene->IsUnsaved()) { error="Save or undo the open level first"; return true; }
                if (!Project::get().open(level)) { error="No level '"+level+"' in this project"; return true; }
                Workspace::get().showScene();
                return !(requested=true);
            }
            if (Project::get().pending()) return false;
            const char* now=Project::get().currentRegion();
            if (!now || level!=now) error="The level did not open";
            else reply=summary();
            return true;
        };
        return [file,model,frame=0](Json& reply,std::string& error) mutable {
            auto& workspace=Workspace::get();
            if (!frame++) {
                if (auto reason=workspace.busy();!reason.empty()) { error=reason; return true; }
                if (!model.empty()) workspace.openVisual(native(model).c_str());
                else {
                    std::filesystem::path path;
                    if (!inside(file,path)) { error="No file '"+file+"' in this project"; return true; }
                    if (path.extension()==".level") { error="Open levels by name"; return true; }
                    workspace.open(path.string().c_str());
                }
                if (!workspace.opening()) error="The editor cannot open this file";
                return !error.empty();
            }
            if (workspace.opening()) return false;
            reply={{"documents",workspace.describe()}};
            return true;
        };
    }
    static Task capture(const Json& args) {
        const auto path=text(args,"path");
        return [path,frame=0](Json& reply,std::string& error) mutable {
            // Let a new camera or tab settle before reading the back buffer.
            if (++frame<4) return false;
            if (frame==4) { IXCaptureFrame(native(path).c_str()); return false; }
            const int result=IXCaptureResult();
            if (result==1) return false;
            if (result<0) error="The editor could not save the frame";
            else reply={{"path",path}};
            return true;
        };
    }
    // A value of a wrong kind would close the editor: its JSON has no exceptions
    static std::string wrong(const std::string& op,const Json& args) {
        static const std::map<std::string,std::pair<const char*,const char*>> rules={ // flags and numbers
            {"timeline",{" play stop rest "," length track time "}},{"mixer",{" show mute solo "," volume lows highs reverb room echo delay duck_by "}},
            {"interface",{" delete blueprint save ",""}},{"theme",{" light ",""}},{"material",{""," surface "}},{"assets",{""," x y offset limit "}}};
        const auto rule=rules.find(op);
        if (rule==rules.end()) return {};
        for (auto& [key,value]:args.items()) {
            const auto name=" "+key+" ";
            if (strstr(rule->second.first,name.c_str()) && !value.is_boolean()) return key+" is true or false";
            if (strstr(rule->second.second,name.c_str()) && !value.is_number()) return key+" is a number";
        }
        if (op=="material") for (auto* key:{"texture","shader"}) if (args.contains(key) && !args[key].is_string()) return std::string(key)+" is a text";
        if (op=="timeline" && args.contains("value") && (!args["value"].is_array() || std::any_of(args["value"].begin(),args["value"].end(),[](auto& v){ return !v.is_number(); }))) return "value is a list of numbers";
        return {};
    }
public:
    static Task start(const std::string& op,const Json& args) {
        if (auto why=wrong(op,args);!why.empty()) return once([why](Json&,std::string& error){ error=why; });
        if (const auto it=more.find(op);it!=more.end()) return it->second(args);
        if (op=="status") return once([](Json& reply,std::string&){ reply=summary(); });
        if (op=="find") return once([args](Json& reply,std::string& error){ find(args,reply,error); });
        if (op=="library") return once([args](Json& reply,std::string& error){ library(args,reply,error); });
        if (op=="assets") return once([args](Json& reply,std::string& error){ Catalog::get().serve(args,reply,error); });
        if (op=="inspect") return scene([args](Json& reply,std::string& error){ return inspect(args,reply,error); });
        if (op=="edit") return scene([args](Json& reply,std::string& error){ return edit(args,reply,error); });
        if (op=="select") return scene([args](Json& reply,std::string& error){ return select(args,reply,error); });
        if (op=="camera") return scene([args](Json& reply,std::string& error){ return look(args,reply,error); });
        if (op=="undo" || op=="redo") return once([op](Json& reply,std::string& error) {
            if (auto reason=Workspace::get().busy();!reason.empty()) { error=reason; return; }
            if (!Workspace::get().travel(op=="redo")) error="Nothing to "+op;
            else reply={{"revision",history.revision},{"unsaved",Scene->IsUnsaved()}};
        });
        if (op=="save") return once([](Json& reply,std::string& error) {
            auto& workspace=Workspace::get();
            if (auto reason=workspace.busy();!reason.empty()) { error=reason; return; }
            const bool asset=workspace.hasAsset();
            if (!asset && !Project::get().currentRegion()) { error="Open a level first"; return; }
            if (asset ? !workspace.saveActive() : !ExecCommand(COMMAND_SAVE)) error="The editor could not save";
            else reply={{"saved",asset?"document":"level"},{"unsaved",Scene->IsUnsaved()}};
        });
        if (op=="open") return open(args);
        if (op=="capture") return capture(args);
        if (op=="compile") return scene([args](Json& reply,std::string& error) {
            const auto mode=text(args,"mode");
            if (mode!="build" && mode!="light" && mode!="verify" && mode!="ways") error="mode must be build, light, ways or verify";
            else if (Scene->IsUnsaved()) error="Save the level first";
            else if (playing()) error="Stop the game first";
            else if (!Workspace::get().compile(mode.c_str())) error="The build did not start";
            else reply={{"started",mode}};
            return error.empty();
        });
        if (op=="play") return scene([](Json& reply,std::string& error) {
            if (playing()) error="The game is already running";
            else if (!Workspace::get().play()) error="Play did not start";
            else reply={{"playing",true}};
            return error.empty();
        });
        // The running game: opens its page, starts the whole world, runs a piece of Lua in the scene
        if (op=="world") return once([](Json& reply,std::string& error) {
            if (playing()) { error="The game is already running"; return; }
            if (!worldFolder()) { error="The whole world is not prepared"; return; }
            Workspace::get().openGame()->start("");
            reply={{"starting",true}};
        });
        if (op=="live") {
            auto answer=std::make_shared<std::pair<int,std::string>>(0,"");
            if (!stage.link.open()) return once([](Json&,std::string& error){ error="The game is not running or still loads"; });
            stage.link.run(text(args,"code"),[answer](bool ok,const std::string& t){ *answer={ok?1:2,t}; });
            return [answer,until=GetTickCount64()+15000](Json& reply,std::string& error) {
                if (!answer->first && GetTickCount64()<until) return false;
                if (!answer->first) { error="The game does not answer"; return true; }
                if (answer->first==2) error=answer->second;
                else { auto json=Json::parse(answer->second,nullptr,false); reply={{"answer",json.is_discarded()?Json(answer->second):json}}; }
                return true;
            };
        }
        if (op=="interface") return once([args](Json& reply,std::string& error) {
            if (const auto name=text(args,"new");!name.empty() && Interface::create(name.c_str()).empty()) { error="This name can not be used"; return; }
            for (auto* key:{"new","open"}) if (const auto name=text(args,key);!name.empty()) { openWindow(name); reply={{"opened",name}}; return; }
            auto* page=dynamic_cast<Interface*>(Workspace::get().current());
            if (page) page->serve(args,reply,error); else error="Open an interface first";
        });
        if (op=="timeline") return once([args](Json& reply,std::string& error){ Timeline::get().serve(args,reply,error); });
        if (op=="mixer") return once([args](Json& reply,std::string& error){ Mixer::get().serve(args,reply,error); });
        if (op=="places") return placesTask(args);
        if (op=="land") return landTask(args);
        if (op=="hand") return handTask(args);
        if (op=="regions") return regionsTask(args);
        if (op=="nature") return natureTask(args);
        if (op=="mods") return modsTask(args);
        if (op=="tuning") return tuningTask(args);
        if (op=="factions") return factionsTask(args);
        if (op=="properties") return once([args](Json& reply,std::string& error){ GammaSDK::Properties::get().serve(args,reply,error); if (error.empty()) Workspace::get().showThing(); });
        // The look of the editor: {"light":true} or false, {} tells it
        if (op=="theme") return once([args](Json& reply,std::string&) {
            auto& theme=CUIThemeManager::Get();
            if (args.contains("light")) theme.Switch(args.value("light",false)?1:0);
            reply={{"light",(theme.Wanted<0?theme.ThemeID:theme.Wanted)==1}};
        });
        // The surfaces of the opened model: {} tells them, {surface,texture,shader,relief,shine,kind,bump,detail,repeat} changes one
        if (op=="material") return once([args](Json& reply,std::string& error) {
            auto* look=Workspace::get().material();
            if (!look) { error="Open a model first"; return; }
            if (args.contains("surface") && !look->set(args.value("surface",0),args,error)) return;
            reply={{"model",look->name()},{"surfaces",look->tell()},{"unsaved",look->dirty()}};
        });
        if (op=="import") return once([args](Json& reply,std::string& error) {
            const std::filesystem::path file(reinterpret_cast<const char8_t*>(text(args,"file").c_str()));
            std::error_code bad;
            if (!std::filesystem::is_regular_file(file,bad) || !Importer::get().drop(file)) error="Give a .glb, .blend or .bsp file";
            else reply={{"importing",file.filename().string()}};
        });
        // {map} puts an imported map on the scene, {} finds where people walk from the start points
        if (op=="ways") return scene([args](Json& reply,std::string& error) {
            if (playing()) error="Stop the game first";
            else if (const auto name=text(args,"map");!name.empty()) Importer::place(native(name),reply,error);
            else Ways::find(reply,error);
            return error.empty();
        });
        if (op=="stop") return once([](Json& reply,std::string&){ stopGame(); reply={{"playing",playing()}}; });
        return {};
    }

private:
    void drop() {
        DisconnectNamedPipe(pipe);
        connected=false;
        input.clear();
        output.clear();
        task=nullptr;
        IXQuietDialogs(false);
    }
    void finish(Json reply,const std::string& error) {
        Json answer={{"id",id}};
        if (error.empty()) answer["result"]=std::move(reply);
        else answer["error"]=error;
        {
            std::lock_guard guard(logLock);
            if (!problems.empty()) answer["log"]=problems;
            problems.clear();
        }
        output+=answer.dump(-1,' ',false,Json::error_handler_t::replace)+"\n";
        task=nullptr;
        IXQuietDialogs(false);
    }
    void receive() {
        const auto end=input.find('\n');
        if (end==std::string::npos) { if (input.size()>limit) drop(); return; }
        const Json request=Json::parse(input.substr(0,end),nullptr,false);
        input.erase(0,end+1);
        {
            std::lock_guard guard(logLock);
            problems.clear();
        }
        id=nullptr;
        if (!request.is_object()) { finish({},"Invalid JSON"); return; }
        if (request.contains("id")) id=request["id"];
        const auto op=text(request,"op");
        const auto args=request.find("args");
        task=start(op,args!=request.end() && args->is_object()?*args:Json::object());
        if (!task) { finish({},"Unknown request '"+op+"'"); return; }
        started=GetTickCount64();
        IXQuietDialogs(true);
    }
public:
    bool open() {
        char name[64]="GammaRayEditor";
        const DWORD size=GetEnvironmentVariableA("GRE_BRIDGE",name,sizeof(name));
        if (size>=sizeof(name) || strspn(name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")!=strlen(name)) return false;
        pipe=CreateNamedPipeA((std::string("\\\\.\\pipe\\")+name).c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,65536,65536,0,nullptr);
        if (pipe==INVALID_HANDLE_VALUE) {
            Msg("* GRE bridge: %s is used by another editor",name);
            return false;
        }
        xrLogger::AddLogCallback(onLog);
        Msg("GRE bridge: ready as %s",name);
        return true;
    }
    void close() {
        if (pipe==INVALID_HANDLE_VALUE) return;
        xrLogger::RemoveLogCallback(onLog);
        IXQuietDialogs(false);
        CloseHandle(pipe);
        pipe=INVALID_HANDLE_VALUE;
    }
    void pump() {
        if (pipe==INVALID_HANDLE_VALUE) return;
        if (!connected) {
            if (!ConnectNamedPipe(pipe,nullptr)) {
                const DWORD error=GetLastError();
                if (error==ERROR_NO_DATA) { DisconnectNamedPipe(pipe); return; }
                if (error!=ERROR_PIPE_CONNECTED) return;
            } else return;
            connected=true;
        }
        char buffer[16384];
        DWORD size=0;
        if (ReadFile(pipe,buffer,sizeof(buffer),&size,nullptr)) input.append(buffer,size);
        else if (GetLastError()!=ERROR_NO_DATA) { drop(); return; }
        if (!task && output.empty()) receive();
        if (task) {
            // The editor pauses drawing while the pointer is outside of it.
            EDevice->b_is_Active=true;
            awake=true;
            Json reply;
            std::string error;
            if (task(reply,error)) finish(std::move(reply),error);
            else if (GetTickCount64()-started>300000) finish({},"The editor did not finish in five minutes");
        } else if (awake && output.empty()) {
            awake=false;
            if (SDL_GetMouseFocus()!=g_AppInfo.Window) EDevice->b_is_Active=!!psDeviceFlags.test(rsDeviceActive);
        }
        while (!output.empty()) {
            const DWORD part=DWORD((std::min)(output.size(),size_t(4096)));
            if (!WriteFile(pipe,output.data(),part,&size,nullptr)) { drop(); return; }
            if (!size) break;
            output.erase(0,size);
        }
    }
};
inline Bridge bridge;
}
