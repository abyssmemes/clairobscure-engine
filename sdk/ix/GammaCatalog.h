#pragma once
// The library: everything that the game has, by kinds, with pictures and search, and the way from it into the running
// scene. The folder tree, tiles, favorites and dragging into the view follow the Content Browser of Unreal.
#include "GammaGame.h"
#include "GammaBlueprint.h"
#include "GammaThumbnail.h"
#include "GammaPlace.h"
#include "GammaThings.h"
#include "GammaProperties.h"

namespace GammaSDK {
inline std::function<void(const std::string& model)> openModel;
inline std::function<bool(const std::string& motion,const std::string& from)> openMotion; // on a model that knows it
inline std::function<bool(const std::string& texture)> wearMatter; // onto the chosen surface of the opened model
inline std::function<void()> importFile;
inline std::function<void(const std::string& name)> openWindow;
inline std::function<void()> showProperties;

class Catalog {
    enum Kind { Thing, Model, Sound, Particle, Texture, Script, Window, Motion, Matter };
    struct Entry {
        Kind kind;
        std::string group,name,title,words; // words: what the search looks in, in small letters
        std::string picture;
        bool carried=false; // lies in a pocket
        int line=0; // of a script
        std::string from; // the file of a motion
        std::string key() const { return std::string(1,"imsptcuax"[kind])+":"+(from.empty()?"":from+"|")+name; }
        bool puts() const { return kind!=Texture && kind!=Script && kind!=Window && kind!=Motion && kind!=Matter; }
    };
    struct Folder { std::string name,path; std::map<std::string,Folder> inside; int count=0; };

    std::vector<Entry> all;
    std::vector<int> shown;
    std::vector<std::string> favorites,recent;
    Folder root;
    std::string folder;
    char search[128]{};
    float tile=92;
    bool ready=false,stale=true;
    int chosen=-1,dragged=-1;
    bool aimed=false;
    ULONGLONG nextAim=0;
    ref_sound sound;

