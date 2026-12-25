#pragma once
#include "GammaGraphCompiler.h"
#include "GammaGame.h"
#include "../xrEUI/ImNodeEditor/imnodes.h"

namespace GammaSDK {
// The sheet of a blueprint. While the game runs it shows where the run goes and what is in the wires, and a saved graph
// goes into the scene at once, with its variables and waits kept.
class Blueprint final: public Asset {
    using Json=BP::Json;
    struct Scope {
        ImNodesContext* previous=ImNodes::GetCurrentContext();
        explicit Scope(ImNodesContext* own) { ImNodes::SetCurrentContext(own); }
        ~Scope() { ImNodes::SetCurrentContext(previous); }
    };
    ImNodesContext* own=nullptr;
    fs::path file;
    fs::file_time_type stamp;
    BP::Graph graph;
    std::string saved;
    std::map<int,std::string> faults;
    std::set<int> stops;
    bool changed=false,place=true,entered=false;
    int selected=0,focus=0;
    std::vector<int> fresh;             // to be chosen as soon as they are drawn
    std::map<int,float> widths;
    // adding a node
    char search[64]{};
    int wireFrom=0;
    ImVec2 spot{};
    bool adding=false,refocus=false;
    // the running game
    Json seen;
    ULONGLONG nextLook=0;
    std::string watching;
    std::map<std::string,ULONGLONG> hot;
    std::map<int,ULONGLONG> hotNodes;
    int stands=0;
    bool here=false,toldStops=false;
    char newName[48]{};
    int newType=0;
    inline static std::set<Blueprint*> opened;

