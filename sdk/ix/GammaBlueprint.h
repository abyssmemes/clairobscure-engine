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
        explicit Tile(const BP::Node& n):INodeUnknown(n.op->title),node(n){ NodeID=n.id; }
        void Draw() override {
            const bool event=!strcmp(node.op->id,"start");
            ImNodes::PushColorStyle(ImNodesCol_TitleBar,event?IM_COL32(132,55,46,255):IM_COL32(34,81,99,255));
            ImNodes::BeginNode(node.id);
            ImNodes::BeginNodeTitleBar();
            ImGui::TextUnformatted(node.op->title);
            ImNodes::EndNodeTitleBar();
            for (auto& port:node.op->pins) {
                const auto color=port.type==BP::Type::Flow?IM_COL32(228,234,241,255):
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
        if (!op.parameter) return;
        int value=it->second.value;
        if (op.high==1 && op.low==0) {
            bool flag=value!=0;
            if (ImGui::Checkbox(op.parameter,&flag)) value=flag;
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
        ImGui::SetNextItemWidth(175);
        if (ImGui::BeginCombo("##add","Add node")) {
            for (const auto& op:BP::catalog) if (ImGui::Selectable(op.title)) {
                const auto offset=ImNodes::EditorContextGetPanning();
                int index=int(graph.nodes.size())%9;
                insert(op.id,int(48+190*(index%3)-offset.x),int(96+152*(index/3)-offset.y));
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete selection") && !rebuild) removeSelected();
        if (rebuild) sync();
        requested={};
        for (auto& tile:tiles) tile->node=graph.nodes.at(tile->node.id);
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
            auto invoke=insert("call",630,96);
            auto sub=insert("function",48,520);
            auto set=insert("set",240,520);
            auto wait=insert("delay",436,520);
            auto ret=insert("advance",630,520);
            auto read=insert("get",630,696);
            auto after=insert("advance",828,96);
            graph.nodes.at(wait).value=1200;
            graph.nodes.at(after).value=5;
            if (!connect(advance*16+2,invoke*16+1) || !connect(sub*16+2,set*16+1) ||
                !connect(amount*16+2,set*16+3) || !connect(set*16+2,wait*16+1) ||
                !connect(wait*16+2,ret*16+1) || !connect(read*16+2,ret*16+3) ||
                !connect(invoke*16+2,after*16+1)) return false;
        }
        return save();
    }
    bool verifyFile() const {
        BP::Graph disk;
        return BP::Graph::read(file,disk) && disk.encode()==graph.encode() &&
            graph.nodes.size()==(file.stem()=="storm"?12:5) && graph.edges.size()==(file.stem()=="storm"?11:4) &&
            tiles.size()==graph.nodes.size() && Links.size()==graph.edges.size() &&
            graph.nodes.at(5).y==(file.stem()=="storm"?385:290);
    }
};
}
