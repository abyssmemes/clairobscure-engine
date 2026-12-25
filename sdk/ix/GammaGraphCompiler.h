#pragma once
#include "GammaGraph.h"

namespace GammaSDK::BP {
inline const std::string mark="-- Blueprint of Clair Obscure, built from rawdata/blueprints/";

// A graph becomes a Lua script: one function for one step, the text of a node comes from its description.
class Compiler {
    const Graph& g;
    std::string code;
    std::set<int> open;
public:
    static std::string quote(const std::string& s) {
        std::string out="\"";
        for (unsigned char c:s) {
            if (c=='"' || c=='\\') out+='\\',out+=char(c);
            else if (c<32) { char b[8]; sprintf_s(b,"\\%03u",c); out+=b; }
            else out+=char(c);
        }
        return out+'"';
    }
private:
    static std::string number(const std::string& s,bool& ok) {
        char* end=nullptr;
        const double v=strtod(s.c_str(),&end);
        ok=!s.empty() && end && !*end && std::isfinite(v);
        char b[40];
        sprintf_s(b,v<0?"(%.9g)":"%.9g",v);
        return b;
    }
    void fail(int id,const std::string& why) { if (!faults.count(id)) faults[id]=why; }
    static std::string slot(int id,const std::string& name) { return "\""+std::to_string(id)+name+"\""; }
    std::string constant(const Node& n,const Port& p) {
        const auto v=n.value(p.name);
        if (p.type=="number") {
            bool ok;
            const auto out=number(v,ok);
            if (!ok) fail(n.id,p.name+" is not a number");
            return out;
        }
        if (p.type=="flag") return v=="true"?"true":"false";
        if (p.type=="object" || p.type=="place") return "nil";
        if (p.type=="variable") {
            const auto* x=g.variable(v);
            const int i=n.op->pin("value",n.op->run.empty());
            if (!x) fail(n.id,v.empty()?"choose a variable":"there is no variable "+v);
            else if (i>=0 && n.op->pins[i].type!=x->type) fail(n.id,v+" has another type");
        } else if (!p.wired && v.empty() && p.type!="text") fail(n.id,p.name+" is empty");
        return quote(v);
    }
    std::string input(const Node& n,const Port& p) {
        const auto* e=p.wired?g.into(n.id,p.name):nullptr;
        if (!e) return constant(n,p);
        const auto& from=g.nodes.at(e->from);
        const auto& out=from.op->pins[from.op->pin(e->out,true)];
        std::string v;
        if (from.op->is.empty()) v="t.v["+slot(from.id,out.name)+"]";
        else {
            if (!open.insert(from.id).second) { fail(from.id,"the value needs itself"); return "nil"; }
            v="S(c, "+slot(from.id,out.name)+", "+fill(from,from.op->is)+")";
            open.erase(from.id);
        }
        if (v.size()>20000) { fail(n.id,"too much is worked out at once"); return "nil"; }
        if (p.type=="text" && out.type!="text") return out.type=="object"?"B.called("+v+")":"B.text("+v+")";
        if (p.type=="place" && out.type=="object") return "B.where("+v+")";
        return v;
    }
    std::string next(const Node& n,const std::string& out) const {
        const auto* e=g.outOf(n.id,out);
        return e?std::to_string(e->to):"nil";
    }
    std::string shown(const Node& n) const {
        std::string s;
        for (auto& p:n.op->pins) if (p.out && !p.flow()) s+="S(c, "+slot(n.id,p.name)+", t.v["+slot(n.id,p.name)+"]) ";
        return s;
    }
    std::string fill(const Node& n,const std::string& text) {
        std::string out;
        for (size_t i=0;i<text.size();) {
            if (text[i]!='$') { out+=text[i++]; continue; }
            size_t end=++i;
            const bool flow=end<text.size() && text[end]=='>';
            if (flow) ++end;
            while (end<text.size() && (isalnum((unsigned char)text[end]) || text[end]=='_')) ++end;
            const auto word=text.substr(i,end-i);
            i=end;
            if (flow) { out+=shown(n)+"return "+next(n,word); continue; }
            if (word=="node") { out+=std::to_string(n.id); continue; }
            if (word=="next") { out+=next(n,">"); continue; }
            if ((word=="out" || word=="keep" || word=="mine") && i<text.size() && text[i]=='.') {
                end=++i;
                while (end<text.size() && (isalnum((unsigned char)text[end]) || text[end]=='_')) ++end;
                const auto name=text.substr(i,end-i);
                i=end;
                out+=(word=="keep"?"c.n[":"t.v[")+slot(n.id,(word=="out"?"":"~")+name)+"]";
                continue;
            }
            const int pin=n.op->pin(word,false);
            if (pin<0) { fail(n.id,"the node has no "+word); continue; }
            out+=input(n,n.op->pins[pin]);
        }
        return out;
    }
    std::string event(const Node& n) {
        const auto& op=*n.op;
        std::string s="{at = "+std::to_string(n.id)+", on = "+quote(op.when.empty()?op.on:"@when");
        if (op.of) s+=", of = "+std::to_string(op.of);
        if (op.on=="@told") s+=", name = "+quote(n.value("name"));
        if (!op.when.empty()) return s+", test = function(c, t) return "+fill(n,op.when)+" end}";
        if (op.args.empty() && op.take.empty()) return s+"}";
        std::string head,body;
        for (auto& a:op.args) {
            head+=", "+a;
            const int i=op.pin(a,true);
            if (i>=0) body+="t.v["+slot(n.id,a)+"] = S(c, "+slot(n.id,a)+", "+(op.pins[i].type=="object"?"B.id("+a+")":a)+") ";
        }
        return s+", take = function(c, t"+head+") "+fill(n,op.take)+" "+body+"return true end}";
    }
public:
    std::map<int,std::string> faults;
    explicit Compiler(const Graph& graph):g(graph) {}
    std::string build(const std::string& file) {
        code=mark+file+"\nlocal B = gre_bp\nlocal N, G = {}\nlocal function S(c, pin, v) return B.see(G, c, pin, v) end\n";
        std::string events,objects;
        if (g.kind!="world" && g.kind!="person" && g.kind!="beast" && g.name.empty()) fail(0,"write whom the blueprint works for");
        for (auto& [id,n]:g.nodes) {
            const auto& op=*n.op;
            for (auto& p:op.pins) if (p.out && p.type=="object") objects+="["+slot(id,p.name)+"] = true, ";
            if (!op.step()) continue;
            if (op.event()) events+="\t"+event(n)+",\n";
            else if (!g.into(id,op.pins.front().name)) continue;    // nobody comes here, it only lies on the sheet
            std::string body=op.event()?"":fill(n,op.run)+" ";
            if (op.pin(">",true)>=0 && op.run.find("$next")==std::string::npos) body+=shown(n)+"return "+next(n,">")+" ";
            code+="N["+std::to_string(id)+"] = function(c, t, again) "+body+"end --@"+std::to_string(id)+"\n";
        }
        code+="G = {id = "+quote(g.guid)+", name = "+quote(file.substr(0,file.rfind('.')))+", of = {kind = "+quote(g.kind)+", name = "+quote(g.name)+"}, nodes = N,\n\tvars = {";
        for (auto& v:g.vars) {
            bool ok=true;
            // an object and a place have nothing to begin with
            const auto value=v.type=="number"?number(v.value.empty()?"0":v.value,ok):v.type=="flag"?std::string(v.value=="true"?"true":"false"):v.type=="text"?quote(v.value):std::string("nil");
            if (!ok) fail(0,"variable "+v.name+" is not a number");
            code+="["+quote(v.name)+"] = "+value+", ";
        }
        code+="}, objects = {"+objects+"}, events = {\n"+events+"}}\nfunction on_game_start() B.graph(G) end\n";
        return code;
    }
};
inline fs::path sources() { std::error_code ec; return fs::current_path(ec)/"rawdata"/"blueprints"; }
inline fs::path target(const fs::path& source) {
    std::error_code ec;
    return fs::current_path(ec)/"gamedata"/"scripts"/("bp_"+source.stem().string()+".script");
}
// The game reads Windows-1251, the editor writes UTF-8
inline std::string native(const std::string& s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0),0);
    MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),w.data(),int(w.size()));
    std::string out(WideCharToMultiByte(1251,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr),0);
    WideCharToMultiByte(1251,0,w.data(),int(w.size()),out.data(),int(out.size()),nullptr,nullptr);
    return out;
}
inline std::string contents(const fs::path& path) {
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
// Writes the script of a graph when there are no faults in it
inline bool compile(const Graph& g,const fs::path& source,std::map<int,std::string>& faults) {
    Compiler c(g);
    const auto text=native(c.build(source.filename().string()));
    faults=c.faults;
    if (!faults.empty()) return false;
    const auto file=target(source);
    std::error_code ec;
    const bool exists=fs::exists(file,ec);
    fs::file_time_type stamp{};
    if (exists) {
        const auto old=contents(file);
        if (old==text) return true;
        if (old.compare(0,mark.size(),mark)) { faults[0]="there is already another script "+file.filename().string(); return false; }
        stamp=fs::last_write_time(file,ec);
    }
    fs::create_directories(file.parent_path(),ec);
    if (!ec && publish(file,text.data(),text.size(),exists?&stamp:nullptr)) return true;
    faults[0]="cannot write "+file.filename().string();
    return false;
}
// All graphs of the project before the game starts, scripts of deleted graphs go away
inline bool build(unsigned& count) {
    count=0;
    std::error_code ec;
    std::set<fs::path> made;
    bool good=true;
    for (fs::directory_iterator it(sources(),ec),end;!ec && it!=end;it.increment(ec)) {
        if (it->path().extension()!=".grbp") continue;
        Graph g;
        std::map<int,std::string> faults;
        made.insert(target(it->path()));
        if (!Graph::read(it->path(),g)) faults[0]="the file cannot be read";
        else if (compile(g,it->path(),faults)) { ++count; continue; }
        for (auto& [id,why]:faults) Msg("! GRE Blueprint %s, node %d: %s",it->path().filename().string().c_str(),id,why.c_str());
        good=false;
    }
    ec.clear();
    std::vector<fs::path> old;
    for (fs::directory_iterator it(fs::current_path(ec)/"gamedata"/"scripts",ec),end;!ec && it!=end;it.increment(ec)) {
        const auto name=it->path().filename().string();
        if (!name.compare(0,3,"bp_") && !made.count(it->path()) && !contents(it->path()).compare(0,mark.size(),mark)) old.push_back(it->path());
    }
    for (auto& p:old) fs::remove(p,ec);
    return good;
}
// Which node a line of a built script belongs to
inline int nodeAt(const fs::path& script,int line) {
    std::istringstream input(contents(script));
    std::string s;
    while (line-- && std::getline(input,s)) {}
    const auto at=s.rfind("--@");
    return at==std::string::npos?0:atoi(s.c_str()+at+3);
}
}
