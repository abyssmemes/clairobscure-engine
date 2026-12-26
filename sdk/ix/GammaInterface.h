#pragma once
// Windows of the game: the tree of parts, the sheet where they are moved by the mouse, and their properties, as Control
// nodes of Godot. The document is the xml file of the game itself and every change touches only its own place in the text, so
// the windows of GAMMA open here as well, and what the editor does not understand in them stays as it was.
#include "GammaText.h"
#include "GammaGame.h"
#include "GammaThings.h"
#include "GammaCatalog.h"

namespace GammaSDK {
struct Markup {
    struct Attr { std::string name; size_t from,to; }; // the value without its quotes
    struct Tag {
        std::string name;
        int parent=-1,depth=0;
        std::vector<int> kids;
        std::vector<Attr> attrs;
        size_t begin=0,inside=0,close=0,end=0; // <  after >  </  after </...>
        bool single=false;
    };
    std::string text;
    std::vector<Tag> tags;

    static std::string plain(std::string s) {
        for (auto& [code,c]:std::initializer_list<std::pair<const char*,const char*>>{{"&lt;","<"},{"&gt;",">"},{"&quot;","\""},{"&amp;","&"}})
            for (size_t at=0;(at=s.find(code,at))!=std::string::npos;++at) s.replace(at,strlen(code),c);
        return s;
    }
    static std::string coded(const std::string& s) {
        std::string out;
        for (char c:s) if (c=='&') out+="&amp;"; else if (c=='<') out+="&lt;"; else if (c=='>') out+="&gt;"; else if (c=='"') out+="&quot;"; else out+=c;
        return out;
    }
    void parse() {
        tags.clear();
        std::vector<int> open;
        const auto& s=text;
        auto space=[](char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; };
        for (size_t at=0;(at=s.find('<',at))!=std::string::npos;) {
            if (!s.compare(at,4,"<!--")) { at=s.find("-->",at); if (at==std::string::npos) break; at+=3; continue; }
            if (at+1<s.size() && (s[at+1]=='?' || s[at+1]=='!')) { at=s.find('>',at); if (at==std::string::npos) break; continue; }
            if (at+1<s.size() && s[at+1]=='/') {
                auto end=s.find('>',at);
                if (end==std::string::npos) break;
                auto name=s.substr(at+2,end-at-2);
                while (!name.empty() && space(name.back())) name.pop_back();
                int i=int(open.size())-1;
                while (i>=0 && tags[open[i]].name!=name) --i;
                if (i>=0) {
                    for (int k=int(open.size())-1;k>=i;--k) { tags[open[k]].close=at; tags[open[k]].end=k==i?end+1:at; }
                    open.resize(i);
                }
                at=end+1;
                continue;
            }
            Tag t;
            t.begin=at++;
            const auto from=at;
            while (at<s.size() && !space(s[at]) && s[at]!='>' && s[at]!='/') ++at;
            t.name=s.substr(from,at-from);
            while (at<s.size() && s[at]!='>') {
                if (space(s[at]) || s[at]=='/') { t.single=s[at]=='/'; ++at; continue; }
                t.single=false;
                const auto a=at;
                while (at<s.size() && !space(s[at]) && s[at]!='=' && s[at]!='>' && s[at]!='/') ++at;
                Attr attr{s.substr(a,at-a),at,at};
                while (at<s.size() && space(s[at])) ++at;
                if (at>=s.size() || s[at]!='=') { if (at==a) ++at; continue; }
                ++at;
                while (at<s.size() && space(s[at])) ++at;
                if (at>=s.size() || s[at]!='"' && s[at]!='\'') continue;
                const char quote=s[at];
                attr.from=++at;
                at=s.find(quote,at);
                if (at==std::string::npos) at=s.size(); 
                attr.to=at;
                if (at<s.size()) ++at;
                t.attrs.push_back(std::move(attr));
            }
            if (at>=s.size() || t.name.empty()) break;
            t.inside=t.close=t.end=++at;
            t.parent=open.empty()?-1:open.back();
            t.depth=int(open.size());
            const int index=int(tags.size());
            if (t.parent>=0) tags[t.parent].kids.push_back(index);
            const bool goes=!t.single;
            tags.push_back(std::move(t));
            if (goes) open.push_back(index);
        }
        for (int i:open) tags[i].close=tags[i].end=s.size();
    }
    const Attr* find(int i,const char* name) const {
        for (auto& a:tags[i].attrs) if (a.name==name) return &a;
        return nullptr;
    }
    std::string attr(int i,const char* name,const char* none="") const {
        const auto* a=i<0?nullptr:find(i,name);
        return a?plain(text.substr(a->from,a->to-a->from)):none;
    }
    float number(int i,const char* name,float none=0) const { const auto s=attr(i,name); return s.empty()?none:float(atof(s.c_str())); }
    int child(int i,const char* name) const {
        if (i>=0) for (int k:tags[i].kids) if (tags[k].name==name) return k;
        return -1;
    }
    std::string inner(int i) const {
        if (i<0 || !tags[i].kids.empty()) return {};
        auto s=text.substr(tags[i].inside,tags[i].close-tags[i].inside);
        const auto a=s.find_first_not_of(" \t\r\n"),b=s.find_last_not_of(" \t\r\n");
        return a==std::string::npos?std::string():plain(s.substr(a,b-a+1));
    }
    // Every change reads the text again, numbers of tags before the place stay
    void set(int i,const char* name,const std::string& value,bool drop=false) {
        const auto& t=tags[i];
        if (const auto* a=find(i,name)) {
            if (drop) {
                const auto from=text.rfind(name,a->from);
                text.erase(from-1,a->to+1-(from-1));
            } else text.replace(a->from,a->to-a->from,coded(value));
        } else if (!drop) {
            auto at=t.inside-1;
            if (t.single) at=text.rfind('/',at);
            while (text[at-1]==' ') --at;
            text.insert(at," "+std::string(name)+"=\""+coded(value)+"\"");
        }
        parse();
    }
    void write(int i,const std::string& value) {
        open(i);
        text.replace(tags[i].inside,tags[i].close-tags[i].inside,coded(value));
        parse();
    }
    void open(int i) { // <a/> becomes <a></a>
        const auto& t=tags[i];
        if (!t.single) return;
        const auto slash=text.rfind('/',t.inside-1);
        text.replace(slash,t.inside-slash,"></"+t.name+">");
        parse();
    }
    std::string shift(int depth) const { return "\r\n"+std::string(size_t(std::max(0,depth)),'\t'); }
    // The new tag stands last in the parent, or first
    int insert(int parent,const std::string& piece,bool first=false) {
        open(parent);
        const auto& t=tags[parent];
        auto at=first?t.inside:t.close;
        if (!first) while (at>t.inside && (text[at-1]=='\t' || text[at-1]==' ' || text[at-1]=='\n' || text[at-1]=='\r')) --at;
        const bool bare=text.find('\n',at)>=t.close; // the closing tag stands on the same line
        const auto before=shift(t.depth+1);
        const auto depth=t.depth;
        text.insert(at,before+piece+(bare && !first?shift(depth):""));
        parse();
        for (int i=int(tags.size())-1;i>=0;--i) if (tags[i].begin==at+before.size()) return i;
        return -1;
    }
    void erase(int i) {
        auto from=tags[i].begin,to=tags[i].end;
        while (from && (text[from-1]=='\t' || text[from-1]==' ')) --from;
        if (from && text[from-1]=='\n') { --from; if (from && text[from-1]=='\r') --from; }
        text.erase(from,to-from);
        parse();
    }
    std::string piece(int i) const { return text.substr(tags[i].begin,tags[i].end-tags[i].begin); }
};

// Names of the pictures of the interface and their places in the sheets
class Atlas {
public:
    struct Part { std::string file; float x=0,y=0,w=0,h=0; };
private:
    std::map<std::string,Part> parts;
    std::vector<std::string> names;
    std::unordered_map<std::string,ref_texture> loaded;
    std::unordered_map<std::string,std::string> texts;
    std::map<std::string,ImU32> tones;
    bool spoken=false;
    static std::string file(const std::string& name) {
        string_path path;
        FS.update_path(path,"$game_config$",name.c_str());
        auto* in=FS.exist(path)?FS.r_open(path):nullptr;
        if (!in) return {};
        std::string out(static_cast<const char*>(in->pointer()),in->length());
        FS.r_close(in);
        return out;
    }
    Atlas() {
        string_path root;
        FS.update_path(root,"$game_config$","ui\\textures_descr\\");
        FS_FileSet found;
        FS.file_list(found,root,FS_ListFiles,"*.xml");
        for (auto& f:found) {
            Markup m;
            m.text=file(std::string("ui\\textures_descr\\")+f.name.c_str());
            m.parse();
            for (int i=0;i<int(m.tags.size());++i) if (m.tags[i].name=="texture" && m.tags[i].parent>=0) {
                const auto id=m.attr(i,"id");
                if (!id.empty()) parts[id]={m.attr(m.tags[i].parent,"name"),m.number(i,"x"),m.number(i,"y"),m.number(i,"width"),m.number(i,"height")};
            }
        }
        for (auto& [id,p]:parts) names.push_back(id);
        Markup m;
        m.text=file("ui\\color_defs.xml");
        m.parse();
        for (int i=0;i<int(m.tags.size());++i) if (m.tags[i].name=="color")
            tones[m.attr(i,"name")]=IM_COL32(int(m.number(i,"r",255)),int(m.number(i,"g",255)),int(m.number(i,"b",255)),int(m.number(i,"a",255)));
    }
public:
    static Atlas& get() { static Atlas one; return one; }
    const std::vector<std::string>& ids() const { return names; }
    static std::string raw(const std::string& name) { return file(name); }
    const Part* find(const std::string& id) {
        const auto it=parts.find(id);
        if (it!=parts.end()) return &it->second;
        if (id.find('\\')==std::string::npos) return nullptr;
        // a whole picture by the name of its file
        string_path path;
        FS.update_path(path,_game_textures_,(id+".dds").c_str());
        if (!FS.exist(path)) return nullptr;
        return &(parts[id]={id,0,0,0,0});
    }
    CTexture* texture(const std::string& name) {
        auto& t=loaded[name];
        if (!t) t.create(name.c_str());
        if (t && !t->surface_get()) t->Load();
        return t && t->surface_get()?&*t:nullptr;
    }
    bool tone(const std::string& name,ImU32& out) const { const auto it=tones.find(name); if (it==tones.end()) return false; out=it->second; return true; }
    std::string say(const std::string& id) { // the text of a name in the string table, in UTF-8
        if (!spoken) {
            spoken=true;
            Things::texts("text\\eng\\*.xml",[&](const std::string& t) {
                Things::ids(t,"<string ",[&](const std::string& name,size_t at) {
                    const auto from=t.find("<text>",at),end=t.find("</text>",at);
                    if (from!=std::string::npos && end!=std::string::npos && from<end) texts.emplace(name,Things::utf8(t.substr(from+6,end-from-6)));
                });
            });
        }
        const auto it=texts.find(id);
        return it==texts.end()?Things::utf8(id):it->second;
    }
};

class Interface final: public Asset {
    static constexpr const char* mark="-- Built by the editor of interfaces, changes made here are lost: ";
    fs::path path;
    std::string saved,name,note;
    Markup doc;
    int chosen=-1;
    std::set<std::string> hidden;
    bool own=false,grid=true;
    enum class Grip { None,Move,Size } grip=Grip::None;
    int sides=0; // 1 left 2 right 4 top 8 bottom
    ImVec2 grabbed{};
    std::string before;
    ImVec4 was{};
    char look[64]{};
    int wantedMove=-1,wantedInto=-1;

