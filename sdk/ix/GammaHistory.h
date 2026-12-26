#pragma once
#include <algorithm>
#include <functional>
#include <vector>

namespace GammaSDK {
struct Asset;
// Native scene snapshots stay in EScene. Records here order those steps
// relative to document edits, which only retain affected values.
class History {
public:
    enum class Kind { Scene,Document,Environment,Property };
    struct Step {
        Kind kind;
        void* owner;
        int field;
        std::function<bool()> undo,redo;
    };
private:
    std::vector<Step> past,future;
    bool applying=false;
    bool drag=false;
    static constexpr size_t limit=128;
public:
    bool (*command)(bool)=nullptr;
    // Any scene or document change. Remote clients compare it before editing.
    unsigned long long revision=1;
    void forget(void* owner) {
        for (auto* stack:{&past,&future})
            stack->erase(std::remove_if(stack->begin(),stack->end(),
                [owner](const Step& s){return s.owner==owner;}),stack->end());
        drag=false;
    }
    void resetScene() {
        ++revision;
        for (auto* stack:{&past,&future})
            stack->erase(std::remove_if(stack->begin(),stack->end(),
                [](const Step& s){return s.kind!=Kind::Document;}),stack->end());
        drag=false;
    }
    void endDrag() { drag=false; }
    void push(Step step,bool dragging=false) {
        if (applying) return;
        ++revision;
        future.clear();
        if (drag && !past.empty() && past.back().owner==step.owner &&
            past.back().field==step.field && past.back().kind==step.kind)
            past.back().redo=std::move(step.redo);
        else {
            if (past.size()==limit) past.erase(past.begin());
            past.push_back(std::move(step));
        }
        drag=dragging;
    }
    void savedScene(size_t depth) {
        ++revision;
        if (applying) return;
        if (depth<2) { forget(nullptr); return; }
        push({Kind::Scene,nullptr,0,{},{}});
        size_t count=0;
        for (auto& s:past) if (s.kind==Kind::Scene) ++count;
        while (count>=depth) {
            past.erase(std::find_if(past.begin(),past.end(),[](auto& s){return s.kind==Kind::Scene;}));
            --count;
        }
    }
    template<class T,class Setter>
    void edit(void* owner,int field,const T& before,const T& after,Setter restore,bool dragging,
              Kind kind=Kind::Document) {
        push({kind,owner,field,[=](){restore(before);return true;},
            [=](){restore(after);return true;}},dragging);
    }
    template<class Activate,class Native>
    bool move(bool redo,Activate activate,Native native) {
        auto& from=redo?future:past;
        auto& to=redo?past:future;
        if (applying || from.empty()) return false;
        applying=true;
        drag=false;
        const auto& s=from.back();
        const bool changed=activate(s) && (s.kind==Kind::Scene?native(redo):(redo?s.redo:s.undo)());
        if (changed) {
            ++revision;
            to.push_back(std::move(from.back()));
            from.pop_back();
        }
        applying=false;
        return changed;
    }
};
inline History history;
}
