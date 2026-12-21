#pragma once
#include <algorithm>
#include "GammaPrefab.h"
#include <map>
#include <unordered_map>
#include <vector>

namespace GammaSDK {
// View index only. IX owns placements, membership, selection and transforms.
// Rebuild with UIObjectList::Refresh, never hold a placement through an undo.
class Hierarchy {
    using Item = UIObjectListItem;
    struct Node {
        Item* item;
        int parent = -1;
        std::vector<int> children;
        bool matches = false;
        bool branch = false;
        int depth = 0;
    };
    std::vector<Node> nodes;
    std::map<ObjClassID,std::vector<int>> roots;
    std::vector<int> visible;
    using Id=std::pair<u64,u64>;
    std::map<Id,bool> expanded;
    Id focused{};
    bool filtered = false;

    static Id key(CCustomObject* object) {
        const auto& id=object->GammaId;
        return {id.g[0],id.g[1]};
    }
    static bool contains(const char* text,const char* part) {
        const auto length=strlen(part);
        for (;*text;++text) if (!_strnicmp(text,part,length)) return true;
        return false;
    }
    bool append(int index,int depth) {
        Node& n=nodes[index];
        n.depth=depth;
        const auto pos=visible.size();
        visible.push_back(index);
        n.branch=false;
        for (const auto child:n.children)
            n.branch |= append(child,depth+1);
        if (!n.matches && !n.branch) {
            visible.pop_back();
            return false;
        }
        if (n.branch && !filtered && !expanded[key(n.item->Object)])
            visible.resize(pos+1);
        return true;
    }
public:
    void rebuild(UIObjectListItem& root) {
        nodes.clear();
        visible.clear();
        roots.clear();
        nodes.reserve(root.Items.size());
        std::unordered_map<CCustomObject*,int> byObject;
        for (auto* base:root.Items) {
            auto* item=static_cast<Item*>(base);
            byObject.emplace(item->Object,int(nodes.size()));
            nodes.push_back(Node{item});
        }
        for (int i=0;i<int(nodes.size());++i) {
            auto* object=nodes[i].item->Object;
            const auto owner=byObject.find(object->GetOwner());
            if (owner!=byObject.end()) {
                int ancestor=owner->second;
                while (ancestor!=-1 && ancestor!=i) ancestor=nodes[ancestor].parent;
                if (ancestor!=i) {
                    nodes[i].parent=owner->second;
                    nodes[owner->second].children.push_back(i);
                    continue;
                }
            }
            roots[object->FClassID].push_back(i);
        }
    }