    struct Box { float x,y,w,h; };
    static std::string print(float v) {
        char s[32];
        snprintf(s,sizeof(s),"%.2f",v);
        std::string out=s;
        while (out.back()=='0') out.pop_back();
        if (out.back()=='.') out.pop_back();
        return out=="-0"?"0":out;
    }
    static std::string native(const std::string& s) { return BP::native(s); }
    static bool starts(const std::string& s,const char* with) { return !s.compare(0,strlen(with),with); }
    bool part(int i) const {
        const auto& t=doc.tags[i];
        if (t.parent<0) return false;
        if (doc.find(i,"kind")) return true;
        if (starts(t.name,"texture") || t.name=="text" || t.name=="text_color") return false;
        if ((t.name=="progress" || t.name=="background") && doc.find(t.parent,"max")) return false;
        return doc.find(i,"width") && doc.find(i,"height");
    }
    std::string kind(int i) const {
        const auto told=doc.attr(i,"kind");
        if (!told.empty()) return told;
        const auto& n=doc.tags[i].name;
        if (doc.find(i,"max") && doc.child(i,"progress")>=0) return "bar";
        if (n.find("check")!=std::string::npos) return "check";
        if (n.find("btn")!=std::string::npos || n.find("button")!=std::string::npos || doc.child(i,"text_color")>=0) return "button";
        return doc.child(i,"texture")<0 && doc.child(i,"text")>=0?"text":"picture";
    }
    std::string way(int i) const { // the name for the game: parent:child
        std::string out;
        for (;i>=0 && doc.tags[i].parent>=0;i=doc.tags[i].parent) out=doc.tags[i].name+(out.empty()?"":":")+out;
        return out;
    }
    int above(int i) const { for (i=doc.tags[i].parent;i>=0;i=doc.tags[i].parent) if (part(i)) return i; return -1; }
    int root() const { return doc.tags.empty()?-1:0; }
    Box box(int i) const {
        Box b{doc.number(i,"x"),doc.number(i,"y"),doc.number(i,"width"),doc.number(i,"height")};
        if (doc.attr(i,"alignment").find('c')!=std::string::npos) { b.x-=b.w*.5f; b.y-=b.h*.5f; }
        const int up=above(i);
        if (up>=0) { const auto a=box(up); b.x+=a.x; b.y+=a.y; }
        return b;
    }
    void restore(const std::string& text) {
        const auto keep=chosen>=0 && chosen<int(doc.tags.size())?way(chosen):"";
        doc.text=text;
        doc.parse();
        chosen=-1;
        for (int i=0;i<int(doc.tags.size());++i) if (part(i) && way(i)==keep) { chosen=i; break; }
    }
    void record(const std::string& old,int field,bool drag=false) {
        if (old==doc.text) return;
        history.edit(static_cast<Asset*>(this),field,old,doc.text,[this](const std::string& t) { restore(t); },drag);
        note.clear();
    }
    void set(int i,const char* key,const std::string& value,bool drop=false) {
        const auto old=doc.text;
        doc.set(i,key,value,drop);
        record(old,int(std::hash<std::string>()(way(i)+"/"+key)),ImGui::IsAnyItemActive());
    }
    // The value of a tag inside the part, which appears when it is needed
    int inside(int i,const char* tag) {
        const int k=doc.child(i,tag);
        return k>=0?k:doc.insert(i,"<"+std::string(tag)+"></"+tag+">",true);
    }
    bool taken(int parent,const std::string& wanted,int but=-1) const {
        for (int k:doc.tags[parent].kids) if (k!=but && doc.tags[k].name==wanted) return true;
        return false;
    }
    static const char* sample(const std::string& kind) {
        if (kind=="picture") return "width=\"128\" height=\"128\" stretch=\"1\"><texture r=\"90\" g=\"90\" b=\"90\" a=\"255\">ui_inGame2_white_rect</texture>";
        if (kind=="text") return "width=\"220\" height=\"26\"><text font=\"letterica18\" r=\"220\" g=\"220\" b=\"220\" align=\"l\" vert_align=\"c\">Text</text>";
        if (kind=="button") return "width=\"140\" height=\"30\" stretch=\"1\"><texture>ui_button_ordinary</texture><text font=\"letterica18\" r=\"220\" g=\"220\" b=\"220\" align=\"c\" vert_align=\"c\">Button</text>";
        if (kind=="frame") return "width=\"420\" height=\"300\" stretch=\"1\"><texture>ui_inGame2_pda_buttons_background</texture>";
        if (kind=="check") return "width=\"28\" height=\"28\" stretch=\"1\"><texture>ui_inGame2_checkbox</texture><text x=\"32\" font=\"letterica16\" r=\"220\" g=\"220\" b=\"220\" align=\"l\" vert_align=\"c\">Option</text>";
        if (kind=="bar") return "width=\"200\" height=\"14\" horz=\"1\" min=\"0\" max=\"100\" pos=\"60\"><progress stretch=\"1\"><texture>ui_inGame2_Patroni_HUD_red_bar</texture></progress>";
        return "width=\"220\" height=\"26\" stretch=\"1\" max_symb_count=\"64\"><texture>ui_inGame2_edit_box_2</texture><text font=\"letterica18\" r=\"220\" g=\"220\" b=\"220\" align=\"l\" vert_align=\"c\"></text>";
    }
    int add(const std::string& kind) {
        int to=chosen;
        if (to>=0) { const auto k=this->kind(to); if (k!="frame" && k!="picture") to=above(to); }
        if (to<0) to=root();
        if (to<0) return -1;
        const auto old=doc.text;
        std::string called;
        for (int n=1;called.empty() || taken(to,called);++n) called=kind+"_"+std::to_string(n);
        const Box in=to==root()?Box{0,0,1024,768}:box(to);
        std::string piece=sample(kind);
        const float w=float(atof(piece.c_str()+7)),h=float(atof(piece.c_str()+piece.find("height=")+8));
        int deep=doc.tags[to].depth+2; // every tag on its own line, an empty one stays whole
        for (size_t at=0;(at=piece.find("><",at))!=std::string::npos;) {
            const auto tag=piece.rfind('<',at);
            const bool closes=piece[at+2]=='/',opened=tag!=std::string::npos && piece[tag+1]!='/';
            if (opened && closes) { ++at; continue; }
            if (opened) ++deep;
            if (closes) --deep;
            const auto gap=doc.shift(deep);
            piece.insert(at+1,gap);
            at+=gap.size()+1;
        }
        piece="<"+called+" kind=\""+kind+"\" x=\""+print(roundf((in.w-w)*.5f))+"\" y=\""+print(roundf((in.h-h)*.5f))+"\" "+piece+doc.shift(doc.tags[to].depth+1)+"</"+called+">";
        chosen=doc.insert(to,piece);
        record(old,0);
        return chosen;
    }
    void erase() {
        if (chosen<0) return;
        const auto old=doc.text;
        const int i=chosen;
        chosen=-1;
        doc.erase(i);
        record(old,0);
    }
    void twin() {
        if (chosen<0) return;
        const auto old=doc.text;
        const int to=doc.tags[chosen].parent;
        const auto was=doc.tags[chosen].name;
        auto piece=doc.piece(chosen);
        auto stem=was;
        while (!stem.empty() && isdigit(u8(stem.back()))) stem.pop_back();
        std::string called;
        for (int n=2;called.empty() || taken(to,called);++n) called=stem+(stem.empty() || stem.back()!='_'?"_":"")+std::to_string(n);
        piece.replace(1,was.size(),called);
        if (const auto end=piece.rfind("</"+was);end!=std::string::npos) piece.replace(end+2,was.size(),called);
        const int i=doc.insert(to,piece);
        if (i<0) return;
        doc.set(i,"x",print(doc.number(i,"x")+12));
        doc.set(i,"y",print(doc.number(i,"y")+12));
        chosen=i;
        record(old,0);
    }
    // Into another part, its place on the screen stays
    void move(int i,int to) {
        for (int k=to;k>=0;k=doc.tags[k].parent) if (k==i) return;
        if (doc.tags[i].parent==to) return;
        if (taken(to,doc.tags[i].name)) { note="There is already "+doc.tags[i].name+" in that part"; return; }
        const auto old=doc.text;
        const auto b=box(i);
        const auto a=part(to)?box(to):Box{};
        const auto piece=doc.piece(i);
        const auto start=doc.tags[to].begin,mine=doc.tags[i].begin;
        const auto length=doc.text.size();
        doc.erase(i);
        const auto shifted=mine<start?start-(length-doc.text.size()):start;
        int into=-1;
        for (int k=0;k<int(doc.tags.size());++k) if (doc.tags[k].begin==shifted) into=k;
        const int made=into<0?-1:doc.insert(into,piece);
        if (made<0) { restore(old); return; }
        doc.set(made,"x",print(b.x-a.x));
        doc.set(made,"y",print(b.y-a.y));
        chosen=made;
        record(old,0);
    }