    static std::filesystem::path cache() { return std::filesystem::current_path()/"cache"/"library"; }
    static std::filesystem::path marks() { return std::filesystem::current_path()/"library.txt"; }
    static std::string low(std::string s) { for (auto& c:s) if (c>='A' && c<='Z') c+=32; return s; }
    static std::string quote(const std::string& s) {
        std::string out="\"";
        for (char c:s) { if (c=='"' || c=='\\') out+='\\'; out+=c; }
        return out+'"';
    }
    void add(Entry e) {
        e.words=low(e.title+" "+e.name+" "+e.group);
        all.push_back(std::move(e));
    }
    // The folder in the game is the folder here
    void files(const char* from,const char* mask,Kind kind,const char* title) {
        FS_FileSet found;
        FS.file_list(found,from,FS_ListFiles|FS_ClampExt,mask);
        // A picture with a relief is a material: the engine takes the rest of it by the name
        std::unordered_set<std::string> names;
        if (kind==Texture) for (auto& f:found) names.insert(low(f.name.c_str()));
        for (auto& f:found) {
            if (kind==Texture && names.count(low(f.name.c_str())+"_bump")) {
                Entry m;
                m.kind=Matter;
                m.name=f.name.c_str();
                const auto cut=m.name.find('\\');
                m.title=m.name.substr(m.name.find_last_of('\\')+1);
                m.group="Materials"+(cut==std::string::npos?std::string():"/"+m.name.substr(0,cut));
                m.picture="t:"+m.name;
                add(std::move(m));
            }
            if (kind==Window && strstr(f.name.c_str(),"textures_descr")) continue;
            Entry e;
            e.kind=kind;
            e.name=f.name.c_str();
            const auto cut=e.name.find_last_of('\\');
            e.title=cut==std::string::npos?e.name:e.name.substr(cut+1);
            e.group=title;
            if (cut!=std::string::npos) for (size_t at=0,depth=0;depth<3 && at<cut;++depth) {
                const auto end=std::min(e.name.find('\\',at),cut);
                e.group+="/"+e.name.substr(at,end-at);
                at=end+1;
            }
            if (kind==Model) e.picture="m:"+e.name;
            if (kind==Texture) e.picture="t:"+e.name;
            add(std::move(e));
        }
    }
    void things() {
        Things::read([this](Things::One&& t) {
            Entry e;
            e.kind=Thing;
            e.group=std::move(t.group); e.name=t.section; e.title=t.title.empty()?t.section:t.title;
            auto& v=t.visual;
            if (v.size()>4 && !_stricmp(v.c_str()+v.size()-4,".ogf")) v.resize(v.size()-4);
            if (!v.empty()) e.picture="m:"+low(v);
            e.carried=!t.icons.empty();
            if (e.carried) { // its icon
                e.picture="a:"+low(t.icons);
                for (int i:{t.x,t.y,t.w,t.h}) e.picture+="|"+std::to_string(i);
            }
            add(std::move(e));
        });
    }
    // Functions that the old scripts of the game give to others, by the script they are in
    void scripts() {
        string_path root;
        FS.update_path(root,"$game_data$","scripts\\");
        FS_FileSet found;
        FS.file_list(found,root,FS_ListFiles,"*.script");
        auto bunch=[](const std::string& s)->std::string {
            auto starts=[&](const char* w) { return !s.compare(0,strlen(w),w); };
            if (s=="xr_conditions") return "Conditions";
            if (s=="xr_effects") return "Effects";
            if (starts("dialog")) return "Dialogs/"+s;
            if (starts("ui_")) return "Interface/"+s;
            if (starts("task") || starts("tasks")) return "Tasks/"+s;
            if (starts("sim_") || starts("smart_") || starts("alife")) return "A-Life/"+s;
            if (starts("xr_") || starts("sr_") || starts("mob_") || starts("ph_") || starts("state_mgr")) return "Schemes/"+s;
            if (starts("bind_")) return "Objects/"+s;
            return "Other/"+std::string(1,s[0])+"/"+s;
        };
        for (auto& f:found) {
            std::string file=f.name.c_str();
            if (file.find('\\')!=std::string::npos) continue;
            const auto stem=low(file.substr(0,file.find_last_of('.')));
            if (stem.empty()) continue;
            auto* in=FS.r_open((std::string(root)+file).c_str());
            if (!in) continue;
            const char* p=static_cast<const char*>(in->pointer());
            const char* end=p+in->length();
            const auto group="Scripts/"+bunch(stem);
            for (int line=1;p<end;++line) {
                const char* next=static_cast<const char*>(memchr(p,'\n',end-p));
                if (!next) next=end;
                if (next-p>10 && !memcmp(p,"function ",9)) {
                    const char* a=p+9;
                    while (a<next && *a==' ') ++a;
                    const char* b=a;
                    while (b<next && (isalnum(u8(*b)) || *b=='_')) ++b;
                    const char* c=b;
                    while (c<next && *c==' ') ++c;
                    if (b>a && c<next && *c=='(') if (const char* d=static_cast<const char*>(memchr(c,')',next-c))) {
                        Entry e;
                        e.kind=Script; e.group=group; e.line=line;
                        const std::string own(a,b);
                        e.name=stem=="_g"?own:stem+"."+own;
                        e.title=own+std::string(c,d+1);
                        add(std::move(e));
                    }
                }
                p=next+1;
            }
            FS.r_close(in);
        }
    }
    // Animations lie many in one file. Their names are read once, by pieces, and kept in the folder of the project
    struct Bunch { u32 size=0; std::vector<std::string> names; };
    std::map<std::string,Bunch> motions;
    std::vector<std::pair<std::string,u32>> unread;
    bool motionsKnown=false;
    static std::filesystem::path motionList() { return cache()/"animations.txt"; }
    void findMotions() {
        motionsKnown=true;
        std::map<std::string,Bunch> before;
        std::ifstream in(motionList());
        for (std::string line;std::getline(in,line);) {
            const auto a=line.find('|'),b=a==std::string::npos?a:line.find('|',a+1);
            if (b==std::string::npos) continue;
            auto& one=before[line.substr(0,a)];
            one.size=u32(atoi(line.c_str()+a+1));
            std::istringstream list(line.substr(b+1));
            for (std::string n;std::getline(list,n,',');) one.names.push_back(n);
        }
        FS_FileSet found;
        FS.file_list(found,_game_meshes_,FS_ListFiles,"*.omf");
        for (auto& f:found) {
            string_path path;
            FS.update_path(path,_game_meshes_,f.name.c_str());
            const auto* file=FS.exist(path);
            if (!file) continue;
            const auto it=before.find(f.name.c_str());
            if (it!=before.end() && it->second.size==file->size_real) motions[it->first]=std::move(it->second);
            else unread.push_back({f.name.c_str(),file->size_real});
        }
    }
    void readMotions() {
        if (unread.empty()) return;
        const auto from=GetTickCount64();
        while (!unread.empty() && GetTickCount64()-from<15) {
            const auto [name,size]=unread.back();
            unread.pop_back();
            auto& one=motions[name];
            one.size=size;
            string_path path;
            FS.update_path(path,_game_meshes_,name.c_str());
            auto* in=FS.r_open(path);
            if (!in) continue;
            if (auto* list=in->open_chunk(14)) {
                const u32 count=list->find_chunk(0)?list->r_u32():0;
                string512 text;
                for (u32 i=1;i<=count && i<20000 && list->find_chunk(i);++i) { list->r_stringZ(text,sizeof(text)); if (*text) one.names.push_back(text); }
                list->close();
            }
            FS.r_close(in);
        }
        if (!unread.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(cache(),ec);
        std::ofstream out(motionList());
        for (auto& [name,one]:motions) { out<<name<<"|"<<one.size<<"|"; for (auto& n:one.names) out<<n<<","; out<<"\n"; }
        gather();
    }
    void gather() {
        if (!motionsKnown) findMotions();
        const auto from=GetTickCount64();
        all.clear();
        things();
        scripts();
        files(_game_meshes_,"*.ogf",Model,"Models");
        files(_game_sounds_,"*.ogg",Sound,"Sounds");
        files(_game_textures_,"*.dds",Texture,"Textures");
        string_path windows;
        FS.update_path(windows,"$game_config$","ui\\");
        files(windows,"*.xml",Window,"Interface");
        for (auto& [file,one]:motions) for (auto& n:one.names) {
            Entry e;
            e.kind=Motion; e.name=e.title=n; e.from=file;
            e.group="Animations/"+file.substr(0,file.find_last_of('.'));
            std::replace(e.group.begin(),e.group.end(),'\\','/');
            add(std::move(e));
        }
        auto effect=[&](const char* name,const char* group) {
            Entry e;
            e.kind=Particle; e.name=name;
            const auto cut=e.name.find('\\');
            e.group=std::string("Particles/")+group+(cut==std::string::npos?"":"/"+e.name.substr(0,cut));
            e.title=e.name.substr(e.name.find_last_of('\\')+1);
            add(std::move(e));
        };
        auto& lib=RImplementation.PSLibrary;
        for (auto it=lib.FirstPGD();it!=lib.LastPGD();++it) effect((*it)->m_Name.c_str(),"Groups");
        for (auto it=lib.FirstPED();it!=lib.LastPED();++it) effect((*it)->m_Name.c_str(),"Effects");
        std::sort(all.begin(),all.end(),[](const Entry& a,const Entry& b) {
            return a.group!=b.group?a.group<b.group:_stricmp(a.title.c_str(),b.title.c_str())<0; });
        root=Folder();
        for (auto& e:all) {
            auto* at=&root;
            ++at->count;
            for (size_t p=0;p<=e.group.size();) {
                const auto end=std::min(e.group.find('/',p),e.group.size());
                auto& next=at->inside[e.group.substr(p,end-p)];
                if (next.name.empty()) { next.name=e.group.substr(p,end-p); next.path=e.group.substr(0,end); }
                at=&next;
                ++at->count;
                p=end+1;
            }
        }
        stale=true;
        chosen=dragged=-1;
        Msg("GRE library: %d entries in %d ms",int(all.size()),int(GetTickCount64()-from));
    }
    void readMarks() {
        std::ifstream in(marks());
        for (std::string line;std::getline(in,line);) {
            if (line.size()<4) continue;
            if (line[0]=='*') favorites.push_back(line.substr(2));
            else if (line[0]=='-') recent.push_back(line.substr(2));
        }
    }
    void writeMarks() {
        std::ofstream out(marks());
        for (auto& s:favorites) out<<"* "<<s<<"\n";
        for (auto& s:recent) out<<"- "<<s<<"\n";
    }
    bool favorite(const Entry& e) const { return std::find(favorites.begin(),favorites.end(),e.key())!=favorites.end(); }
    void like(const Entry& e) {
        const auto key=e.key();
        const auto it=std::find(favorites.begin(),favorites.end(),key);
        if (it!=favorites.end()) favorites.erase(it); else favorites.push_back(key);
        writeMarks();
        if (folder=="*") stale=true;
    }
    void used(const Entry& e) {
        const auto key=e.key();
        recent.erase(std::remove(recent.begin(),recent.end(),key),recent.end());
        recent.insert(recent.begin(),key);
        if (recent.size()>40) recent.resize(40);
        writeMarks();
        if (folder=="-") stale=true;
    }
    void sift() {
        stale=false;
        shown.clear();
        chosen=-1;
        std::vector<std::string> words;
        std::istringstream in(low(Blueprint::typed(search)));
        for (std::string w;in>>w;) words.push_back(w);
        auto fits=[&](const Entry& e) {
            for (auto& w:words) if (e.words.find(w)==std::string::npos) return false;
            return true;
        };
        if (folder=="*" || folder=="-") {
            std::unordered_map<std::string,int> places;
            for (int i=0;i<int(all.size());++i) places[all[i].key()]=i;
            for (auto& key:folder=="*"?favorites:recent) {
                const auto it=places.find(key);
                if (it!=places.end() && fits(all[it->second])) shown.push_back(it->second);
            }
            return;
        }
        for (int i=0;i<int(all.size());++i) {
            const auto& e=all[i];
            if (!folder.empty() && (e.group.compare(0,folder.size(),folder) || e.group.size()>folder.size() && e.group[folder.size()]!='/')) continue;
            if (fits(e)) shown.push_back(i);
        }
        // What is called so stands before what only lies in such a folder
        if (!words.empty()) std::stable_sort(shown.begin(),shown.end(),[&](int a,int b) {
            auto rank=[&](int i) { const auto t=low(all[i].title); return !t.compare(0,words[0].size(),words[0])?0:t.find(words[0])!=std::string::npos?1:2; };
            return rank(a)<rank(b); });
    }

    void tree(Folder& at) {
        for (auto& [name,f]:at.inside) {
            ImGuiTreeNodeFlags flags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_OpenOnDoubleClick|ImGuiTreeNodeFlags_SpanAvailWidth;
            if (f.inside.empty()) flags|=ImGuiTreeNodeFlags_Leaf;
            if (folder==f.path) flags|=ImGuiTreeNodeFlags_Selected;
            const bool open=ImGui::TreeNodeEx(f.path.c_str(),flags,"%s",name.c_str());
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { folder=f.path; stale=true; }
            ImGui::SameLine();
            ImGui::TextDisabled("%d",f.count);
            if (open) { tree(f); ImGui::TreePop(); }
        }
    }
    static ImU32 tint(Kind kind) {
        static const ImU32 colors[]={IM_COL32(79,140,201,255),IM_COL32(86,160,110,255),IM_COL32(196,150,64,255),IM_COL32(170,96,180,255),IM_COL32(170,80,72,255),IM_COL32(72,160,160,255),IM_COL32(150,150,160,255),IM_COL32(214,120,60,255),IM_COL32(120,170,60,255)};
        return colors[kind];
    }
    void picture(const Entry& e,ImVec2 at,float side) {
        auto* draw=ImGui::GetWindowDrawList();
        if (!e.picture.empty()) if (auto* view=Thumbnails::get().find(e.picture)) {
            draw->AddImage(view,at,ImVec2(at.x+side,at.y+side));
            return;
        }
        const char* sign=e.kind==Motion?">":e.kind==Script?"f":e.kind==Window?"#":e.kind==Sound?"~":e.kind==Particle?"*":e.picture.empty()?e.title.c_str():"";
        char letter[5]{};
        for (int i=0;i<4 && sign[i] && (!i || (sign[i]&0xC0)==0x80);++i) letter[i]=sign[i];
        const float size=side*.42f;
        const auto wide=ImGui::GetFont()->CalcTextSizeA(size,1e9f,0,letter);
        draw->AddText(ImGui::GetFont(),size,ImVec2(at.x+(side-wide.x)*.5f,at.y+(side-wide.y)*.5f),ImGui::GetColorU32(ImGuiCol_TextDisabled),letter);
    }
    static const char* verb(Kind kind) { return kind==Sound?"Play in the scene":kind==Particle?"Show in the scene":"Put into the scene"; }
    Placer placer;
    void put(const Entry& e,float x,float y) {
        if (!e.puts()) return;
        if (Placer::shown()) {
            note.clear();
            if (placer.put(e.kind,e.name,x,y,note)) used(e);
            return;
        }
        if (!GameView::live()) { note="Open the scene, things are put into it"; return; }
        if (e.kind==Model && !Thumbnails::solid(e.name)) { note=e.title+" has no body for physics, it cannot lie in the world by itself"; return; }
        static const char* kinds[]={"thing","model","sound","particle"};
        note.clear();
        GameView::tell("gre_live.place(\""+std::string(kinds[e.kind])+"\","+quote(e.name)+","+std::to_string(x)+","+std::to_string(y)+")");
        used(e);
    }
    void open(const Entry& e) {
        if (e.kind==Script && openScript) { const auto dot=e.name.find('.'); openScript((dot==std::string::npos?std::string("_g"):e.name.substr(0,dot))+".script","",e.line,""); used(e); }
        else if (e.kind==Model && openModel) openModel(e.name);
        else if (e.kind==Motion) { if (openMotion && openMotion(e.name,e.from)) used(e); else note="No model is found for this animation"; }
        else if (e.kind==Matter) { if (wearMatter && wearMatter(e.name)) used(e); else note="Open a model first, the material goes onto its chosen surface"; }
        else if (e.kind==Window) { if (openWindow) openWindow(e.name); used(e); }
        else if (e.kind==Sound) { sound.create(e.name.c_str(),st_Effect,sg_Undefined); sound.play(nullptr,sm_2D); }
        else put(e,.5f,.5f);
    }
    static void properties(const Entry& e) {
        if (e.kind==Thing && Properties::get().show(e.name,e.title,e.picture) && showProperties) showProperties();
    }
    void menu(const Entry& e) {
        if (e.kind==Thing && ImGui::MenuItem("Properties")) properties(e);
        if (e.kind==Script && ImGui::MenuItem("Open the text")) open(e);
        if (e.puts() && ImGui::MenuItem(verb(e.kind),nullptr,false,GameView::live())) put(e,.5f,.5f);
        if (e.kind==Thing && ImGui::MenuItem("Give to the player",nullptr,false,GameView::live() && e.carried)) {
            GameView::tell("gre_live.give("+quote(e.name)+")");
            used(e);
        }
        if ((e.kind==Model || e.kind==Window) && ImGui::MenuItem("Open")) open(e);
        if (e.kind==Sound && ImGui::MenuItem("Listen")) open(e);
        if (e.kind==Motion && ImGui::MenuItem("Play on a model")) open(e);
        if (e.kind==Matter && ImGui::MenuItem("Put onto the opened model")) open(e);
        if (ImGui::MenuItem("Copy name")) ImGui::SetClipboardText(e.name.c_str());
        if (ImGui::MenuItem(favorite(e)?"Remove from favorites":"Add to favorites")) like(e);
    }
    void tiles() {
        const float gap=6,text=ImGui::GetTextLineHeight()*2+4,wide=tile+gap,high=tile+text+gap+4;
        const int columns=std::max(1,int(ImGui::GetContentRegionAvail().x/wide));
        if (shown.empty()) {
            ImGui::TextDisabled(all.empty() || folder.empty() || folder!="*"?"Nothing is called so":"Right click a thing to add it here");
            return;
        }
        ImGuiListClipper clipper;
        clipper.Begin((int(shown.size())+columns-1)/columns,high);
        while (clipper.Step()) for (int row=clipper.DisplayStart;row<clipper.DisplayEnd;++row) {
            const auto line=ImGui::GetCursorScreenPos();
            for (int c=0;c<columns;++c) {
                const int at=row*columns+c;
                if (at>=int(shown.size())) break;
                const int index=shown[at];
                const auto& e=all[index];
                const ImVec2 p(line.x+c*wide,line.y),q(p.x+tile,p.y+tile+text+4);
                ImGui::SetCursorScreenPos(p);
                ImGui::PushID(index);
                ImGui::InvisibleButton("##tile",ImVec2(tile,tile+text+4));
                const bool over=ImGui::IsItemHovered();
                if (ImGui::IsItemClicked(0) || ImGui::IsItemClicked(1)) chosen=index;
                if (over && ImGui::IsMouseReleased(0) && chosen==index && dragged<0) properties(e);
                if (over && ImGui::IsMouseDoubleClicked(0)) open(e);
                auto* draw=ImGui::GetWindowDrawList();
                draw->AddRectFilled(p,q,ImGui::GetColorU32(index==chosen?ImGuiCol_HeaderActive:over?ImGuiCol_HeaderHovered:ImGuiCol_FrameBg),4);
                picture(e,ImVec2(p.x+3,p.y+3),tile-6);
                draw->AddRectFilled(ImVec2(p.x,p.y+tile),ImVec2(q.x,p.y+tile+2),tint(e.kind));
                if (favorite(e)) draw->AddCircleFilled(ImVec2(q.x-9,p.y+9),4,IM_COL32(240,196,70,255));
                draw->PushClipRect(ImVec2(p.x+3,p.y+tile+3),ImVec2(q.x-3,q.y-1),true);
                draw->AddText(ImGui::GetFont(),ImGui::GetFontSize(),ImVec2(p.x+4,p.y+tile+3),ImGui::GetColorU32(ImGuiCol_Text),e.title.c_str(),nullptr,tile-8);
                draw->PopClipRect();
                if (!dropped && ImGui::BeginDragDropSource()) {
                    dragged=index;
                    ImGui::SetDragDropPayload(e.kind==Script?"GRE_CALL":"GRE_NAME",e.name.c_str(),e.name.size()+1);
                    const auto from=ImGui::GetCursorScreenPos();
                    ImGui::Dummy(ImVec2(64,64));
                    picture(e,from,64);
                    ImGui::TextUnformatted(e.title.c_str());
                    ImGui::EndDragDropSource();
                } else if (over && !ImGui::IsPopupOpen("##menu")) {
                    ImGui::BeginTooltip();
                    if (!e.picture.empty() && !e.carried) { const auto from=ImGui::GetCursorScreenPos(); ImGui::Dummy(ImVec2(192,192)); picture(e,from,192); }
                    ImGui::TextUnformatted(e.title.c_str());
                    if (e.name!=e.title) ImGui::TextDisabled("%s",e.name.c_str());
                    ImGui::TextDisabled("%s",e.group.c_str());
                    ImGui::EndTooltip();
                }
                if (ImGui::BeginPopupContextItem("##menu")) { menu(e); ImGui::EndPopup(); }
                ImGui::PopID();
            }
            ImGui::SetCursorScreenPos(line);
            ImGui::Dummy(ImVec2(columns*wide,high-ImGui::GetStyle().ItemSpacing.y));
        }
    }
    // Over the picture of the game a frame shows where the thing will stand
    void carry() {
        if (!ImGui::IsMouseDown(0)) dropped=false;
        if (dragged<0) return;
        float x=0,y=0;
        const Entry e=all[dragged];
        const bool cancel=ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (cancel) dropped=true; // the button is still down, the same tile must not start again
        Ivector2 at;
        if (e.puts() && Placer::shown()) {
            const bool inside=!refused && Placer::under(at);
            if (cancel || !ImGui::IsMouseDown(0)) {
                if (!cancel && placer.carrying() && inside) { placer.drop(); used(e); }
                else placer.cancel();
                dragged=-1;
                refused=false;
                if (cancel) ImGui::ClearDragDrop();
            } else if (inside) {
                note.clear();
                refused=!placer.carry(e.kind,e.name,at,note);
            } else placer.cancel();
            return;
        }
        const bool over=!cancel && e.puts() && GameView::under(x,y);
        if (cancel || !ImGui::IsMouseDown(0)) {
            if (aimed) GameView::tell("gre_live.aim()");
            aimed=false;
            if (over) put(e,x,y);
            dragged=-1;
            if (cancel) ImGui::ClearDragDrop();
            return;
        }
        const auto now=GetTickCount64();
        if (over && now>=nextAim && stage.link.busy()<3) {
            nextAim=now+40;
            aimed=true;
            stage.link.run("gre_live.aim("+std::to_string(x)+","+std::to_string(y)+")");
        } else if (!over && aimed) { aimed=false; GameView::tell("gre_live.aim()"); }
    }
    bool front=false,refused=false,dropped=false;
    void prepareAll() { if (!ready) { ready=true; readMarks(); gather(); } }
    std::string note;
public:
    static Catalog& get() { static Catalog one; return one; }
    bool carrying() const { return placer.carrying(); }
    void close() { sound.destroy(); Thumbnails::get().stop(); }
    size_t size() const { return all.size(); }
    void say(const std::string& text) { note=text; }
    void renew() { if (ready) gather(); }
    void image(const std::string& picture,ImVec2 at,float side) { Entry e; e.kind=Thing; e.picture=picture; this->picture(e,at,side); }
    // The properties of a kind of things, with the name and the picture that it has here
    void inspect(const std::string& section) {
        prepareAll();
        for (auto& e:all) if (e.kind==Thing && e.name==section) return properties(e);
        if (Properties::get().show(section) && showProperties) showProperties();
    }
    // A model that has just come into the project
    void show(const std::string& ref) {
        Thumbnails::get().forget("m:"+ref);
        ready=true;
        gather();
        folder="Models/imported";
        search[0]=0;
        note=ref.substr(ref.find_last_of('\\')+1)+" is imported, drag it into the scene";
        front=true;
        sift();
        for (int i=0;i<int(shown.size());++i) if (all[shown[i]].name==ref) chosen=i;
    }
    // Models that may know a motion: what lies beside its file first
    std::vector<std::string> beside(const std::string& file) const {
        std::vector<std::string> out,rest;
        const auto folder=file.substr(0,file.find_last_of('\\')+1),top=file.substr(0,file.find('\\')+1);
        for (auto& e:all) if (e.kind==Model) { if (!folder.empty() && !e.name.compare(0,folder.size(),folder)) out.push_back(e.name); else if (!top.empty() && !e.name.compare(0,top.size(),top)) rest.push_back(e.name); }
        out.insert(out.end(),rest.begin(),rest.end());
        // barman_animation is most likely of a barman
        std::vector<std::string> words;
        std::string word;
        for (char c:low(file.substr(folder.size()))+"_") if (isalpha(u8(c))) word+=c; else { if (word.size()>2 && word!="animation" && word!="animations" && word!="hud" && word!="hand" && word!="wpn" && word!="omf" && word!="anim") words.push_back(word); word.clear(); }
        auto rank=[&](const std::string& m) { const auto l=low(m); int n=0; for (auto& w:words) if (l.find(w)!=std::string::npos) ++n; return n; };
        std::stable_sort(out.begin(),out.end(),[&](auto& a,auto& b) { return rank(a)>rank(b); });
        return out;
    }
    // The same for programs: look through a folder, find, put into the scene. What is found is shown in the window too
    void serve(const nlohmann::json& args,nlohmann::json& reply,std::string& error) {
        auto text=[&](const char* key) { return args.contains(key) && args[key].is_string()?args[key].get<std::string>():std::string(); };
        prepareAll();
        const auto wanted=text("put"),opened=text("open");
        if (!opened.empty()) {
            const auto it=std::find_if(all.begin(),all.end(),[&](const Entry& e) { return e.key()==opened; });
            if (it==all.end()) { error="No such key in the library"; return; }
            note.clear();
            open(Entry(*it));
            if (note.empty()) reply={{"opened",opened}}; else error=note;
            return;
        }
        if (!wanted.empty()) {
            const auto it=std::find_if(all.begin(),all.end(),[&](const Entry& e) { return e.key()==wanted; });
            if (it==all.end()) { error="No such key in the library"; return; }
            put(*it,args.value("x",.5f),args.value("y",.5f));
            if (note.empty()) reply={{"put",wanted}}; else error=note;
            return;
        }
        folder=text("folder");
        strncpy_s(search,text("search").c_str(),_TRUNCATE);
        front=true;
        sift();
        auto list=nlohmann::json::array();
        const int from=std::clamp(args.value("offset",0),0,int(shown.size())),count=std::clamp(args.value("limit",30),1,200);
        for (int i=from;i<int(shown.size()) && i<from+count;++i) {
            const auto& e=all[shown[i]];
            list.push_back({{"key",e.key()},{"title",e.title},{"folder",e.group}});
        }
        reply={{"total",shown.size()},{"found",std::move(list)}};
    }
    void draw() {
        Thumbnails::get().tick();
        if (auto* beside=ImGui::FindWindowByName("Content Browser")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Library")) {
            prepareAll();
            readMotions();
            if (stale) sift();
            if (ImGui::BeginTable("##library",2,ImGuiTableFlags_Resizable,ImVec2(-.001f,-.001f))) {
                ImGui::TableSetupColumn("##tree",ImGuiTableColumnFlags_WidthFixed,230);
                ImGui::TableSetupColumn("##tiles",ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::BeginChild("##folders")) {
                    if (ImGui::Selectable("Favorites",folder=="*")) { folder="*"; stale=true; }
                    if (ImGui::Selectable("Recent",folder=="-")) { folder="-"; stale=true; }
                    if (ImGui::Selectable("Everything",folder.empty())) { folder.clear(); stale=true; }
                    tree(root);
                }
                ImGui::EndChild();
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(260);
                if (ImGui::InputTextWithHint("##search","find",search,sizeof(search))) stale=true;
                ImGui::SameLine();
                ImGui::SetNextItemWidth(110);
                ImGui::SliderFloat("##size",&tile,56,180,"size %.0f");
                ImGui::SameLine();
                if (importFile && ImGui::Button("Import")) importFile();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("A .glb or .blend file. Dropping it on the window does the same");
                ImGui::SameLine();
                if (!note.empty()) ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str());
                else ImGui::TextDisabled("%d. Drag into the scene, a double click opens or plays",int(shown.size()));
                if (ImGui::BeginChild("##tiles")) tiles();
                ImGui::EndChild();
                ImGui::EndTable();
            }
        }
        ImGui::End();
        carry();
    }
};
}