    bool focusNext=false;
    size_t size() const { return nodes.size(); }
    bool verifyTemplates(CGroupObject& source,ObjectList members) {
        auto* a=members.front();
        auto* b=members.back();
        const auto count=Scene->ObjCount();
        const auto initialA=a->GetScale();
        const auto initialB=b->GetScale();
        source.SetRefName(a->GetName());
        CMemoryWriter original;
        source.SaveStream(original);
        CGroupObject left(nullptr,a->GetName()),right(nullptr,b->GetName());
        left.FParentTools=right.FParentTools=Scene->GetOTool(OBJCLASS_GROUP);
        auto apply=[](CGroupObject& group,CMemoryWriter& bytes) {
            IReader reader(bytes.pointer(),bytes.size());
            return group.GammaApplyTemplate(reader);
        };
        auto check=[&]() {
            if (!apply(left,original) || !apply(right,original)) return false;
            ObjectList l,r;
            if (left.GetObjects(l)!=2 || right.GetObjects(r)!=2) return false;
            auto* unique=l.front();
            const auto la=unique->GammaId,lb=l.back()->GammaId;
            const auto ra=r.front()->GammaId,rb=r.back()->GammaId;
            if (la==ra || lb==rb || la==a->GammaId || rb==b->GammaId) return false;
            unique->m_CO_Flags.set(CCustomObject::flObjectInGroupUnique,true);
            Fvector local=initialA,updated=initialA;
            local.x+=0.25f;
            updated.x+=0.5f;
            unique->SetScale(local);
            Fvector customB=initialB;
            customB.y+=0.34f;
            l.back()->m_CO_Flags.set(Prefab::keepScale,true);
            l.back()->SetScale(customB);
            left.SetRefName(source.RefName());
            right.SetRefName(source.RefName());
            CInifile ini("",false,false,false);
            left.SaveLTX(ini,"object_0");
            CMemoryWriter bytes,snapshot;
            ini.save_as(bytes,false);
            right.SaveStream(snapshot);
            left.Clear1();
            right.Clear1();
            IReader ltx(bytes.pointer(),bytes.size()),stream(snapshot.pointer(),snapshot.size());
            CInifile disk(&ltx);
            if (!left.LoadLTX(disk,"object_0") || !right.LoadStream(stream) ||
                left.GetObjects(l)!=2 || right.GetObjects(r)!=2 ||
                l.front()->GammaId!=la || l.back()->GammaId!=lb ||
                r.front()->GammaId!=ra || r.back()->GammaId!=rb ||
                !l.back()->m_CO_Flags.test(Prefab::keepScale)) return false;
            unique=l.front();
            source.UngroupObjects();
            members.reverse();
            source.GroupObjects(members);
            a->SetScale(updated);
            CMemoryWriter changed;
            source.SaveStream(changed);
            a->SetScale(initialA);
            if (!apply(left,changed) || !apply(right,changed)) return false;
            if (left.GetObjects(l)!=2 || right.GetObjects(r)!=2 ||
                l.back()!=unique || l.back()->GammaId!=la || l.front()->GammaId!=lb ||
                r.back()->GammaId!=ra || r.front()->GammaId!=rb ||
                !l.back()->GetScale().similar(local) || !r.back()->GetScale().similar(updated) ||
                !l.front()->GetScale().similar(customB) || !r.front()->GetScale().similar(initialB) ||
                !l.front()->GetPosition().similar(r.front()->GetPosition(),0.001f)) return false;
            source.UngroupObjects();
            members.pop_back();
            source.GroupObjects(members);
            CMemoryWriter reduced;
            source.SaveStream(reduced);
            if (apply(left,reduced) || !apply(right,reduced)) return false;
            return left.GetObjects(l)==2 && l.back()==unique && right.GetObjects(r)==1 &&
                r.front()->GammaId==rb;
        };
        const bool ok=check();
        left.Clear1();
        right.Clear1();
        Msg("GRE template update: LTX, stream, reordered, scale, unique override, removal = %d, scene objects %d -> %d",
            int(ok),int(count),int(Scene->ObjCount()));
        return ok && Scene->ObjCount()==count;
    }
    bool verifyMembership(ObjectList members) {
        if (members.size()!=2) return false;
        auto* a=members.front();
        auto* b=members.back();
        const xrGUID first=a->GammaId, second=b->GammaId;
        const bool sa=a->Selected(), sb=b->Selected();
        CGroupObject group(nullptr,"trees");
        group.FParentTools=Scene->GetOTool(OBJCLASS_GROUP);
        group.GroupObjects(members);
        Item list("");
        for (auto* obj:{a,b,static_cast<CCustomObject*>(&group)}) {
            auto* item=new Item(obj->GetName());
            item->Object=obj;
            item->Owner=&list;
            list.Items.push_back(item);
        }
        rebuild(list);
        const bool linked=nodes[0].parent==2 && nodes[1].parent==2 &&
            nodes[2].children.size()==2 && roots.size()==1;
        nodes[0].matches=true;
        filtered=true;
        append(2,0);
        const bool search=visible.size()==2 && visible[0]==2 && visible[1]==0;
        const bool templates=verifyTemplates(group,members);
        group.UngroupObjects();
        a->Select(sa);
        b->Select(sb);
        rebuild(list);
        return templates && linked && search && nodes[0].parent==-1 && nodes[1].parent==-1 &&
            a->GammaId==first && b->GammaId==second && first!=second;
    }

