#pragma once
#include "GammaGraph.h"
#include "GammaAsset.h"
#include "../xrEProps/NodeBuilder/Builder.h"
#include "../xrEUI/ImNodeEditor/imnodes.h"

namespace GammaSDK {
class Blueprint final: public Asset, private CNodeViewport {
    struct ContextScope {
        ImNodesContext* previous=ImNodes::GetCurrentContext();
        explicit ContextScope(void* ctx) { ImNodes::SetCurrentContext(static_cast<ImNodesContext*>(ctx)); }
        ~ContextScope() { ImNodes::SetCurrentContext(previous); }
    };
    struct Tile final: INodeUnknown {
        BP::Node node;
        bool marked=false,current=false;
        explicit Tile(const BP::Node& n):INodeUnknown(n.op->title),node(n){ NodeID=n.id; }
        void Draw() override {
            const bool event=!strcmp(node.op->id,"start");
            ImNodes::PushColorStyle(ImNodesCol_TitleBar,current?IM_COL32(33,149,102,255):
                marked?IM_COL32(172,48,64,255):event?IM_COL32(132,55,46,255):IM_COL32(34,81,99,255));
            ImNodes::BeginNode(node.id);
            ImNodes::BeginNodeTitleBar();
            if (marked || current) {
                ImGui::TextUnformatted(current?">":"*");
                ImGui::SameLine();
            }
            ImGui::TextUnformatted(node.op->title);
            ImNodes::EndNodeTitleBar();
            for (auto& port:node.op->pins) {
                const auto color=port.type==BP::Type::Flow?IM_COL32(228,234,241,255):
                    port.type==BP::Type::Object?IM_COL32(125,179,255,255):
                    port.type==BP::Type::Number?IM_COL32(110,218,191,255):IM_COL32(253,119,95,255);
                ImNodes::PushColorStyle(ImNodesCol_Pin,color);
                if (port.out) ImNodes::BeginOutputAttribute(node.pin(port.key));
                else ImNodes::BeginInputAttribute(node.pin(port.key));
                if (port.out) ImGui::Indent((std::max)(0.f,112.f-ImGui::CalcTextSize(port.title).x));
                ImGui::TextUnformatted(port.title);
                if (port.out) ImGui::Unindent((std::max)(0.f,112.f-ImGui::CalcTextSize(port.title).x));
                if (port.out) ImNodes::EndOutputAttribute();
                else ImNodes::EndInputAttribute();
                ImNodes::PopColorStyle();
            }
            if (node.op->parameter) ImGui::Text("%s   %d",node.op->parameter,node.value);
            ImNodes::EndNode();
            ImNodes::PopColorStyle();
        }
    };
    std::vector<std::unique_ptr<Tile>> tiles;
    fs::path file;
    std::set<int> stops;
    char search[64]{};
    static bool matches(const char* name,const char* part) {
        const auto size=strlen(part);
        for (;*name;++name) if (!_strnicmp(name,part,size)) return true;
        return false;
    }
    inline static std::set<Blueprint*> opened;
    static bool executable(const BP::Node& n) {
        for (auto& pin:n.op->pins) if (pin.type==BP::Type::Flow) return true;
        return false;
    }
    fs::file_time_type stamp;
    BP::Graph graph;
    std::string saved;
    int selected=0;
    bool rebuild=true,changed=false;
    BP::Edge requested{};
    void restore(const BP::Graph& other) {
        graph=other;
        changed=graph.encode()!=saved;
        rebuild=true;
        if (!graph.nodes.count(selected)) selected=0;
    }
    void record(const BP::Graph& before,int field=0,bool drag=false) {
        history.edit(static_cast<Asset*>(this),field,before,graph,[this](const BP::Graph& value){
            restore(value);
        },drag);
        changed=graph.encode()!=saved;
    }
    bool RouteLink(int a,int b) override {
        requested={a,b};
        return true;
    }
    bool connect(int a,int b) {
        auto before=graph;
        if (!graph.connect(a,b)) return false;
        Links.emplace_back(graph.edges.back());
        record(before);
        return true;
    }
    int insert(const char* key,int x,int y) {
        auto before=graph;
        int id=graph.add(key,x,y);
        if (id) {
            selected=id;
            rebuild=true;
            record(before);
        }
        return id;
    }
    void sync() {
        Nodes.clear(); Links.clear(); tiles.clear();
        ImNodes::ClearNodeSelection();
        ImNodes::ClearLinkSelection();
        for (auto& [id,node]:graph.nodes) {
            tiles.emplace_back(std::make_unique<Tile>(node));
            Nodes.push_back(tiles.back().get());
            ImNodes::SetNodeGridSpacePos(id,ImVec2(float(node.x),float(node.y)));
        }
        for (auto e:graph.edges) Links.push_back(e);
        rebuild=false;
    }
    bool anomaly(const char* level,float x,float y,float z) {
        if (!level || !*level || graph.nodes.size()!=1 || strcmp(graph.nodes.begin()->second.op->id,"start")) return false;
        auto nextGraph=graph;
        const auto start=nextGraph.nodes.begin()->first;
        int actor=nextGraph.add("actor",48,294);
        int radiusNode=nextGraph.add("near",240,96);
        int alive=nextGraph.add("alive",240,294);
        int branch=nextGraph.add("branch",432,96);
        int audio=nextGraph.add("sound",624,96);
        int wait=nextGraph.add("delay",816,96);
        int fx=nextGraph.add("particle",1008,96);
        if (!actor || !radiusNode || !alive || !branch || !audio || !wait || !fx) return false;
        nextGraph.nodes.at(wait).value=2;
        auto& area=nextGraph.nodes.at(radiusNode);
        area.reference=level;
        area.pos[0]=x; area.pos[1]=y; area.pos[2]=z;
        auto wire=[&](int a,int b,int input=1){return nextGraph.connect(a*16+2,b*16+input);};
        if (!wire(start,radiusNode) || !wire(actor,radiusNode,3) || !wire(actor,alive) || !wire(alive,branch,3) ||
            !wire(radiusNode,branch) || !wire(branch,audio) || !wire(actor,audio,3) ||
            !wire(audio,wait) || !wire(wait,fx) || !wire(actor,fx,3)) return false;
        const auto before=graph;
        restore(nextGraph);
        record(before);
        selected=radiusNode;
        return true;
    }
    void removeSelected() {
        const auto before=graph;
        for (auto* tile:Nodes) if (ImNodes::IsNodeSelected(int(tile->NodeID))) graph.erase(int(tile->NodeID));
        if (before.nodes.size()==graph.nodes.size()) {
            std::vector<int> indices(ImNodes::NumSelectedLinks());
            if (indices.empty()) return;
            ImNodes::GetSelectedLinks(indices.data());
            std::sort(indices.rbegin(),indices.rend());
            for (int i:indices) if (i>=0 && i<int(graph.edges.size())) graph.edges.erase(graph.edges.begin()+i);
        }
        selected=0;
        rebuild=true;
        record(before);
    }
    static bool inside(const fs::path& p) {
        std::error_code ec;
        const auto root=fs::current_path(ec)/"rawdata"/"blueprints";
        return !ec && p.extension()==".grbp" && p.parent_path()==root &&
            fs::weakly_canonical(p,ec)==p && !ec;
    }
public:
    ~Blueprint() override { opened.erase(this); }
    template<class Channel>
    static bool prepare(Channel& channel) {
        for (auto* doc:opened) {
            if (doc->dirty()) return false;
            for (int id:doc->stops) {
                auto node=doc->graph.nodes.find(id);
                if (node==doc->graph.nodes.end() || !executable(node->second)) continue;
                if (channel.breakCount>=64) return false;
                sprintf_s(channel.breaks[channel.breakCount++],"%s:%d",doc->graph.guid.c_str(),id);
            }
        }
        return true;
    }
    static Blueprint* locate(const char* uuid,int id) {
        for (auto* doc:opened)
            if (doc->graph.guid==uuid && doc->graph.nodes.count(id)) return doc;
        return nullptr;
    }
    void suspended(int id) {
        ContextScope scope(GraphContext());
        if (rebuild) sync();
        auto& focus=graph.nodes.at(id);
        const auto offset=ImNodes::EditorContextGetPanning();
        const auto space=ImGui::GetContentRegionAvail();
        for (auto& tile:tiles) {
            auto& n=tile->node;
            tile->current=n.id==id;
            tile->marked=stops.count(n.id)!=0;
            ImNodes::SetNodeGridSpacePos(n.id,{space.x*.5f-65.f+n.x-focus.x-offset.x,
                space.y*.5f-45.f+n.y-focus.y-offset.y});
        }
        CNodeViewport::DrawGraph(true);
        CNodeViewport::DrawEnd();
        rebuild=true;
    }
    bool checkStop() {
        auto it=graph.nodes.find(8);
        if (it==graph.nodes.end() || strcmp(it->second.op->id,"set")) return false;
        stops.insert(8);
        return true;
    }
    static fs::path destination(const char* name) {
        if (!TextDocument::validName(name)) return {};
        std::error_code ec;
        auto path=fs::current_path(ec)/"rawdata"/"blueprints"/(std::string(name)+".grbp");
        if (ec || !inside(path) || fs::exists(path,ec) || ec) return {};
        return path;
    }
    static fs::path create(const char* name) {
        auto path=destination(name);
        if (path.empty()) return {};
        std::error_code ec;
        fs::create_directories(path.parent_path(),ec);
        auto text=BP::Graph::create().encode();
        if (ec || !inside(path) || !publish(path,text.data(),text.size(),nullptr)) return {};
        return path;
    }
    bool load(const fs::path& p) {
        std::error_code ec;
        file=fs::absolute(p,ec).lexically_normal();
        if (ec || !inside(file)) return false;
        stamp=fs::last_write_time(file,ec);
        if (ec || !BP::Graph::read(file,graph) || fs::last_write_time(file,ec)!=stamp || ec) return false;
        opened.insert(this);
        saved=graph.encode();
        changed=false;
        rebuild=true;
        return true;
    }
    bool dirty() override {return changed;}
    bool save() override {
        if (!changed) return true;
        auto text=graph.encode();
        if (!inside(file) || !publish(file,text.data(),text.size(),&stamp)) return false;
        std::error_code ec;
        stamp=fs::last_write_time(file,ec);
        if (ec) return false;
        saved=std::move(text);
        changed=false;
        return true;
    }
    void inspect() override {
        auto it=graph.nodes.find(selected);
        if (it==graph.nodes.end()) return;
        const auto& op=*it->second.op;
        ImGui::TextUnformatted(op.title);
        if (executable(it->second)) {
            bool marked=stops.count(selected)!=0;
            if (ImGui::Checkbox("Breakpoint",&marked)) {
                if (marked) stops.insert(selected);
                else stops.erase(selected);
            }
        }
        if (op.resource) {
            auto& node=it->second;
            auto before=graph;
            char text[128];
            strcpy_s(text,node.reference.c_str());
            bool edited=ImGui::InputText(node.area()?"Level":!strcmp(op.id,"weather_cycle")?"Cycle name":"Resource",text,sizeof(text));
            if (edited) node.reference=text;
            if (node.area()) {
                edited|=ImGui::DragFloat3("Position",node.pos,.05f,-1000000,1000000,"%.2f",ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::Button("Use selected spawn")) {
                    const auto* region=Project::get().currentRegion();
                    if (region) for (auto* obj:Scene->ListObj(OBJCLASS_SPAWNPOINT)) if (obj->Selected()) {
                        auto p=obj->GetPosition();
                        node.reference=region;
                        node.pos[0]=p.x;node.pos[1]=p.y;node.pos[2]=p.z;
                        edited=true;
                        break;
                    }
                }
            }
            if (edited) record(before,-selected-1,ImGui::IsAnyItemActive());
        }
        if (!op.parameter) return;
        int value=it->second.value;
        if (op.high==1 && op.low==0) {
            bool flag=value!=0;
            if (ImGui::Checkbox(op.parameter,&flag)) value=flag;
        } else if (!strcmp(op.id,"surface_ShaftMode")) {
            ImGui::Combo(op.parameter,&value,shaftModes,IM_ARRAYSIZE(shaftModes));
        } else ImGui::DragInt(op.parameter,&value,1.f,op.low,op.high,"%d",ImGuiSliderFlags_AlwaysClamp);
        if (value!=it->second.value) {
            const auto before=graph;
            it->second.value=value;
            record(before,selected,ImGui::IsItemActive());
        }
    }
    void tools() override {}
    void center() override {
        ContextScope scope(GraphContext());
        ImGui::SetNextItemWidth(184);
        if (ImGui::BeginCombo("##add","Add node",ImGuiComboFlags_HeightLarge)) {
            if (ImGui::IsWindowAppearing()) {
                search[0]=0;
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::SetNextItemWidth(-1.f);
            ImGui::InputTextWithHint("##filter","Find node",search,sizeof(search));
            const char* previous=nullptr;
            for (auto& op:BP::catalog) {
                if (!strcmp(op.id,"start") && std::any_of(graph.nodes.begin(),graph.nodes.end(),
                    [&](const auto& entry){return entry.second.op==&op;})) continue;
                if (*search && !matches(op.title,search) && !matches(op.id,search) && !matches(op.category,search)) continue;
                if (!previous || strcmp(previous,op.category)) {
                    ImGui::Separator();
                    ImGui::TextDisabled("%s",op.category);
                    previous=op.category;
                }
                if (!ImGui::Selectable(op.title)) continue;
                const auto offset=ImNodes::EditorContextGetPanning();
                int index=int(graph.nodes.size())%9;
                insert(op.id,int(48+190*(index%3)-offset.x),int(96+152*(index/3)-offset.y));
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete selection") && !rebuild) removeSelected();
        if (graph.nodes.size()==1 && Project::get().currentRegion()) {
            ImGui::SameLine();
            if (ImGui::Button("Electric anomaly")) {
                auto p=UI->CurrentView().m_Camera.GetPosition();
                anomaly(Project::get().currentRegion(),p.x,p.y,p.z);
            }
        }
        if (rebuild) sync();
        requested={};
        for (auto& tile:tiles) {
            tile->node=graph.nodes.at(tile->node.id);
            tile->marked=stops.count(tile->node.id)!=0;
        }
        CNodeViewport::DrawGraph(true);
        CNodeViewport::DrawEnd();
        if (requested.first && !connect(requested.first,requested.second))
            Msg("! GRE graph: invalid connection %d -> %d",requested.first,requested.second);
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
            ImGui::IsKeyPressed(ImGuiKey_Delete)) removeSelected();
        if (rebuild) return;
        BP::Graph before;
        for (auto& [id,n]:graph.nodes) {
            if (ImNodes::IsNodeSelected(id)) selected=id;
            const auto p=ImNodes::GetNodeGridSpacePos(id);
            int x=int(std::round(p.x)),y=int(std::round(p.y));
            if (x!=n.x || y!=n.y) {
                if (before.nodes.empty()) before=graph;
                n.x=x; n.y=y;
            }
        }
        if (!before.nodes.empty()) record(before,-1,ImGui::IsMouseDown(0));
    }
    bool verifyEdit() override {
        if (graph.nodes.size()!=1 || !history.command) return false;
        const bool second=file.stem()=="storm";
        if (!second) {
            if (!anomaly("zaton",256.240051f,19.812424f,550.824280f)) return false;
            int fx=graph.serial;
            graph.nodes.at(fx-1).value=1200;
            int tick=insert("advance",1200,96);
            int number=insert("number",816,294);
            if (!connect(fx*16+2,tick*16+1) || !connect(number*16+2,tick*16+3)) return false;
            return save();
        }
        auto start=graph.nodes.begin()->second.pin(2);
        auto branch=insert("branch",242,96);
        auto advance=insert("advance",436,96);
        auto flag=insert("flag",48,250);
        auto amount=insert("number",242,second?385:290);
        if (!branch || !advance || !flag || !amount ||
            !connect(start,branch*16+1) || !connect(branch*16+3,flag*16+2) ||
            !connect(branch*16+2,advance*16+1) || !connect(amount*16+2,advance*16+3) ||
            connect(flag*16+2,advance*16+3) || connect(branch*16+4,branch*16+1)) return false;
        if (!history.command(false) || graph.edges.size()!=3 || !history.command(true) ||
            graph.edges.size()!=4) return false;
        if (second) {
            auto invoke=insert("call",1220,440);
            auto sub=insert("function",48,1320);
            auto set=insert("set",240,1320);
            auto wait=insert("delay",436,1320);
            auto ret=insert("advance",630,1320);
            auto read=insert("get",630,1490);
            auto after=insert("advance",1416,440);
            graph.nodes.at(wait).value=1200;
            graph.nodes.at(after).value=5;
            auto wet=insert("surface_WetMaterials",436,264);
            auto gloss=insert("surface_PuddleGloss",630,264);
            graph.nodes.at(gloss).value=76;
            auto object=insert("surface_ObjectGloss",828,264);
            auto drops=insert("surface_ObjectDrops",1024,264);
            auto runoff=insert("surface_ObjectRunoff",1220,264);
            auto ripple=insert("surface_PuddleRipples",1416,264);
            graph.nodes.at(ripple).value=132;
            auto strength=insert("surface_SSRStrength",436,440);
            auto resolution=insert("surface_SSRResolution",630,440);
            auto blur=insert("surface_SSRBlur",828,440);
            auto temporal=insert("surface_SSRHistory",1024,440);
            auto water=insert("surface_WaterOptics",436,616);
            auto waves=insert("surface_WaterWaves",630,616);
            auto refract=insert("surface_WaterRefraction",828,616);
            auto turbidity=insert("surface_WaterTurbidity",1024,616);
            auto reflect=insert("surface_WaterReflection",1220,616);
            auto details=insert("surface_DetailTextures",436,792);
            auto range=insert("surface_DetailRange",630,792);
            auto colorDetail=insert("surface_DetailColor",828,792);
            auto normals=insert("surface_DetailNormal",1024,792);
            auto shine=insert("surface_DetailGloss",1220,792);
            auto last=shine;
            int offset=0;
            const int settings[]={1,14,11,32,47,17,23,38,1,73,1,3,42,1,-50,58,61,230,840,1,92,39,21,74,3,53,85,124,1,80,94,-15};
            for(const char* key:{"surface_ParallaxMaps","surface_ObjectSteps","surface_ObjectRange","surface_ObjectHeight",
                    "surface_ObjectAO","surface_TerrainSteps","surface_TerrainRange","surface_TerrainHeight",
                    "surface_ColorGrading","surface_LutStrength","surface_LutFirst","surface_LutSecond","surface_LutBlend",
                    "surface_EyeAdaptation","surface_Exposure","surface_Bloom","surface_Metering","surface_BrightMs","surface_DarkMs",
                    "surface_Occlusion","surface_AoStrength","surface_AoRadius","surface_AoRange","surface_SunContact",
                    "surface_ShaftMode","surface_Shafts","surface_ShaftLength","surface_ShaftRadius",
                    "surface_CycleWeather","surface_CycleRain","surface_CycleFog","surface_NightLight"}){
                auto node=insert(key,436+196*(offset%5),968+176*(offset/5));
                if(!node||!connect(last*16+2,node*16+1))return false;
                graph.nodes.at(node).value=settings[offset++];
                last=node;
            }
            auto cycle=insert("weather_cycle",436,2200);
            if(!cycle||!connect(last*16+2,cycle*16+1))return false;
            last=cycle;
            graph.nodes.at(range).value=31;
            graph.nodes.at(colorDetail).value=52;
            graph.nodes.at(normals).value=78;
            graph.nodes.at(shine).value=44;
            graph.nodes.at(waves).value=68;
            graph.nodes.at(refract).value=55;
            graph.nodes.at(turbidity).value=143;
            graph.nodes.at(reflect).value=86;
            graph.nodes.at(strength).value=112;
            graph.nodes.at(resolution).value=50;
            graph.nodes.at(blur).value=0;
            graph.nodes.at(temporal).value=73;
            graph.nodes.at(object).value=37;
            graph.nodes.at(drops).value=21;
            graph.nodes.at(runoff).value=64;
            if (!connect(advance*16+2,wet*16+1) || !connect(wet*16+2,gloss*16+1) ||
                !connect(gloss*16+2,object*16+1) || !connect(object*16+2,drops*16+1) ||
                !connect(drops*16+2,runoff*16+1) || !connect(runoff*16+2,ripple*16+1) ||
                !connect(ripple*16+2,strength*16+1) || !connect(strength*16+2,resolution*16+1) ||
                !connect(resolution*16+2,blur*16+1) || !connect(blur*16+2,temporal*16+1) ||
                !connect(temporal*16+2,water*16+1) || !connect(water*16+2,waves*16+1) ||
                !connect(waves*16+2,refract*16+1) || !connect(refract*16+2,turbidity*16+1) ||
                !connect(turbidity*16+2,reflect*16+1) || !connect(reflect*16+2,details*16+1) ||
                !connect(details*16+2,range*16+1) || !connect(range*16+2,colorDetail*16+1) ||
                !connect(colorDetail*16+2,normals*16+1) || !connect(normals*16+2,shine*16+1) ||
                !connect(last*16+2,invoke*16+1) || !connect(sub*16+2,set*16+1) ||
                !connect(amount*16+2,set*16+3) || !connect(set*16+2,wait*16+1) ||
                !connect(wait*16+2,ret*16+1) || !connect(read*16+2,ret*16+3) ||
                !connect(invoke*16+2,after*16+1)) return false;
        }
        return save();
    }
    bool verifyFile() const {
        BP::Graph disk;
        return BP::Graph::read(file,disk) && disk.encode()==graph.encode() &&
            graph.nodes.size()==(file.stem()=="storm"?65:10) && graph.edges.size()==(file.stem()=="storm"?64:12) &&
            tiles.size()==graph.nodes.size() && Links.size()==graph.edges.size() &&
            graph.nodes.at(5).y==(file.stem()=="storm"?385:96);
    }
};
}