    void check() {
        BP::Compiler c(graph);
        c.build(file.filename().string());
        faults=c.faults;
    }
    void restore(const BP::Graph& other) {
        graph=other;
        changed=graph.encode()!=saved;
        place=true;
        if (!graph.nodes.count(selected)) selected=0;
        check();
    }
    void record(const BP::Graph& before,int field=0,bool drag=false) {
        history.edit(static_cast<Asset*>(this),field,before,graph,[this](const BP::Graph& value){ restore(value); },drag);
        changed=graph.encode()!=saved;
        check();
    }
    static ImU32 color(const std::string& type) {
        if (type=="flow") return ink(IM_COL32(200,206,214,255));
        if (type=="number") return ink(IM_COL32(125,205,150,255));
        if (type=="flag") return ink(IM_COL32(205,95,90,255));
        if (type=="text") return ink(IM_COL32(215,130,195,255));
        if (type=="object") return ink(IM_COL32(105,165,225,255));
        return ink(IM_COL32(230,190,95,255));
    }
    static ImU32 head(const BP::Op& op) {
        if (op.event()) return ink(IM_COL32(120,48,44,255));
        if (op.group=="Flow") return ink(IM_COL32(78,78,82,255));
        if (op.is.size()) return ink(IM_COL32(44,82,62,255));
        if (op.group=="Variables") return ink(IM_COL32(92,72,34,255));
        return ink(IM_COL32(42,70,104,255));
    }
    static std::string title(const BP::Node& n) {
        return n.op->group=="Variables"?n.op->title+" "+n.value("name"):n.op->title;
    }
public:
    // Letters typed with the Russian layout by mistake, as the same keys of the English one
    static std::string typed(const char* s) {
        static const char* keys="f,dult;pbqrkvyjghcnea[wxio]sm'.z";    // from the first letter of the alphabet to the last
        std::string out;
        for (auto* p=reinterpret_cast<const unsigned char*>(s);*p;++p) {
            if ((*p==0xD0 || *p==0xD1) && p[1]) {
                int c=(*p&31)<<6|(p[1]&63);
                ++p;
                if (c>=0x410 && c<0x450) out+=keys[(c-0x410)%32];
            } else out+=char(*p);
        }
        return out;
    }
private:
    static bool matches(const std::string& name,const char* part) {
        const auto size=strlen(part);
        for (auto* s=name.c_str();*s;++s) if (!_strnicmp(s,part,size)) return true;
        return !size;
    }
    // One value, in the node or in the properties
    bool edit(BP::Node& n,const BP::Port& p,float width) {
        auto now=n.value(p.name);
        bool done=false;
        ImGui::PushID(p.name.c_str());
        // Long words are seen whole
        if (p.type=="text") width=(std::max)(width,(std::min)(ImGui::CalcTextSize(now.c_str()).x+20,420.f));
        ImGui::SetNextItemWidth(width);
        if (p.type=="flag") {
            bool v=now=="true";
            if (ImGui::Checkbox("##v",&v)) { now=v?"true":"false"; done=true; }
        } else if (p.type=="choice" || p.type=="variable") {
            if (ImGui::BeginCombo("##v",now.c_str())) {
                if (p.type=="choice") { for (auto& c:p.choices) if (ImGui::Selectable(c.c_str(),c==now)) { now=c; done=true; } }
                else for (auto& v:graph.vars) if (v.type==n.op->id.substr(4) && ImGui::Selectable(v.name.c_str(),v.name==now)) { now=v.name; done=true; }
                ImGui::EndCombo();
            }
        } else {
            char text[512];
            strncpy_s(text,now.c_str(),_TRUNCATE);
            if (ImGui::InputText("##v",text,sizeof(text),p.type=="number"?ImGuiInputTextFlags_CharsScientific:0)) { now=text; done=true; }
            // A name out of the library
            if (ImGui::BeginDragDropTarget()) {
                auto* got=ImGui::AcceptDragDropPayload("GRE_NAME");
                if (!got && p.name=="function") got=ImGui::AcceptDragDropPayload("GRE_CALL");
                if (got) { now=static_cast<const char*>(got->Data); done=true; }
                ImGui::EndDragDropTarget();
            }
        }
        if (done) {
            const auto before=graph;
            n.values[p.name]=now;
            record(before,n.id*64+n.op->pin(p.name,false),ImGui::IsItemActive());
        }
        ImGui::PopID();
        return done;
    }
    static bool inside(const fs::path& p) {
        std::error_code ec;
        return p.extension()==".grbp" && p.parent_path()==BP::sources() && fs::weakly_canonical(p,ec)==p && !ec;
    }
    std::string quoted() const { return "\""+graph.guid+"\""; }
    static void send(const std::string& code) { if (stage.link.open()) stage.link.run(code); }
    static void tellStops() {
        std::string list;
        for (auto* doc:opened) for (int id:doc->stops) list+="\""+doc->graph.guid+":"+std::to_string(id)+"\",";
        send("gre_bp.stop_at({"+list+"})");
    }
    static Blueprint* byGuid(const std::string& guid) {
        for (auto* doc:opened) if (doc->graph.guid==guid) return doc;
        return nullptr;
    }
    // Takes a value out of the running scene into a node
    void ask(int node,const std::string& code,bool place) {
        if (!stage.link.open()) return;
        stage.link.run(code,[guid=graph.guid,node,place](bool ok,const std::string& t) {
            auto* doc=byGuid(guid);
            if (!ok || t.empty() || t=="null" || !doc || !doc->graph.nodes.count(node)) return;
            const auto before=doc->graph;
            auto& n=doc->graph.nodes.at(node);
            if (place) {
                const auto j=Json::parse(t,nullptr,false);
                if (!j.is_array() || j.size()!=3 || !j[0].is_number() || !j[1].is_number() || !j[2].is_number()) return;
                const char* axis[]={"x","y","z"};
                for (int i=0;i<3;++i) { char b[32]; sprintf_s(b,"%.2f",j[i].get<float>()); n.values[axis[i]]=b; }
            } else n.values["name"]=t;
            doc->record(before);
        });
    }
    void look() {
        here=playing() && stage.link.open();
        if (!here) { seen=Json(); hot.clear(); hotNodes.clear(); stands=0; toldStops=false; return; }
        const auto now=GetTickCount64();
        if (!toldStops) { toldStops=true; tellStops(); }
        if (now<nextLook) return;
        nextLook=now+(stands?200:100);
        const auto key=watching.empty()?std::string():watching=="world"?",\"world\"":","+watching;
        stage.link.run("gre_bp and gre_bp.watch("+quoted()+key+")",[guid=graph.guid](bool ok,const std::string& t) {
            auto* doc=byGuid(guid);
            auto j=ok?Json::parse(t,nullptr,false):Json();
            if (!doc || !j.is_object()) return;
            const auto now=GetTickCount64();
            if (j.contains("way") && j["way"].is_array()) for (auto& w:j["way"]) if (w.is_string()) {
                const auto s=w.get<std::string>();
                doc->hot[s]=now;
                doc->hotNodes[atoi(s.c_str()+s.find('>')+1)]=now;
            }
            const int stood=doc->stands;
            doc->stands=j.contains("stands") && j["stands"].is_number()?j["stands"].get<int>():0;
            if (doc->stands && doc->stands!=stood) doc->focus=doc->stands;
            doc->seen=std::move(j);
        });
    }
    std::string value(int node,const std::string& pin) const {
        if (!seen.is_object() || !seen.contains("values")) return {};
        const auto& v=seen["values"];
        const auto it=v.find(std::to_string(node)+pin);
        return it!=v.end() && it->is_string()?it->get<std::string>():std::string();
    }
    void draw(BP::Node& n) {
        const auto now=GetTickCount64();
        const auto it=hotNodes.find(n.id);
        const bool bright=it!=hotNodes.end() && now-it->second<400,bad=faults.count(n.id)!=0;
        const bool fell=seen.is_object() && seen.contains("fault") && seen["fault"].value("node",0)==n.id;
        ImNodes::PushColorStyle(ImNodesCol_TitleBar,bad || fell?IM_COL32(190,30,30,255):head(*n.op));
        ImNodes::PushColorStyle(ImNodesCol_NodeOutline,stands==n.id?ink(IM_COL32(255,200,60,255)):bright?ink(IM_COL32(255,255,255,255)):ink(IM_COL32(70,70,74,255)));
        ImNodes::BeginNode(n.id);
        ImNodes::BeginNodeTitleBar();
        if (stops.count(n.id)) { ImGui::TextColored(ink(ImVec4(1,.3f,.25f,1)),"o"); ImGui::SameLine(); }
        ImGui::TextUnformatted(title(n).c_str());
        float wide=ImGui::GetItemRectMax().x;
        ImNodes::EndNodeTitleBar();
        const float left=ImGui::GetCursorScreenPos().x;
        auto& pins=n.op->pins;
        for (int i=0;i<int(pins.size());++i) {
            auto& p=pins[i];
            if (p.out || p.type=="variable") continue;
            if (!p.wired) {
                ImGui::TextDisabled("%s",p.name.c_str());
                ImGui::SameLine();
                edit(n,p,p.type=="number"?70.f:150.f);
                wide=(std::max)(wide,ImGui::GetItemRectMax().x);
                continue;
            }
            ImNodes::PushColorStyle(ImNodesCol_Pin,color(p.type));
            const bool taken=graph.into(n.id,p.name)!=nullptr;
            ImNodes::PushAttributeFlag(ImNodesAttributeFlags_EnableLinkDetachWithDragClick);
            ImNodes::BeginInputAttribute(n.pin(i),p.flow()?taken?ImNodesPinShape_TriangleFilled:ImNodesPinShape_Triangle:taken?ImNodesPinShape_CircleFilled:ImNodesPinShape_Circle);
            ImGui::TextUnformatted(p.flow()?" ":p.name.c_str());
            if (!taken && (p.type=="number" || p.type=="flag" || p.type=="text")) { ImGui::SameLine(); edit(n,p,p.type=="number"?60.f:130.f); }
            wide=(std::max)(wide,ImGui::GetItemRectMax().x);
            ImNodes::EndInputAttribute();
            ImNodes::PopAttributeFlag();
            ImNodes::PopColorStyle();
        }
        widths[n.id]=wide-left;
        for (int i=0;i<int(pins.size());++i) {
            auto& p=pins[i];
            if (!p.out) continue;
            const bool taken=graph.outOf(n.id,p.name)!=nullptr;
            auto label=p.flow()?p.name.substr(1):p.name;
            if (!p.flow()) { auto v=value(n.id,p.name); if (!v.empty()) label+=" = "+(v.size()>28?v.substr(0,28)+"...":v); }
            ImNodes::PushColorStyle(ImNodesCol_Pin,color(p.type));
            ImNodes::BeginOutputAttribute(n.pin(i),p.flow()?taken?ImNodesPinShape_TriangleFilled:ImNodesPinShape_Triangle:taken?ImNodesPinShape_CircleFilled:ImNodesPinShape_Circle);
            const float room=(std::max)(90.f,widths[n.id])-ImGui::CalcTextSize(label.c_str()).x;
            if (room>0) ImGui::Indent(room);
            ImGui::TextUnformatted(label.empty()?" ":label.c_str());
            if (room>0) ImGui::Unindent(room);
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();
        }
        ImNodes::EndNode();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
    }
    // The pin of a new node that the hanging wire goes to
    int partner(const BP::Op& op) const {
        const auto* from=graph.find(wireFrom);
        if (!from) return -1;
        for (int exact=1;exact>=0;--exact) for (int i=0;i<int(op.pins.size());++i) {
            auto& p=op.pins[i];
            if (p.out==from->out || !p.wired) continue;
            const auto &a=from->out?from->type:p.type,&b=from->out?p.type:from->type;
            if (exact?a==b:BP::Graph::fits(a,b)) return i;
        }
        return -1;
    }
    void insert(const BP::Op& op,const std::string& variable={},const char* where="name") {
        const auto before=graph;
        const int id=graph.add(op.id,int(spot.x),int(spot.y));
        if (!id) return;
        if (!variable.empty()) graph.nodes.at(id).values[where]=variable;
        const int pin=wireFrom?partner(op):-1;
        if (pin>=0) graph.connect(wireFrom,graph.nodes.at(id).pin(pin));
        fresh={id};
        place=true;
        record(before);
    }
    void menu() {
        if (adding) { ImGui::OpenPopup("add"); search[0]=0; adding=false; }
        ImGui::SetNextWindowSize(ImVec2(320,460));
        if (!ImGui::BeginPopup("add")) return;
        if (ImGui::IsWindowAppearing() || refocus) { ImGui::SetKeyboardFocusHere(); refocus=false; }
        ImGui::SetNextItemWidth(-1);
        const bool enter=ImGui::InputTextWithHint("##find","Find a node",search,sizeof(search),ImGuiInputTextFlags_EnterReturnsTrue);
        const auto words=typed(search);
        const auto* find=words.c_str();
        ImGui::BeginChild("##list");
        bool first=true;
        auto offer=[&](const BP::Op& op,const std::string& name,const std::string& variable) {
            const bool take=ImGui::Selectable((name+"##"+op.id).c_str()) || enter && first;
            if (ImGui::IsItemHovered() && !op.about.empty()) ImGui::SetTooltip("%s",op.about.c_str());
            first=false;
            if (take) { insert(op,variable); ImGui::CloseCurrentPopup(); }
            return take;
        };
        std::vector<std::string> groups;
        for (auto& op:BP::Catalog::get().ops()) if (std::find(groups.begin(),groups.end(),op->group)==groups.end()) groups.push_back(op->group);
        bool done=false;
        for (auto& group:groups) {
            bool shown=false;
            auto header=[&](){
                if (shown) return true;
                shown=true;
                ImGui::TextDisabled("%s",group.c_str());
                return true;
            };
            for (auto& op:BP::Catalog::get().ops()) {
                if (done || op->group!=group || wireFrom && partner(*op)<0) continue;
                if (group=="Variables") {
                    for (auto& v:graph.vars) {
                        const auto name=op->title+" "+v.name;
                        if (op->id.substr(4)==v.type && matches(name,find) && header() && offer(*op,name,v.name)) { done=true; break; }
                    }
                    continue;
                }
                if ((matches(op->title,find) || matches(op->words,find) || matches(group,find)) && header() && offer(*op,op->title,"")) done=true;
            }
        }
        if (first) ImGui::TextDisabled("Nothing fits");
        ImGui::EndChild();
        if (enter && first) refocus=true;
        ImGui::EndPopup();
    }
    std::vector<int> chosen() const {
        std::vector<int> out;
        // Only what the last frame has drawn is known to the sheet
        for (auto& [id,n]:graph.nodes) if (widths.count(id) && ImNodes::IsNodeSelected(id)) out.push_back(id);
        return out;
    }
    void removeSelected() {
        const auto before=graph;
        const auto list=chosen();
        for (int id:list) graph.erase(id);
        if (list.empty()) {
            std::vector<int> links(ImNodes::NumSelectedLinks());
            if (links.empty()) return;
            ImNodes::GetSelectedLinks(links.data());
            std::sort(links.rbegin(),links.rend());
            for (int i:links) if (i>=0 && i<int(graph.edges.size())) graph.edges.erase(graph.edges.begin()+i);
        }
        ImNodes::ClearNodeSelection();
        ImNodes::ClearLinkSelection();
        selected=0;
        place=true;
        record(before);
    }
    std::string copied() const {
        Json nodes=Json::array(),edges=Json::array();
        const auto list=chosen();
        const std::set<int> in(list.begin(),list.end());
        for (int id:list) nodes.push_back(BP::Graph::record(graph.nodes.at(id)));
        for (auto& e:graph.edges) if (in.count(e.from) && in.count(e.to)) edges.push_back(BP::Graph::wire(e));
        return Json({{"blueprint",nodes},{"edges",edges}}).dump(-1,' ',false,Json::error_handler_t::replace);
    }
    void paste(const std::string& text) {
        const auto j=Json::parse(text,nullptr,false);
        if (!j.is_object() || !j.contains("blueprint") || !j.contains("edges")) return;
        const auto before=graph;
        std::map<int,int> move;
        if (!graph.take(j["blueprint"],j["edges"],&move,40) || move.empty()) { graph=before; return; }
        place=true;
        fresh.clear();
        for (auto& [a,b]:move) fresh.push_back(b);
        record(before);
    }
    void run(bool step) { send(std::string("gre_bp.go_on(")+(step?"true)":"false)")); stands=0; nextLook=0; }
    void bar() {
        int kind=int(std::find(BP::kinds.begin(),BP::kinds.end(),graph.kind)-BP::kinds.begin());
        static const char* names[]={"the whole world","every person near","every beast near","every one of section","the one with name"};
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Works for");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170);
        if (ImGui::Combo("##of",&kind,names,IM_ARRAYSIZE(names))) { const auto before=graph; graph.kind=BP::kinds[kind]; record(before); }
        if (kind>2) {
            char text[128];
            strncpy_s(text,graph.name.c_str(),_TRUNCATE);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(190);
            if (ImGui::InputText("##name",text,sizeof(text))) { const auto before=graph; graph.name=text; record(before,-2,true); }
        }
        if (here) {
            ImGui::SameLine();
            if (seen.is_object() && seen.contains("missing")) ImGui::TextDisabled("Save to start it in the game");
            else {
                std::string now=watching.empty()?"Everyone":watching;
                const auto list=seen.is_object() && seen.contains("who") && seen["who"].is_array()?seen["who"]:Json::array();
                auto keyOf=[](const Json& w){ return w["key"].is_string()?w["key"].get<std::string>():w["key"].dump(); };
                for (auto& w:list) if (keyOf(w)==watching) now=w.value("name","");
                ImGui::SetNextItemWidth(170);
                if (graph.kind!="world" && ImGui::BeginCombo("##who",now.c_str())) {
                    if (ImGui::Selectable("Everyone",watching.empty())) watching.clear();
                    for (auto& w:list) { const auto k=keyOf(w); if (ImGui::Selectable((w.value("name","")+"##"+k).c_str(),k==watching)) watching=k; }
                    ImGui::EndCombo();
                }
                if (graph.kind!="world") ImGui::SameLine();
                if (ImGui::Button("Restart")) send("gre_bp.restart("+quoted()+")");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("The graph begins anew, its variables too");
                ImGui::SameLine();
                ImGui::BeginDisabled(!stands);
                if (ImGui::Button("Continue")) run(false);
                ImGui::SameLine();
                if (ImGui::Button("Step")) run(true);
                ImGui::EndDisabled();
            }
        }
        std::string why;
        if (!faults.empty()) why=(faults.begin()->first?title(graph.nodes.at(faults.begin()->first))+": ":std::string())+faults.begin()->second;
        else if (seen.is_object() && seen.contains("fault")) why=seen["fault"].value("text","");
        if (!why.empty()) { ImGui::SameLine(); ImGui::TextColored(ink(ImVec4(1,.42f,.36f,1)),"%s",why.c_str()); }
    }
    void variables() {
        ImGui::SeparatorText("Variables");
        for (int i=0;i<int(graph.vars.size());++i) {
            auto& v=graph.vars[i];
            ImGui::PushID(i);
            const auto before=graph;
            bool gone=false;
            if (v.type=="flag") {
                bool on=v.value=="true";
                if (ImGui::Checkbox("##v",&on)) { v.value=on?"true":"false"; record(before); }
            } else if (v.type=="number" || v.type=="text") {
                char text[256];
                strncpy_s(text,v.value.c_str(),_TRUNCATE);
                ImGui::SetNextItemWidth(110);
                if (ImGui::InputText("##v",text,sizeof(text))) { v.value=text; record(before,-100-i,true); }
            } else ImGui::TextDisabled("%s",v.type.c_str());
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text,color(v.type));
            ImGui::TextUnformatted(v.name.c_str());
            ImGui::PopStyleColor();
            if (seen.is_object() && seen.contains("vars") && seen["vars"].contains(v.name) && seen["vars"][v.name].is_string()) {
                ImGui::SameLine();
                ImGui::TextDisabled("now %s",seen["vars"][v.name].get<std::string>().c_str());
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) gone=true;
            ImGui::PopID();
            if (gone) { graph.vars.erase(graph.vars.begin()+i); record(before); break; }
        }
        static const char* types[]={"Number","Yes or no","Text","Object","Place"};
        ImGui::SetNextItemWidth(100);
        ImGui::Combo("##type",&newType,types,IM_ARRAYSIZE(types));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140);
        const bool enter=ImGui::InputTextWithHint("##new","name",newName,sizeof(newName),ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        ImGui::BeginDisabled(!*newName || graph.variable(newName));
        if ((ImGui::Button("Add") || enter) && *newName && !graph.variable(newName)) {
            const auto before=graph;
            graph.vars.push_back({newName,BP::variableTypes[newType],""});
            newName[0]=0;
            record(before);
        }
        ImGui::EndDisabled();
    }
public:
    Blueprint() {
        const auto previous=ImNodes::GetCurrentContext();
        own=ImNodes::CreateContext();
        Scope scope(own);
        auto& s=ImNodes::GetStyle();
        s.NodeCornerRounding=3;
        s.PinCircleRadius=4.5f;
        s.PinTriangleSideLength=10;
        s.LinkThickness=2.5f;
        ImNodes::GetIO().AltMouseButton=ImGuiMouseButton_Middle;
        ImNodes::SetCurrentContext(previous);
    }
    ~Blueprint() override {
        opened.erase(this);
        Scope scope(nullptr);
        ImNodes::DestroyContext(own);
    }
    static fs::path destination(const char* name) {
        if (!TextDocument::validName(name)) return {};
        std::error_code ec;
        const auto path=BP::sources()/(std::string(name)+".grbp");
        return !inside(path) || fs::exists(path,ec) || ec?fs::path():path;
    }
    // Ready graphs to begin with: file and what it does
    static const std::vector<std::pair<std::string,std::string>>& examples() {
        static const auto all=[] {
            std::vector<std::pair<std::string,std::string>> found;
            std::error_code ec;
            for (fs::directory_iterator it(shelf(),ec),end;!ec && it!=end;it.increment(ec)) {
                if (it->path().extension()!=".grbp") continue;
                const auto j=Json::parse(BP::contents(it->path()),nullptr,false);
                found.emplace_back(it->path().stem().string(),j.is_object() && j.contains("about") && j["about"].is_string()?j["about"].get<std::string>():"");
            }
            std::sort(found.begin(),found.end());
            return found;
        }();
        return all;
    }
    static fs::path shelf() { string_path root; FS.update_path(root,"$gre_nodes$",""); return fs::path(root)/"examples"; }
    static fs::path create(const char* name,const std::string& example="") {
        const auto path=destination(name);
        if (path.empty()) return {};
        auto fresh=BP::Graph::create();
        if (!example.empty()) {
            const auto known=std::find_if(examples().begin(),examples().end(),[&](auto& e) { return e.first==example; });
            BP::Graph ready;
            if (known==examples().end() || !BP::Graph::read(shelf()/(example+".grbp"),ready)) return {};
            ready.guid=fresh.guid;
            fresh=std::move(ready);
        }
        std::error_code ec;
        fs::create_directories(path.parent_path(),ec);
        const auto text=fresh.encode();
        return !ec && publish(path,text.data(),text.size(),nullptr)?path:fs::path();
    }
    // A graph that lives on one thing of the scene or on all of its section, and begins with the event that suits it
    static fs::path attach(const std::string& object,const std::string& section,bool every) {
        std::string base=every?section:object;
        for (auto& c:base) c=isalnum(u8(c))?char(tolower(u8(c))):'_';
        if (isdigit(u8(base[0]))) base="_"+base;
        base.resize(std::min<size_t>(base.size(),56));
        fs::path path=destination(base.c_str());
        for (int i=2;path.empty() && i<100;++i) path=destination((base+"_"+std::to_string(i)).c_str());
        if (path.empty()) return {};
        std::string kind=pSettings->section_exist(section.c_str()) && pSettings->line_exist(section.c_str(),"class")?pSettings->r_string(section.c_str(),"class"):"";
        auto graph=BP::Graph::create();
        graph.kind=every?"section":"name";
        graph.name=every?section:object;
        graph.add(kind.compare(0,3,"SM_")==0?"beast_hurt":kind.compare(0,6,"AI_STL")==0 || kind=="NW_STALKR"?"person_used":
            kind.compare(0,2,"Z_")==0 || kind.compare(0,3,"ZS_")==0?"anomaly_works":"thing_used",80,240);
        std::error_code ec;
        fs::create_directories(path.parent_path(),ec);
        const auto text=graph.encode();
        return !ec && publish(path,text.data(),text.size(),nullptr)?path:fs::path();
    }
    bool load(const fs::path& p) {
        std::error_code ec;
        file=fs::absolute(p,ec).lexically_normal();
        if (ec || !inside(file)) return false;
        stamp=fs::last_write_time(file,ec);
        if (ec || !BP::Graph::read(file,graph)) return false;
        opened.insert(this);
        saved=graph.encode();
        changed=false;
        place=true;
        check();
        return true;
    }
    void changedOnDisk(const fs::path& path,fs::file_time_type time) override {
        if (_wcsicmp(path.c_str(),file.c_str()) || time==stamp) return;
        if (dirty()) { Msg("! GRE reimport: blueprint draft preserved after external edit"); return; }
        if (!load(file)) { Msg("! GRE reimport: invalid blueprint"); return; }
        history.forget(this);
        apply();
    }
    // Into the script and into the running scene
    void apply() {
        if (BP::compile(graph,file,faults)) GameView::saved(BP::target(file));
        else for (auto& [id,why]:faults) Msg("! GRE Blueprint %s, node %d: %s",file.filename().string().c_str(),id,why.c_str());
    }
    void show(int node) { focus=node; }
    bool dirty() override { return changed; }
    bool save() override {
        if (changed) {
            const auto text=graph.encode();
            if (!inside(file) || !publish(file,text.data(),text.size(),&stamp)) return false;
            std::error_code ec;
            stamp=fs::last_write_time(file,ec);
            if (ec) return false;
            saved=text;
            changed=false;
        }
        apply();
        return true;
    }
    void inspect() override {
        const auto it=graph.nodes.find(selected);
        if (it!=graph.nodes.end()) {
            auto& n=it->second;
            ImGui::SeparatorText(title(n).c_str());
            if (!n.op->about.empty()) ImGui::TextWrapped("%s",n.op->about.c_str());
            for (auto& p:n.op->pins) if (!p.out && !p.flow() && !(p.wired && (p.type=="object" || p.type=="place" || graph.into(n.id,p.name)))) {
                edit(n,p,180);
                ImGui::SameLine();
                ImGui::TextUnformatted(p.name.c_str());
            }
            ImGui::BeginDisabled(!here);
            if (n.op->id=="place") {
                if (ImGui::Button("From the camera")) ask(n.id,"gre_live.json(gre_bp.spot(live.place()))",true);
                ImGui::SameLine();
                if (ImGui::Button("From the chosen one")) ask(n.id,"gre_live.json(gre_bp.where(gre_live.chosen))",true);
            }
            if (n.op->id=="find" && ImGui::Button("The one chosen in the game")) ask(n.id,"gre_live.chosen and alife_object(gre_live.chosen):name() or \"\"",false);
            ImGui::EndDisabled();
            if (n.op->step()) {
                bool on=stops.count(n.id)!=0;
                if (ImGui::Checkbox("Stop here",&on)) { on?(void)stops.insert(n.id):(void)stops.erase(n.id); tellStops(); }
            }
            const auto bad=faults.find(n.id);
            if (bad!=faults.end()) ImGui::TextColored(ink(ImVec4(1,.42f,.36f,1)),"%s",bad->second.c_str());
        }
        variables();
    }
    void tools() override {}
    void center() override {
        look();
        bar();
        Scope scope(own);
        auto& io=ImGui::GetIO();
        const auto origin=ImGui::GetCursorScreenPos();
        {
            auto& c=ImNodes::GetStyle().Colors;
            c[ImNodesCol_GridBackground]=tone(IM_COL32(30,31,34,255),IM_COL32(211,213,219,255));
            c[ImNodesCol_GridLine]=tone(IM_COL32(50,52,56,255),IM_COL32(199,202,209,255));
            c[ImNodesCol_NodeBackground]=c[ImNodesCol_NodeBackgroundHovered]=tone(IM_COL32(50,52,56,250),IM_COL32(223,225,229,250));
            c[ImNodesCol_MiniMapBackground]=c[ImNodesCol_MiniMapBackgroundHovered]=tone(IM_COL32(25,25,25,150),IM_COL32(211,213,219,220));
            c[ImNodesCol_MiniMapNodeBackground]=tone(IM_COL32(200,200,200,100),IM_COL32(129,133,148,110));
            c[ImNodesCol_MiniMapOutline]=tone(IM_COL32(150,150,150,100),IM_COL32(185,189,199,255));
            c[ImNodesCol_NodeBackgroundSelected]=tone(IM_COL32(58,60,65,250),IM_COL32(194,214,252,250));
        }
        ImNodes::BeginNodeEditor();
        if (place) {
            for (auto& [id,n]:graph.nodes) ImNodes::SetNodeGridSpacePos(id,ImVec2(float(n.x),float(n.y)));
            place=false;
        }
        for (auto it=widths.begin();it!=widths.end();) it=graph.nodes.count(it->first)?std::next(it):widths.erase(it);
        for (auto& [id,n]:graph.nodes) draw(n);
        const auto now=GetTickCount64();
        for (int i=0;i<int(graph.edges.size());++i) {
            const auto& e=graph.edges[i];
            const auto &a=graph.nodes.at(e.from),&b=graph.nodes.at(e.to);
            const int out=a.op->pin(e.out,true),in=b.op->pin(e.in,false);
            auto c=color(a.op->pins[out].type);
            bool bright=false;
            if (e.out[0]=='>') {
                const auto it=hot.find(std::to_string(e.from)+">"+std::to_string(e.to));
                bright=it!=hot.end() && now-it->second<600;
                if (here && !bright) c=ink(IM_COL32(130,130,134,255));
            }
            ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness,bright?5.f:2.5f);
            ImNodes::PushColorStyle(ImNodesCol_Link,bright?ink(IM_COL32(255,170,60,255)):c);
            ImNodes::Link(i,a.pin(out),b.pin(in));
            ImNodes::PopColorStyle();
            ImNodes::PopStyleVar();
        }
        ImNodes::MiniMap(.16f,ImNodesMiniMapLocation_BottomRight);
        const bool over=ImNodes::IsEditorHovered();
        ImNodes::EndNodeEditor();
        const ImRect sheet(ImGui::GetItemRectMin(),ImGui::GetItemRectMax());
        if (focus && graph.nodes.count(focus)) {
            const auto& n=graph.nodes.at(focus);
            const auto at=ImNodes::EditorContextGetPanning(),room=ImGui::GetItemRectSize();
            if (at.x+n.x<0 || at.y+n.y<0 || at.x+n.x>room.x-150 || at.y+n.y>room.y-100)
                ImNodes::EditorContextResetPanning(ImVec2(room.x*.4f-n.x,room.y*.4f-n.y));
            ImNodes::ClearNodeSelection();
            ImNodes::SelectNode(focus);
            selected=focus;
        }
        focus=0;
        if (!fresh.empty()) {
            ImNodes::ClearNodeSelection();
            for (int id:fresh) if (graph.nodes.count(id)) { ImNodes::SelectNode(id); selected=id; }
            fresh.clear();
        }
        const auto pan=ImNodes::EditorContextGetPanning();
        auto under=[&](){ return ImVec2(io.MousePos.x-origin.x-pan.x,io.MousePos.y-origin.y-pan.y); };
        // A function of a script becomes a node where it is dropped
        if (ImGui::BeginDragDropTargetCustom(sheet,ImGui::GetID("##calls"))) {
            if (auto* got=ImGui::AcceptDragDropPayload("GRE_CALL")) {
                spot=under();
                wireFrom=0;
                if (auto* op=BP::Catalog::get().find("call_script")) insert(*op,static_cast<const char*>(got->Data),"function");
            }
            ImGui::EndDragDropTarget();
        }
        int a=0,b=0,node=0;
        if (ImNodes::IsLinkCreated(&a,&b)) {
            const auto before=graph;
            if (graph.connect(a,b)) record(before);
        } else if (ImNodes::IsLinkDropped(&a,false)) { wireFrom=a; spot=under(); adding=true; }
        if (ImNodes::IsLinkDestroyed(&a) && a>=0 && a<int(graph.edges.size())) {
            const auto before=graph;
            graph.edges.erase(graph.edges.begin()+a);
            record(before);
        }
        if (over && !ImNodes::IsNodeHovered(&node) && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { wireFrom=0; spot=under(); adding=true; }
        const auto list=chosen();
        selected=list.size()==1?list[0]:list.empty()?0:selected;
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_Delete)) { removeSelected(); return; }
            if (ImGui::IsKeyPressed(ImGuiKey_F9) && selected) { stops.count(selected)?(void)stops.erase(selected):(void)stops.insert(selected); tellStops(); }
            if (ImGui::IsKeyPressed(ImGuiKey_F10) && stands) run(true);
            if (ImGui::IsKeyPressed(ImGuiKey_F5) && stands) run(false);
            if (io.KeyCtrl && !list.empty() && ImGui::IsKeyPressed(ImGuiKey_C)) ImGui::SetClipboardText(copied().c_str());
            if (io.KeyCtrl && !list.empty() && ImGui::IsKeyPressed(ImGuiKey_D)) paste(copied());
            else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V)) if (auto* t=ImGui::GetClipboardText()) paste(t);
        }
        if (!place) menu();
        if (place) return;
        BP::Graph before;
        bool moved=false;
        for (auto& [id,n]:graph.nodes) {
            const auto p=ImNodes::GetNodeGridSpacePos(id);
            const int x=int(std::round(p.x)),y=int(std::round(p.y));
            if (x==n.x && y==n.y) continue;
            if (!moved) { before=graph; moved=true; }
            n.x=x; n.y=y;
        }
        if (moved) record(before,-1,ImGui::IsMouseDown(0));
    }
    bool verifyEdit() override { return true; }
};
}