    void draw(UIObjectListItem& root,Item*& last,const char* filter,int visibility) {
        filtered=*filter!=0;
        int selected=-1, count=0;
        for (int i=0;i<int(nodes.size());++i) {
            auto& n=nodes[i];
            auto* obj=n.item->Object;
            n.matches=(!visibility || obj->Visible()==(visibility==1)) &&
                (!filtered || contains(obj->GetName(),filter));
            if (obj->Selected() && n.matches) {
                selected=i;
                ++count;
            }
        }
        Id current{};
        if (count==1) current=key(nodes[selected].item->Object);
        const bool reveal=count==1 && current!=focused;
        focused=current;
        if (reveal) {
            int i=selected;
            while (nodes[i].parent>=0) {
                i=nodes[i].parent;
                expanded[key(nodes[i].item->Object)]=true;
            }
            classOpen(nodes[i].item->Object->FClassID)=true;
        }
        visible.clear();
        for (const auto& entry:roots) {
            const auto pos=visible.size();
            visible.push_back(-1-int(entry.first));
            for (int i:entry.second) append(i,1);
            if (visible.size()==pos+1) visible.pop_back();
            else if (!filtered && !classOpen(entry.first)) visible.resize(pos+1);
        }
        if (reveal) {
            const auto found=std::find(visible.begin(),visible.end(),selected);
            if (found!=visible.end()) {
                const float y=float(found-visible.begin())*(ImGui::GetTextLineHeight()+2.f*ImGui::GetStyle().CellPadding.y);
                if (y<ImGui::GetScrollY() || y>ImGui::GetScrollY()+ImGui::GetWindowHeight()-2*ImGui::GetFrameHeight())
                    ImGui::SetScrollY((std::max)(0.f,y-ImGui::GetWindowHeight()*0.35f));
            }
        }
        ImGuiListClipper clip;
        clip.Begin(int(visible.size()));
        while (clip.Step()) {
            for (int row=clip.DisplayStart;row<clip.DisplayEnd;++row) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const auto index=visible[row];
                const auto flags=ImGuiTreeNodeFlags_SpanAvailWidth|ImGuiTreeNodeFlags_NoTreePushOnOpen;
                if (index<0) {
                    const auto type=ObjClassID(-1-index);
                    auto& open=classOpen(type);
                    ImGui::SetNextItemOpen(filtered || open,ImGuiCond_Always);
                    const auto now=ImGui::TreeNodeEx((void*)(uintptr_t)(type+1),flags,"%s",Scene->GetTool(type)->ClassDesc());
                    if (!filtered) open=now;
                    continue;
                }
                auto& node=nodes[index];
                auto* item=node.item;
                auto* obj=item->Object;
                char uuid[40];
                ImGui::PushID(generate_guid(obj->GammaId,uuid,sizeof(uuid)));
                const float indent=ImGui::GetStyle().IndentSpacing*node.depth;
                ImGui::Indent(indent);
                ImGuiTreeNodeFlags options=flags|ImGuiTreeNodeFlags_OpenOnArrow;
                if (!node.branch) options|=ImGuiTreeNodeFlags_Leaf;
                if (obj->Selected() || item->bIsSelected) options|=ImGuiTreeNodeFlags_Selected;
                if (node.branch) ImGui::SetNextItemOpen(filtered || expanded[key(obj)],ImGuiCond_Always);
                const bool open=ImGui::TreeNodeEx("##placement",options,"%s",obj->GetName());
                if (node.branch && !filtered) expanded[key(obj)]=open;
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                    const auto& io=ImGui::GetIO();
                    auto begin=visible.begin()+row, end=begin;
                    if (io.KeyShift && last) {
                        auto found=std::find_if(visible.begin(),visible.end(),[&](int k) {
                            return k>=0 && nodes[k].item==last;
                        });
                        if (found!=visible.end()) {
                            begin=(std::min)(found,end);
                            end=(std::max)(found,end);
                        }
                    }
                    if (!io.KeyCtrl) {
                        root.ClearSelcted();
                        Scene->SelectObjects(false,OBJCLASS_DUMMY);
                    }
                    for (auto it=begin;it<=end;++it) {
                        if (*it<0 || !nodes[*it].matches) continue;
                        auto* hit=nodes[*it].item;
                        hit->bIsSelected=!io.KeyCtrl || !(hit->bIsSelected || hit->Object->Selected());
                        hit->Object->Select(hit->bIsSelected);
                    }
                    if (!io.KeyShift || !last) last=item;
                    Fbox box;
                    if (ImGui::IsMouseDoubleClicked(0) && obj->GetBox(box))
                        UI->CurrentView().m_Camera.ZoomExtents(box);
                    UI->RedrawScene();
                }
                ImGui::Unindent(indent);
                ImGui::PopID();
            }
        }
    }
private:
    std::map<ObjClassID,bool> classes;
    bool& classOpen(ObjClassID id) {
        return classes.emplace(id,roots.size()==1).first->second;
    }
};
}
