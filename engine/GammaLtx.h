#pragma once
#include <algorithm>
#include <string>
#include <functional>
#include <unordered_map>
#include <vector>

// Byte-oriented CoP LTX. The resolver sees only keys below the supplied
// configs root. No file is executed. Publish only a completely parsed tree.
namespace GammaLtx {
using Text=std::string;
inline Text lower(Text s) {
    for(char& c:s)if(c>='A'&&c<='Z')c+='a'-'A';
    return s;
}
inline Text trim(const Text& s) {
    auto first=s.find_first_not_of(" \t\r\n");
    return first==Text::npos?Text():s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
}
inline Text resolve(Text dir,Text path) {
    std::replace(path.begin(),path.end(),'\\','/');
    if(path.empty()||path.front()=='/'||path.find(':')!=Text::npos||
       path.find('\0')!=Text::npos||path.size()>1024)return {};
    size_t pos=0;
    while(pos<path.size()){
        auto end=path.find('/',pos);
        auto part=path.substr(pos,end-pos);
        if(part==".."){
            if(dir.empty())return {};
            dir.resize(dir.find_last_of('/')==Text::npos?0:dir.find_last_of('/'));
        }else if(!part.empty()&&part!="."){
            if(!dir.empty())dir+='/';
            dir+=part;
        }
        if(end==Text::npos)break;
        pos=end+1;
    }
    if(dir.size()>1024||dir.size()<5||lower(dir.substr(dir.size()-4))!=".ltx")return {};
    return dir;
}
struct Section {
    std::vector<Text> order;
    std::unordered_map<Text,Text> values;
    void set(const Text& key,const Text& value) {
        auto entry=values.emplace(key,value);
        if(entry.second)order.push_back(key);
        else entry.first->second=value;
    }
};
struct Settings {
    std::unordered_map<Text,Section> sections;
    std::vector<Text> names,files;
    const Section* find(const Text& section) const {
        auto it=sections.find(lower(section));
        return it==sections.end()?nullptr:&it->second;
    }
    const Text* lookup(const Text& section,const Text& key) const {
        auto* s=find(section);
        if(!s)return nullptr;
        auto it=s->values.find(key);
        return it==s->values.end()?nullptr:&it->second;
    }
};

// A layer is collected before resolving any parents. A later edit to a
// parent must reach all children unless the child supplies its own value.
struct Source { Text path; size_t line=0; };
struct Edit { Text key,value; Source source; };
struct Parent { Text name; Source source; };
struct Definition {
    Source base;
    bool create=false,deleted=false;
    std::vector<Parent> parents,changes;
    std::vector<Edit> fields,overrides;
    unsigned state=0;
    bool defined() const {return create||!base.path.empty();}
    void mergeParents(){
        for(auto& change:changes){
            if(change.name.front()=='!'){
                auto removed=change.name.substr(1);
                parents.erase(std::remove_if(parents.begin(),parents.end(),
                    [&](const Parent& p){return p.name==removed;}),parents.end());
            }else parents.push_back(std::move(change));
        }
        changes.clear();
    }
};
using Origins=std::unordered_map<Text,std::unordered_map<Text,Source>>;
using Expand=std::function<bool(const Text&,std::vector<Text>&)>;
struct Layers {
    bool trace=false,profile=false;
    Expand expand;
    std::unordered_map<Text,Definition> defs;
    std::vector<Text> order;
    Origins origins;
    std::vector<Text> skipped;
};
inline std::vector<Text> list(const Text& text) {
    std::vector<Text> parts;
    bool quoted=false;
    size_t start=0;
    for(size_t i=0;i<=text.size();++i){
        if(i<text.size()&&text[i]=='"')quoted=!quoted;
        if(i!=text.size()&&(quoted||text[i]!=','))continue;
        auto part=trim(text.substr(start,i-start));
        if(!part.empty())parts.push_back(part);
        start=i+1;
    }
    return parts;
}
// Only siblings participate. mod_system_extra_a.ltx belongs to system_extra.ltx
// when present, never to both system.ltx and system_extra.ltx.
inline std::vector<Text> companions(Text entry,const std::vector<Text>& siblings) {
    entry=lower(entry);
    if(entry.size()<=4||entry.substr(entry.size()-4)!=".ltx")return {};
    const Text stem=entry.substr(0,entry.size()-4),prefix="mod_"+stem+"_";
    std::vector<Text> mods;
    std::unordered_map<Text,bool> roots;
    for(auto name:siblings){
        name=lower(name);
        if(name.find_first_of("/\\:")!=Text::npos||name.size()<=4||name.substr(name.size()-4)!=".ltx")continue;
        roots.emplace(name.substr(0,name.size()-4),true);
        if(name.size()>prefix.size()+4&&name.compare(0,prefix.size(),prefix)==0)mods.push_back(name);
    }
    mods.erase(std::remove_if(mods.begin(),mods.end(),[&](const Text& mod){
        for(auto i=mod.find('_',prefix.size());i!=Text::npos;i=mod.find('_',i+1))
            if(roots.count(mod.substr(4,i-4)))return true;
        return false;
    }),mods.end());
    std::sort(mods.begin(),mods.end());
    mods.erase(std::unique(mods.begin(),mods.end()),mods.end());
    return mods;
}

template<class Reader> struct Parser {
    Reader& read;
    Settings result;
    Text error;
    std::vector<Text> stack;
    size_t total=0, assigns=0, expanded=0;
    bool fail(const Text& reason,const Text& file,size_t line) {
        error=file+"("+std::to_string(line)+") "+reason;
        return false;
    }
    bool put(Section& target,const Text& key,const Text& value) {
        expanded+=key.size()+value.size();
        // A full GAMMA system.ltx exceeds 1.5M inherited assignments.
        // Keep the original limits for plain files and authored edits.
        const bool profile=layers&&layers->profile;
        if(expanded>(profile?256u:128u)*1024*1024||++assigns>(profile?4000000u:1500000u))return false;
        target.set(key,value);
        return true;
    }
    Layers* layers=nullptr;
    bool evaluate(const Text& name,unsigned depth) {
        auto& def=layers->defs.at(name);
        if(def.state==2)return true;
        if(def.state==1||depth>96)
            return fail("cyclic or deep inheritance "+name,def.base.path,def.base.line);
        def.state=1;
        auto& section=result.sections[name];
        auto* sources=layers->trace?&layers->origins[name]:nullptr;
        for(const auto& ref:def.parents){
            const auto& parent=ref.name;
            if(!evaluate(parent,depth+1))return false;
            auto& src=result.sections.at(parent);
            for(const auto& key:src.order){
                if(!put(section,key,src.values.at(key)))return fail("inheritance limit",def.base.path,def.base.line);
                if(sources)(*sources)[key]=layers->origins.at(parent).at(key);
            }
        }
        std::vector<const Edit*> lists;
        std::unordered_map<Text,const Edit*> local;
        std::vector<Text> keys;
        for(auto* edits:{&def.fields,&def.overrides})for(auto& edit:*edits){
            const auto op=edit.key.front();
            if(op=='>'||op=='<'){lists.push_back(&edit);continue;}
            auto key=op=='!'?trim(edit.key.substr(1)):edit.key;
            if(!local.count(key))keys.push_back(key);
            local[key]=&edit;
        }
        // Removing a local value exposes the inherited value, if any.
        for(auto& key:keys){
            const auto& edit=*local.at(key);
            if(edit.key.front()=='!')continue;
            if(!put(section,key,edit.value))return fail("item limit",edit.source.path,edit.source.line);
            if(sources)(*sources)[key]=edit.source;
        }
        for(auto* edit:lists){
            auto key=trim(edit->key.substr(1));
            auto it=section.values.find(key);
            if(it==section.values.end()||it->second.empty())continue;
            auto items=list(it->second);
            for(auto& value:list(edit->value)){
                if(edit->key.front()=='>')items.push_back(value);
                else items.erase(std::remove(items.begin(),items.end(),value),items.end());
            }
            Text joined;
            for(auto& item:items){if(!joined.empty())joined+=',';joined+=item;}
            if(!put(section,key,joined))return fail("list limit",edit->source.path,edit->source.line);
            if(sources)(*sources)[key]=edit->source;
        }
        def.state=2;
        return true;
    }
    bool parse(const Text& path) {
        auto name=lower(path);
        if(path.empty()||stack.size()>=48||result.files.size()>=4096||
           std::find(stack.begin(),stack.end(),name)!=stack.end())
            return fail("invalid or recursive include",path,0);
        Text raw;
        if(!read(path,raw))return fail("cannot read",path,0);
        total+=raw.size();
        if(total>(64u<<20)||raw.find('\0')!=Text::npos)return fail("invalid file",path,0);
        stack.push_back(name);
        result.files.push_back(path);
        auto slash=path.find_last_of('/');
        const auto dir=slash==Text::npos?Text():path.substr(0,slash);
        Text current,logical;
        bool overrideSection=false;
        bool quoted=false;
        size_t line=0,pos=raw.compare(0,3,"\xef\xbb\xbf")==0?3:0;
        while(pos<raw.size()){
            ++line;
            auto end=raw.find_first_of("\r\n",pos);
            if(end==Text::npos)end=raw.size();
            if(end-pos+logical.size()>65536)return fail("line too long",path,line);
            for(size_t i=pos;i<end;++i){
                char c=raw[i];
                if(c=='"')quoted=!quoted;
                if(!quoted&&(c==';'||(c=='/'&&i+1<end&&raw[i+1]=='/')))break;
                logical+=c;
            }
            pos=end;
            if(pos<raw.size()&&raw[pos]=='\r')++pos;
            if(pos<raw.size()&&raw[pos]=='\n')++pos;
            if(quoted){logical+="\r\n";continue;}
            auto text=trim(logical);
            logical.clear();
            if(text.empty())continue;
            if(text.compare(0,8,"#include")==0){
                auto file=trim(text.substr(8));
                if(file.size()>=2 && file.front()=='(' && file.back()==')')
                    file=trim(file.substr(1,file.size()-2));
                if(file.size()<3||file.front()!='"'||file.back()!='"')return fail("bad include",path,line);
                auto key=resolve(dir,file.substr(1,file.size()-2));
                if(key.empty())return fail("bad include path",path,line);
                if(layers&&key.find_first_of("*?")!=Text::npos){
                    std::vector<Text> matches;
                    if(!layers->expand||!layers->expand(key,matches))return fail("invalid mask "+key,path,line);
                    std::sort(matches.begin(),matches.end());
                    for(auto& match:matches)if(!parse(resolve("",match)))return false;
                }else if(!parse(key))return false;
                continue;
            }
            if(layers&&(text.front()=='['||text.compare(0,2,"![")==0||
               text.compare(0,2,"@[")==0||text.compare(0,3,"!![")==0)){
                auto start=text.find('['),close=text.find(']');
                if(close==Text::npos)return fail("bad section",path,line);
                current=lower(trim(text.substr(start+1,close-start-1)));
                if(current.empty()||current.size()>512||layers->defs.size()>=100000)
                    return fail("invalid section",path,line);
                auto found=layers->defs.emplace(current,Definition{});
                auto& def=found.first->second;
                if(found.second)layers->order.push_back(current);
                if(start==2){def.deleted=true;current.clear();continue;}
                overrideSection=start==1;
                if(!overrideSection){
                    if(!def.base.path.empty())
                        return fail("duplicate "+current+" first in "+def.base.path+"("+std::to_string(def.base.line)+")",path,line);
                    def.base={path,line};
                }else if(text.front()=='@')def.create=true;
                auto parents=trim(text.substr(close+1));
                if(!parents.empty()&&parents.front()==':'){
                    auto& dest=overrideSection?def.changes:def.parents;
                    for(auto& item:list(parents.substr(1)))dest.push_back({lower(item),{path,line}});
                }
                continue;
            }
            if(text.front()=='['){
                auto close=text.find(']');
                if(close==Text::npos||close<2)return fail("bad section",path,line);
                current=lower(trim(text.substr(1,close-1)));
                if(current.empty()||current.size()>512||result.names.size()>=100000||result.find(current))
                    return fail("invalid or repeated section "+current,path,line);
                result.names.push_back(current);
                auto& section=result.sections[current];
                auto parents=trim(text.substr(close+1));
                if(!parents.empty()&&parents.front()==':'){
                    for(size_t i=1;i<parents.size();){
                        auto sep=parents.find(',',i);
                        auto base=trim(parents.substr(i,sep-i));
                        auto* src=result.find(base);
                        if(!src||src==&section)return fail("missing parent "+base,path,line);
                        for(const auto& k:src->order)if(!put(section,k,src->values.at(k)))return fail("inheritance limit",path,line);
                        if(sep==Text::npos)break;
                        i=sep+1;
                    }
                }
                continue;
            }
            if(current.empty())continue;
            auto sep=text.find('=');
            Text key=trim(text.substr(0,sep)),value;
            if(key.empty())continue;
            if(sep!=Text::npos){
                bool literal=false;
                for(size_t i=sep+1;i<text.size();++i){
                    char c=text[i];
                    if(c=='"')literal=!literal;
                    if(literal||(c!=' '&&c!='\t'&&c!='\r'&&c!='\n'))value+=c;
                }
            }
            if(layers){
                if(++assigns>1500000)return fail("edit limit",path,line);
                auto& def=layers->defs.at(current);
                (overrideSection?def.overrides:def.fields).push_back({key,value,{path,line}});
                continue;
            }
            if(!put(result.sections[current],key,value))return fail("item limit",path,line);
        }
        stack.pop_back();
        return !quoted||fail("unterminated string",path,line);
    }
};
enum class Inheritance { Strict, GammaProfile };
// The caller supplies sorted, mounted sibling patches. No partial output
// (including provenance) escapes a failed parse or failed inheritance graph.
template<class Reader> bool loadLayers(Settings& settings,const Text& entry,const std::vector<Text>& patches,
                                      Reader reader,Text& error,Origins* origins=nullptr,std::vector<Text>* skipped=nullptr,
                                      Expand expand={},std::function<void(const Source&,const Text&)> reportMissing={},
                                      Inheritance policy=Inheritance::Strict) {
    if(policy==Inheritance::GammaProfile&&!reportMissing){
        error="profile requires diagnostics";
        return false;
    }
    Layers layers;
    layers.trace=origins!=nullptr;
    layers.profile=policy==Inheritance::GammaProfile;
    layers.expand=std::move(expand);
    Parser<Reader> parser{reader};
    parser.layers=&layers;
    if(!parser.parse(resolve("",entry))){error=parser.error;return false;}
    for(auto& patch:patches)if(!parser.parse(resolve("",patch))){error=parser.error;return false;}
    // Resolve edits first. A later patch can remove a missing dependency.
    // Authoring tools collect all unresolved edges, runtime stops on the first.
    bool valid=true;
    std::vector<Text> pending;
    pending.reserve(layers.order.size());
    for(const auto& name:layers.order)
        if(layers.defs.at(name).defined())pending.push_back(name);
    for(size_t i=0;i<pending.size();++i){
        const Text name=pending[i];
        auto& def=layers.defs.at(name);
        def.mergeParents();
        // A referenced override may itself inherit from an override. Only
        // promote reachable sections, keeping unrelated optional mods inert.
        auto& parents=def.parents;
        parents.erase(std::remove_if(parents.begin(),parents.end(),[&](const Parent& ref){
            const auto it=layers.defs.find(ref.name);
            if(it!=layers.defs.end()&&it->second.defined())return false;
            if(policy==Inheritance::GammaProfile){
                const bool available=it!=layers.defs.end()&&!it->second.deleted;
                reportMissing(ref.source,Text(available?"override parent ":"missing parent ")+ref.name+" for "+name);
                if(available){
                    it->second.create=true;
                    pending.push_back(ref.name);
                }
                // No data to inherit. Do not invent a queryable section.
                return !available;
            }
            parser.fail("missing parent "+ref.name+" for "+name,ref.source.path,ref.source.line);
            if(valid)error=parser.error;
            valid=false;
            if(reportMissing)reportMissing(ref.source,parser.error);
            return false;
        }),parents.end());
        if(!valid&&!reportMissing)return false;
    }
    if(!valid)return false;
    for(auto& name:layers.order){
        auto& def=layers.defs.at(name);
        if(!def.defined()){
            if(!def.deleted)layers.skipped.push_back(name);
            continue;
        }
        if(!parser.evaluate(name,0)){error=parser.error;return false;}
        if(!def.deleted)parser.result.names.push_back(name);
    }
    for(auto& name:layers.order)if(layers.defs.at(name).deleted){
        parser.result.sections.erase(name);
        layers.origins.erase(name);
    }
    settings=std::move(parser.result);
    if(origins)*origins=std::move(layers.origins);
    if(skipped)*skipped=std::move(layers.skipped);
    error.clear();
    return true;
}
template<class Reader> bool load(Settings& settings,const Text& entry,Reader reader,Text& error) {
    Parser<Reader> parser{reader};
    if(!parser.parse(resolve("",entry))||parser.result.names.empty()){
        error=parser.error.empty()?"no sections":parser.error;
        return false;
    }
    settings=std::move(parser.result);
    error.clear();
    return true;
}
}