    // The sheet -------------------------------------------------------------------------------------------------------
    ImVec2 corner{};
    float kx=1,ky=1;
    ImU32 tone(int i,int none=255) const {
        ImU32 c;
        const auto named=doc.attr(i,"color");
        if (!named.empty() && Atlas::get().tone(named,c)) return c;
        return IM_COL32(int(doc.number(i,"r",float(none))),int(doc.number(i,"g",float(none))),int(doc.number(i,"b",float(none))),int(doc.number(i,"a",255)));
    }
    void image(ImDrawList* draw,const Atlas::Part& p,Box b,ImU32 color,bool stretch,const Box* cut=nullptr) {
        auto* t=Atlas::get().texture(p.file);
        if (!t || !t->get_SRView()) return;
        const float tw=float(t->get_Width()),th=float(t->get_Height());
        const Box from=cut && cut->w && cut->h?*cut:Box{p.x,p.y,p.w?p.w:tw,p.h?p.h:th};
        if (!stretch) { b.w=from.w; b.h=from.h; }
        draw->AddImage(t->get_SRView()->GetRawSRV(),at(b.x,b.y),at(b.x+b.w,b.y+b.h),ImVec2(from.x/tw,from.y/th),ImVec2((from.x+from.w)/tw,(from.y+from.h)/th),color);
    }
    ImVec2 at(float x,float y) const { return ImVec2(corner.x+x*kx,corner.y+y*ky); }
    void texture(ImDrawList* draw,int i,const Box& b,bool stretch) {
        for (auto* tag:{"texture","texture_e"}) {
            const int t=doc.child(i,tag);
            if (t<0) continue;
            auto& atlas=Atlas::get();
            const auto id=doc.inner(t);
            if (id.empty()) continue;
            const auto color=tone(t);
            const auto* corner_=atlas.find(id+"_lt");
            if (corner_) {
                const auto *tl=corner_,*br=atlas.find(id+"_rb");
                const float l=tl->w,u=tl->h,r=br?br->w:l,d=br?br->h:u;
                auto one=[&](const char* end,Box to) { if (const auto* p=atlas.find(id+end)) if (to.w>0 && to.h>0) image(draw,*p,to,color,true); };
                one("_back",{b.x+l,b.y+u,b.w-l-r,b.h-u-d});
                one("_t",{b.x+l,b.y,b.w-l-r,u}); one("_b",{b.x+l,b.y+b.h-d,b.w-l-r,d});
                one("_l",{b.x,b.y+u,l,b.h-u-d}); one("_r",{b.x+b.w-r,b.y+u,r,b.h-u-d});
                one("_lt",{b.x,b.y,l,u}); one("_rt",{b.x+b.w-r,b.y,r,u}); one("_lb",{b.x,b.y+b.h-d,l,d}); one("_rb",{b.x+b.w-r,b.y+b.h-d,r,d});
                return;
            }
            if (const auto* p=atlas.find(id)) { const Box cut{doc.number(t,"x"),doc.number(t,"y"),doc.number(t,"width"),doc.number(t,"height")}; image(draw,*p,b,color,stretch,&cut); return; }
            const auto *left=atlas.find(id+"_b"),*middle=atlas.find(id+"_back"),*right=atlas.find(id+"_e");
            if (left && middle && right) {
                image(draw,*middle,{b.x+left->w,b.y,b.w-left->w-right->w,b.h},color,true);
                image(draw,*left,{b.x,b.y,left->w,b.h},color,true);
                image(draw,*right,{b.x+b.w-right->w,b.y,right->w,b.h},color,true);
            } else if (right) image(draw,*right,b,color,true); // a button at rest
            return;
        }
    }
    void words(ImDrawList* draw,int i,const Box& b) {
        const int t=doc.child(i,"text");
        if (t<0) return;
        const auto id=doc.inner(t);
        if (id.empty()) return;
        const auto s=Atlas::get().say(id);
        const auto font=doc.attr(t,"font");
        const auto digits=font.find_first_of("0123456789");
        const float high=(digits==std::string::npos?14.f:float(atoi(font.c_str()+digits))*.92f)*ky;
        const float wrap=doc.number(t,"complex_mode") || doc.number(i,"complex_mode")?b.w*kx:0;
        const auto size=ImGui::GetFont()->CalcTextSizeA(high,1e9f,wrap,s.c_str());
        auto p=at(b.x+doc.number(t,"x"),b.y+doc.number(t,"y"));
        if (!own && kind(i)=="check") if (const auto* a=Atlas::get().find(doc.inner(doc.child(i,"texture"))+"_e")) p.x+=a->w*kx; // the game adds the width of the picture, its own files count on it
        const auto align=doc.attr(t,"align"),vert=doc.attr(t,"vert_align");
        if (align=="c") p.x+=(b.w*kx-size.x)*.5f; else if (align=="r") p.x+=b.w*kx-size.x;
        if (vert=="c") p.y+=(b.h*ky-size.y)*.5f; else if (vert=="b") p.y+=b.h*ky-size.y;
        const int state=doc.child(doc.child(i,"text_color"),"e");
        draw->AddText(ImGui::GetFont(),high,p,tone(state>=0?state:t),s.c_str(),nullptr,wrap);
    }
    bool visible(int i) const { for (;i>=0;i=doc.tags[i].parent) if (hidden.count(way(i))) return false; return true; }
    void paint(ImDrawList* draw,int i) {
        if (part(i)) {
            if (hidden.count(way(i))) return;
            const auto b=box(i);
            if (kind(i)=="bar") {
                if (const int k=doc.child(i,"background");k>=0) texture(draw,k,b,true);
                const float low=doc.number(i,"min"),top=doc.number(i,"max",100),full=top>low?std::clamp((doc.number(i,"pos")-low)/(top-low),0.f,1.f):0;
                auto f=b;
                if (doc.number(i,"horz") || doc.attr(i,"mode")=="horz") f.w*=full; else { f.y+=f.h*(1-full); f.h*=full; }
                if (const int k=doc.child(i,"progress");k>=0) texture(draw,k,f,true);
            } else texture(draw,i,b,doc.number(i,"stretch")!=0);
            words(draw,i,b);
            if (grid) draw->AddRect(at(b.x,b.y),at(b.x+b.w,b.y+b.h),IM_COL32(255,255,255,26));
        }
        const auto kids=doc.tags[i].kids;
        for (int k:kids) paint(draw,k);
    }
    int under(ImVec2 m) const {
        int best=-1;
        float size=1e12f;
        // What is drawn later lies above, but a small thing under a big empty one is meant more often
        for (int i=0;i<int(doc.tags.size());++i) if (part(i) && visible(i)) {
            const auto b=box(i);
            const auto p=at(b.x,b.y),q=at(b.x+b.w,b.y+b.h);
            if (m.x<p.x || m.y<p.y || m.x>q.x || m.y>q.y) continue;
            if (b.w*b.h<=size) { size=b.w*b.h; best=i; }
        }
        return best;
    }
    void sheet() {
        const auto from=ImGui::GetCursorScreenPos();
        const auto room=ImGui::GetContentRegionAvail();
        if (room.x<80 || room.y<60) return;
        const float wide=std::min(room.x-16,(room.y-16)*16/9),high=wide*9/16;
        corner=ImVec2(floorf(from.x+(room.x-wide)*.5f),floorf(from.y+(room.y-high)*.5f));
        kx=wide/1024; ky=high/768;
        ImGui::InvisibleButton("##sheet",room);
        const bool over=ImGui::IsItemHovered();
        auto* draw=ImGui::GetWindowDrawList();
        draw->PushClipRect(from,ImVec2(from.x+room.x,from.y+room.y),true);
        draw->AddRectFilled(from,ImVec2(from.x+room.x,from.y+room.y),tone(IM_COL32(30,31,34,255),IM_COL32(211,213,219,255)));
        draw->AddRectFilled(at(0,0),at(1024,768),IM_COL32(44,48,46,255));
        if (grid) for (int i=1;i<16;++i) {
            draw->AddLine(at(i*64.f,0),at(i*64.f,768),IM_COL32(255,255,255,i==8?30:10));
            if (i<12) draw->AddLine(at(0,i*64.f),at(1024,i*64.f),IM_COL32(255,255,255,i==6?30:10));
        }
        if (root()>=0) paint(draw,root());
        const auto m=ImGui::GetIO().MousePos;
        int side=0;
        if (chosen>=0 && chosen<int(doc.tags.size()) && part(chosen)) {
            const auto b=box(chosen);
            const auto p=at(b.x,b.y),q=at(b.x+b.w,b.y+b.h);
            draw->AddRect(p,q,IM_COL32(255,190,80,255),0,0,1.5f);
            for (int x=0;x<3;++x) for (int y=0;y<3;++y) if (x!=1 || y!=1) {
                const ImVec2 c(p.x+(q.x-p.x)*x*.5f,p.y+(q.y-p.y)*y*.5f);
                draw->AddRectFilled(ImVec2(c.x-4,c.y-4),ImVec2(c.x+4,c.y+4),IM_COL32(255,190,80,255));
                if (over && fabsf(m.x-c.x)<=6 && fabsf(m.y-c.y)<=6) side=(x==0?1:x==2?2:0)|(y==0?4:y==2?8:0);
            }
            const int s=grip==Grip::Size?sides:side;
            if (s) ImGui::SetMouseCursor((s&3)&&(s&12)?((s&1)!=0)==((s&4)!=0)?ImGuiMouseCursor_ResizeNWSE:ImGuiMouseCursor_ResizeNESW:s&3?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_ResizeNS);
        }
        if (ImGui::IsItemClicked(0)) {
            if (side) { grip=Grip::Size; sides=side; }
            else {
                // The chosen one is moved even when something small lies on it, Alt goes through
                const int hit=under(m);
                bool held=false;
                if (chosen>=0 && ImGui::GetIO().KeyAlt) held=true;
                if (!held) chosen=hit;
                grip=chosen>=0?Grip::Move:Grip::None;
            }
            if (grip!=Grip::None) {
                grabbed=m;
                before=doc.text;
                was=ImVec4(doc.number(chosen,"x"),doc.number(chosen,"y"),doc.number(chosen,"width"),doc.number(chosen,"height"));
            }
        }
        if (grip!=Grip::None && ImGui::IsMouseDown(0) && chosen>=0) {
            float dx=(m.x-grabbed.x)/kx,dy=(m.y-grabbed.y)/ky;
            if (fabsf(m.x-grabbed.x)+fabsf(m.y-grabbed.y)>3 || doc.text!=before) drag(draw,dx,dy);
        } else if (grip!=Grip::None) {
            if (doc.text!=before) record(before,0);
            grip=Grip::None;
        }
        if (ImGui::BeginDragDropTarget()) { // a picture from the library
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) {
                const std::string got=static_cast<const char*>(load->Data);
                if (Atlas::get().find(got)) {
                    const auto old=doc.text;
                    chosen=-1;
                    const int i=add("picture");
                    doc.write(doc.child(i,"texture"),got);
                    for (auto* c:{"r","g","b"}) doc.set(doc.child(i,"texture"),c,"255");
                    doc.set(i,"x",print(roundf((m.x-corner.x)/kx-64)));
                    doc.set(i,"y",print(roundf((m.y-corner.y)/ky-64)));
                    record(old,0);
                } else note="That is not a picture";
            }
            ImGui::EndDragDropTarget();
        }
        if ((over || ImGui::IsWindowFocused()) && chosen>=0 && !ImGui::GetIO().WantTextInput) {
            const float step=ImGui::GetIO().KeyShift?10.f:1.f;
            float dx=0,dy=0;
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) dx=-step;
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) dx=step;
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) dy=-step;
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) dy=step;
            if (dx || dy) {
                const auto old=doc.text;
                doc.set(chosen,"x",print(doc.number(chosen,"x")+dx));
                doc.set(chosen,"y",print(doc.number(chosen,"y")+dy));
                record(old,1,true);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Delete)) erase();
            else if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D)) twin();
        }
        draw->PopClipRect();
    }
    void drag(ImDrawList* draw,float dx,float dy) {
        float x=was.x,y=was.y,w=was.z,h=was.w;
        if (grip==Grip::Move) {
            if (ImGui::GetIO().KeyShift) { if (fabsf(dx)>fabsf(dy)) dy=0; else dx=0; }
            x+=dx; y+=dy;
        } else {
            if (sides&1) { x+=dx; w-=dx; } if (sides&2) w+=dx;
            if (sides&4) { y+=dy; h-=dy; } if (sides&8) h+=dy;
            w=std::max(w,2.f); h=std::max(h,2.f);
        }
        x=roundf(x); y=roundf(y); w=roundf(w); h=roundf(h);
        // Edges and middles stick to those of the neighbours and of the parent, Ctrl lets go
        if (grip==Grip::Move && !ImGui::GetIO().KeyCtrl) {
            const int up=above(chosen);
            const Box in=up<0?Box{0,0,1024,768}:box(up);
            const float ox=up<0?0:in.x,oy=up<0?0:in.y;
            std::vector<Box> near_{{0,0,in.w,in.h}};
            for (int k:doc.tags[doc.tags[chosen].parent].kids) if (k!=chosen && part(k) && visible(k)) near_.push_back({doc.number(k,"x"),doc.number(k,"y"),doc.number(k,"width"),doc.number(k,"height")});
            float bestX=4,bestY=4,toX=x,toY=y,lineX=-1e9f,lineY=-1e9f;
            for (auto& n:near_) for (int a=0;a<3;++a) for (int b=0;b<3;++b) {
                const float gx=n.x+n.w*b*.5f,gy=n.y+n.h*b*.5f;
                if (fabsf(x+w*a*.5f-gx)<bestX) { bestX=fabsf(x+w*a*.5f-gx); toX=gx-w*a*.5f; lineX=gx; }
                if (fabsf(y+h*a*.5f-gy)<bestY) { bestY=fabsf(y+h*a*.5f-gy); toY=gy-h*a*.5f; lineY=gy; }
            }
            x=toX; y=toY;
            if (lineX>-1e8f) draw->AddLine(at(ox+lineX,oy),at(ox+lineX,oy+in.h),IM_COL32(255,90,160,200));
            if (lineY>-1e8f) draw->AddLine(at(ox,oy+lineY),at(ox+in.w,oy+lineY),IM_COL32(255,90,160,200));
        }
        doc.set(chosen,"x",print(x));
        doc.set(chosen,"y",print(y));
        if (grip==Grip::Size) { doc.set(chosen,"width",print(w)); doc.set(chosen,"height",print(h)); }
    }

    void tree(int i) {
        const auto& t=doc.tags[i];
        if (!part(i)) { for (int k:std::vector<int>(t.kids)) tree(k); return; }
        bool leaf=true;
        std::function<bool(int)> holds=[&](int k) { if (part(k)) return true; for (int c:doc.tags[k].kids) if (holds(c)) return true; return false; };
        for (int k:t.kids) if (holds(k)) leaf=false;
        ImGui::PushID(int(t.begin));
        const auto id=way(i);
        bool on=!hidden.count(id);
        if (ImGui::SmallButton(on?"o":"-")) { if (on) hidden.insert(id); else hidden.erase(id); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show here. The game shows it anyway");
        ImGui::SameLine();
        ImGuiTreeNodeFlags flags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_SpanAvailWidth|(own?ImGuiTreeNodeFlags_DefaultOpen:0);
        if (leaf) flags|=ImGuiTreeNodeFlags_Leaf;
        if (i==chosen) flags|=ImGuiTreeNodeFlags_Selected;
        if (chosen>=0 && i!=chosen && grip==Grip::None) for (int k=doc.tags[chosen].parent;k>=0;k=doc.tags[k].parent) if (k==i && opened!=chosen) ImGui::SetNextItemOpen(true);
        const bool open=ImGui::TreeNodeEx("##part",flags,"%s",t.name.c_str());
        if (ImGui::IsItemClicked()) chosen=i;
        if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("GRE_PART",&i,sizeof(i)); ImGui::TextUnformatted(t.name.c_str()); ImGui::EndDragDropSource(); }
        if (ImGui::BeginDragDropTarget()) {
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_PART")) { wantedMove=*static_cast<const int*>(load->Data); wantedInto=i; }
            ImGui::EndDragDropTarget();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s",kind(i).c_str());
        if (open) { for (int k:std::vector<int>(t.kids)) tree(k); ImGui::TreePop(); }
        ImGui::PopID();
    }
    int opened=-1;

    // Properties ------------------------------------------------------------------------------------------------------
    static bool row(const char* label) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1);
        return true;
    }
    void number(const char* label,int i,const char* key,float none=0) {
        row(label);
        ImGui::PushID(label);
        float v=doc.number(i,key,none);
        if (ImGui::DragFloat("##v",&v,1,0,0,"%.6g")) set(i,key,print(v));
        ImGui::PopID();
    }
    void flag(const char* label,int i,const char* key) {
        row(label);
        ImGui::PushID(label);
        bool v=doc.number(i,key)!=0;
        if (ImGui::Checkbox("##v",&v)) set(i,key,v?"1":"0");
        ImGui::PopID();
    }
    void choice(const char* label,int i,const char* key,const std::vector<std::pair<const char*,const char*>>& all) {
        row(label);
        ImGui::PushID(label);
        const auto now=doc.attr(i,key);
        const char* shown=now.c_str();
        for (auto& [value,title]:all) if (now==value) shown=title;
        if (ImGui::BeginCombo("##v",shown)) {
            for (auto& [value,title]:all) if (ImGui::Selectable(title,now==value)) set(i,key,value);
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    void color(const char* label,int i) {
        row(label);
        ImGui::PushID(label);
        auto c=ImGui::ColorConvertU32ToFloat4(tone(i));
        if (ImGui::ColorEdit4("##v",&c.x,ImGuiColorEditFlags_AlphaBar)) {
            const auto old=doc.text;
            if (doc.find(i,"color")) doc.set(i,"color","",true);
            const std::pair<const char*,float> all[]={{"r",c.x},{"g",c.y},{"b",c.z},{"a",c.w}};
            for (auto& [key,v]:all) doc.set(i,key,std::to_string(int(v*255+.5f)));
            record(old,int(std::hash<std::string>()(way(i)+"/color")),true);
        }
        ImGui::PopID();
    }
    void line(const char* label,int i,const char* tag,const char* hint="") { // the text inside a tag
        row(label);
        ImGui::PushID(label);
        const int t=doc.child(i,tag);
        char text[1024];
        strncpy_s(text,Things::utf8(doc.inner(t)).c_str(),_TRUNCATE);
        if (ImGui::InputTextWithHint("##v",hint,text,sizeof(text))) {
            const auto old=doc.text;
            doc.write(inside(i,tag),native(text));
            record(old,int(std::hash<std::string>()(way(i)+"/"+tag)),true);
        }
        ImGui::PopID();
    }
    void pick(int i,const char* tag) {
        row("Picture");
        ImGui::PushID(tag);
        const auto now=doc.inner(doc.child(i,tag));
        auto put=[&](const std::string& id) {
            const auto old=doc.text;
            doc.write(inside(i,tag),id);
            record(old,0);
        };
        if (ImGui::Button(now.empty()?"Choose":now.c_str(),ImVec2(-1,0))) { look[0]=0; ImGui::OpenPopup("##pictures"); }
        if (ImGui::BeginDragDropTarget()) {
            if (auto* load=ImGui::AcceptDragDropPayload("GRE_NAME")) {
                const std::string got=static_cast<const char*>(load->Data);
                if (Atlas::get().find(got)) put(got); else note="That is not a picture";
            }
            ImGui::EndDragDropTarget();
        }
        ImGui::SetNextWindowSize(ImVec2(620,520));
        if (ImGui::BeginPopup("##pictures")) {
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##look","find",look,sizeof(look));
            std::string word=Blueprint::typed(look);
            _strlwr(word.data());
            static std::vector<const std::string*> found;
            static std::string last="?";
            if (word!=last || ImGui::IsWindowAppearing()) {
                last=word;
                found.clear();
                for (auto& id:Atlas::get().ids()) { auto l=id; _strlwr(l.data()); if (l.find(word)!=std::string::npos) found.push_back(&id); }
            }
            if (ImGui::BeginChild("##all")) {
                constexpr float side=88;
                const int columns=std::max(1,int(ImGui::GetContentRegionAvail().x/(side+8)));
                ImGuiListClipper clip;
                clip.Begin((int(found.size())+columns-1)/columns,side+8);
                while (clip.Step()) for (int r=clip.DisplayStart;r<clip.DisplayEnd;++r) for (int c=0;c<columns;++c) {
                    const int k=r*columns+c;
                    if (k>=int(found.size())) break;
                    if (c) ImGui::SameLine(0,8);
                    ImGui::PushID(k);
                    const auto p=ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##one",*found[k]==now,0,ImVec2(side,side))) { put(*found[k]); ImGui::CloseCurrentPopup(); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",found[k]->c_str());
                    if (const auto* a=Atlas::get().find(*found[k]);a && a->w>0) {
                        char key[400];
                        snprintf(key,sizeof(key),"a:%s|%d|%d|%d|%d",a->file.c_str(),int(a->x),int(a->y),int(a->w),int(a->h));
                        Catalog::get().image(key,ImVec2(p.x+2,p.y+2),side-4);
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    void page() { // properties of the whole window
        const int r=root();
        if (r<0) return;
        if (!ImGui::BeginTable("##window",2,ImGuiTableFlags_SizingStretchProp)) return;
        row("Interface"); ImGui::TextUnformatted(name.c_str());
        if (own) {
            flag("Takes the mouse",r,"cursor");
            flag("Open from the start",r,"start");
        }
        ImGui::EndTable();
        ImGui::TextWrapped(own?"With the mouse it is a menu, the player stands while it is open. Without it, it is a part of the screen of the player."
            :"This is a window of the game. The changes go into the project, the game shows them when it opens the window anew. On a wide screen the windows of the engine take the file with _16, those of scripts the file without it.");
    }
    bool rename(const std::string& to) {
        if (!TextDocument::validName(to.c_str())) { note="Small Latin letters, digits and _ make a name"; return false; }
        if (taken(doc.tags[chosen].parent,to,chosen)) { note="There is already "+to; return false; }
        const auto old=doc.text;
        const auto t=doc.tags[chosen];
        if (!t.single) doc.text.replace(t.close+2,t.name.size(),to);
        doc.text.replace(t.begin+1,t.name.size(),to);
        doc.parse();
        record(old,0);
        return true;
    }
    char called[64]{};
    std::string calledOf;
    static std::string code(const std::string& s) { return BP::Compiler::quote(s); }
    // Which parts the window has, for the game
    bool build(std::string& out) {
        std::map<int,int> number;
        std::string parts;
        int count=0;
        for (int i=0;i<int(doc.tags.size());++i) if (part(i)) {
            const auto id=way(i);
            if (taken(doc.tags[i].parent,doc.tags[i].name,i)) { note="Two parts are called "+id; chosen=i; return false; }
            const int up=above(i);
            number[i]=++count;
            parts+="\t{"+code(id)+", "+code(kind(i))+", "+std::to_string(up<0?0:number[up])+", "+code(doc.tags[i].name);
            // The game moves the text of a check mark by the width of its picture, here it stands where it was put
            if (const int t=doc.child(i,"text");t>=0 && kind(i)=="check") parts+=", "+print(doc.number(t,"x"))+", "+print(doc.number(t,"y"));
            parts+="},\n";
        }
        out=std::string(mark)+name+".xml\nfunction on_game_start() gre_ui.add({name = "+code(name)+", file = "+code(name+".xml")+
            ", cursor = "+(doc.number(root(),"cursor")?"true":"false")+", start = "+(doc.number(root(),"start")?"true":"false")+", parts = {\n"+parts+"}}) end\n";
        return true;
    }
    static bool put(const fs::path& to,const std::string& bytes) {
        std::error_code ec;
        fs::create_directories(to.parent_path(),ec);
        CMemoryWriter out;
        out.w(bytes.data(),u32(bytes.size()));
        out.save_to(to.string().c_str());
        return BP::contents(to)==bytes;
    }
public:
    static fs::path sources() { std::error_code ec; return fs::current_path(ec)/"gamedata"/"configs"/"ui"; }
    static fs::path script(const std::string& name) { std::error_code ec; return fs::current_path(ec)/"gamedata"/"scripts"/("gui_"+name+".script"); }
    static bool accepts(const fs::path& p) { return p.extension()==".xml" && p.parent_path()==sources(); }
    static fs::path destination(const char* wanted) {
        if (!TextDocument::validName(wanted)) return {};
        std::error_code ec;
        const auto to=sources()/(std::string(wanted)+".xml");
        return fs::exists(to,ec) || !Atlas::raw(std::string("ui\\")+wanted+".xml").empty()?fs::path():to;
    }
    static fs::path create(const char* wanted) {
        const auto to=destination(wanted);
        const std::string text="<w clair=\"1\" cursor=\"1\" start=\"0\">\r\n</w>\r\n";
        if (to.empty() || !put(to,text)) return {};
        return to;
    }
    bool load(const fs::path& from) {
        std::error_code ec;
        path=from;
        name=from.stem().string();
        doc.text=fs::exists(from,ec)?BP::contents(from):Atlas::raw("ui\\"+name+".xml"); // the one of the game, a copy appears with the first save
        doc.parse();
        saved=doc.text;
        own=root()>=0 && doc.find(0,"clair");
        return root()>=0;
    }
    bool dirty() override { return doc.text!=saved; }
    bool save() override {
        std::string built;
        if (own && !build(built)) return false;
        if (!put(path,doc.text) || own && !put(script(name),built)) { note="The file can not be written"; return false; }
        saved=doc.text;
        note.clear();
        if (stage.link.open()) GameView::tell(own?"live.rescan() gre_live.reload(\"gui_"+name+"\")":"live.rescan()");
        return true;
    }
    bool verifyEdit() override { return true; }
    void tools() override {
        if (ImGui::Button("Add")) ImGui::OpenPopup("##add");
        if (ImGui::BeginPopup("##add")) {
            static const std::pair<const char*,const char*> all[]={{"frame","Panel"},{"button","Button"},{"text","Text"},{"picture","Picture"},{"bar","Bar"},{"check","Check mark"},{"input","Text field"}};
            for (auto& [kind,title]:all) if (ImGui::MenuItem(title)) add(kind);
            ImGui::EndPopup();
        }
        if (ImGui::IsItemHovered() && !own) ImGui::SetTooltip("The scripts of the game do not know of new parts, they see only what they look for");
        ImGui::SameLine();
        ImGui::BeginDisabled(chosen<0);
        if (ImGui::Button("Duplicate")) twin();
        ImGui::SameLine();
        if (ImGui::Button("Delete")) erase();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Checkbox("Grid",&grid);
        if (own && playing() && stage.link.open()) {
            ImGui::SameLine();
            if (ImGui::Button("Open in the game")) { if (!dirty() || save()) GameView::tell("gre_ui.show("+code(name)+")"); }
            ImGui::SameLine();
            if (ImGui::Button("Close in the game")) GameView::tell("gre_ui.hide("+code(name)+")");
        }
        if (!note.empty()) { ImGui::SameLine(); ImGui::TextColored(ink(ImVec4(1,.72f,.4f,1)),"%s",note.c_str()); }
    }
    void center() override {
        if (chosen>=int(doc.tags.size())) chosen=-1;
        if (ImGui::BeginTable("##interface",2,ImGuiTableFlags_Resizable,ImVec2(-.001f,-.001f))) {
            ImGui::TableSetupColumn("##tree",ImGuiTableColumnFlags_WidthFixed,270);
            ImGui::TableSetupColumn("##sheet",ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##parts")) {
                if (ImGui::Selectable(name.c_str(),chosen<0)) chosen=-1;
                if (ImGui::BeginDragDropTarget()) {
                    if (auto* load=ImGui::AcceptDragDropPayload("GRE_PART")) { wantedMove=*static_cast<const int*>(load->Data); wantedInto=root(); }
                    ImGui::EndDragDropTarget();
                }
                const int now=chosen;
                if (root()>=0) tree(root());
                opened=now;
            }
            ImGui::EndChild();
            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##place",ImVec2(0,0),0,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse)) sheet();
            ImGui::EndChild();
            ImGui::EndTable();
        }
        if (wantedMove>=0) { move(wantedMove,wantedInto); wantedMove=-1; }
    }
    void inspect() override {
        if (chosen<0 || chosen>=int(doc.tags.size())) { page(); return; }
        const int i=chosen;
        const auto k=kind(i);
        if (calledOf!=way(i)) { calledOf=way(i); strncpy_s(called,doc.tags[i].name.c_str(),_TRUNCATE); }
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##called",called,sizeof(called));
        if (ImGui::IsItemDeactivatedAfterEdit()) { rename(called); calledOf.clear(); if (chosen<0) return; }
        ImGui::TextDisabled("%s",k.c_str());
        if (!ImGui::BeginTable("##part",2,ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupColumn("##a",ImGuiTableColumnFlags_WidthStretch,.35f);
        ImGui::TableSetupColumn("##b",ImGuiTableColumnFlags_WidthStretch,.65f);
        number("Left",i,"x"); number("Top",i,"y"); number("Width",i,"width"); number("Height",i,"height");
        if (k=="bar") {
            number("Least",i,"min"); number("Most",i,"max",100); number("Value",i,"pos");
            flag("Horizontal",i,"horz");
            if (const int p=doc.child(i,"progress");p>=0) { pick(p,"texture"); if (const int t=doc.child(p,"texture");t>=0) color("Colour",t); }
        } else if (k!="text" || doc.child(i,"texture")>=0) {
            pick(i,doc.child(i,"texture")<0 && doc.child(i,"texture_e")>=0?"texture_e":"texture");
            if (const int t=doc.child(i,"texture");t>=0 && k!="button") color("Tint",t);
            flag("Stretch",i,"stretch");
        }
        if (k!="frame" && k!="bar") {
            line("Text",i,"text",k=="picture"?"none":"");
            if (const int t=doc.child(i,"text");t>=0) {
                choice("Font",t,"font",{{"small","Small"},{"letterica16","Text 16"},{"letterica18","Text 18"},{"letterica25","Text 25"},{"graffiti19","Head 19"},{"graffiti22","Head 22"},{"graffiti32","Head 32"},{"graffiti50","Head 50"}});
                color("Text colour",t);
                choice("Across",t,"align",{{"l","Left"},{"c","Middle"},{"r","Right"}});
                choice("Down",t,"vert_align",{{"t","Top"},{"c","Middle"},{"b","Bottom"}});
                flag("Several lines",t,"complex_mode");
            }
        }
        if (k!="frame") {
            row("Hint");
            char text[256];
            strncpy_s(text,Things::utf8(doc.attr(i,"hint")).c_str(),_TRUNCATE);
            if (ImGui::InputText("##hint",text,sizeof(text))) set(i,"hint",native(text));
        }
        ImGui::EndTable();
        if (own && (k=="button" || k=="check" || k=="input")) {
            ImGui::SeparatorText(k=="button"?"When it is pressed":"When it is changed");
            if (ImGui::Button("Open the blueprint")) blueprint(doc.tags[i].name);
        }
    }
    // The graph of this window, with the event of the button
    void blueprint(const std::string& button) {
        const auto file=BP::sources()/("gui_"+name+".grbp");
        std::error_code ec;
        BP::Graph g;
        const bool had=fs::exists(file,ec);
        if (had && !BP::Graph::read(file,g)) { note="The blueprint can not be read"; return; }
        if (!had) { g=BP::Graph::create(); g.nodes.clear(); }
        bool there=false;
        int low=60;
        for (auto& [id,n]:g.nodes) { there|=n.op->id=="ui_pressed" && n.value("interface")==name && n.value("part")==button; low=std::max(low,n.y+160); }
        if (!there) {
            const int id=g.add("ui_pressed",80,low);
            if (!id) { note="There is no such node"; return; }
            g.nodes.at(id).values={{"interface",name},{"part",button}};
            const auto text=g.encode();
            const auto stamp=had?fs::last_write_time(file,ec):fs::file_time_type{};
            fs::create_directories(file.parent_path(),ec);
            if (!publish(file,text.data(),text.size(),had?&stamp:nullptr)) { note="The blueprint can not be written"; return; }
        }
        if (openFile) openFile(file);
    }
    inline static std::function<void(const fs::path&)> openFile;
    void serve(const nlohmann::json& args,nlohmann::json& reply,std::string& error) {
        auto str=[&](const char* key) { return args.contains(key) && args[key].is_string()?args[key].get<std::string>():std::string(); };
        auto find=[&](const std::string& id) { for (int i=0;i<int(doc.tags.size());++i) if (part(i) && (way(i)==id || doc.tags[i].name==id)) return i; return -1; };
        if (const auto id=str("part");!id.empty()) { chosen=find(id); if (chosen<0) { error="There is no such part"; return; } }
        if (const auto k=str("add");!k.empty()) add(k);
        if (const auto to=str("name");!to.empty() && chosen>=0 && !rename(to)) { error=note; return; }
        if (chosen>=0 && args.contains("set") && args["set"].is_object()) for (auto& [key,v]:args["set"].items()) {
            const auto value=native(v.is_string()?v.get<std::string>():v.dump());
            const auto old=doc.text;
            if (key=="text" || key=="texture") doc.write(inside(chosen,key.c_str()),value);
            else if (key.find('.')!=std::string::npos) doc.set(inside(chosen,key.substr(0,key.find('.')).c_str()),key.substr(key.find('.')+1).c_str(),value);
            else doc.set(chosen,key.c_str(),value);
            record(old,0);
        }
        if (args.value("delete",false)) erase();
        if (args.value("blueprint",false) && chosen>=0) blueprint(doc.tags[chosen].name);
        if (args.value("save",false) && !save()) { error=note; return; }
        auto list=nlohmann::json::array();
        for (int i=0;i<int(doc.tags.size());++i) if (part(i)) { const auto b=box(i); list.push_back({{"part",way(i)},{"kind",kind(i)},{"x",b.x},{"y",b.y},{"w",b.w},{"h",b.h}}); }
        reply={{"interface",name},{"own",own},{"unsaved",dirty()},{"parts",std::move(list)}};
    }
};
}
