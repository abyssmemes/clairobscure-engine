#pragma once
// Mods of the profile and what ties them together, as the dependency list of a Unity package and the Reference Viewer of
// Unreal: whom a mod needs, who needs it, whose files it covers. Not only plain names count but also those that scripts
// put together ("wpn_" .. kind), take from a table by a name (_G["dialogs"]) or read from settings. A mod that is not in
// the profile is opened from a folder or an archive, and what is chosen there comes into the project with all it needs.
#include "GammaFactions.h"
#include <atomic>
#include <mutex>
#include <shlobj.h>
#include <thread>
#include <unordered_set>

namespace GammaSDK {
class Mods {
    using Json=nlohmann::json;
    struct File { std::string name; u64 size=0; bool on=false; };
    struct Tie { int count=0; std::set<std::string> how; std::vector<std::string> examples; };
    struct Mod {
        std::string name;
        fs::path root;
        bool foreign=false;
        u64 size=0;
        std::vector<File> files;
        std::map<int,Tie> needs;
        std::map<int,int> covers,covered;
        std::vector<std::string> lost; // names that lead nowhere
    };
    std::vector<Mod> all; // the order of loading, later ones win
    std::unordered_set<std::string> base,baseSections; // of the archives of the game itself
    std::unordered_map<std::string,int> winner,scripts,sections; // name without the ending, script and section: whose
    std::vector<std::string> sorted; // names of winners in order, for the beginnings
    std::vector<std::string> waiting; // settings of the archives, read by pieces in the main thread
    std::thread worker;
    std::mutex guard;
    std::atomic<int> state{0}; // 0 nothing, 1 the archives, 2 the thread, 3 ready
    std::atomic<int> part{0};
    std::atomic<bool> stop{false};
    std::string adding,note;
    std::atomic<HANDLE> unpacking{nullptr};
    fs::path unpackedTo;
    int chosen=-1;
    char search[96]{},within[96]{};
    bool front=false;

    static std::string low(std::string s) { for (char& c:s) { if (c>='A' && c<='Z') c+=32; if (c=='/') c='\\'; } return s; }
    static std::string stem(const std::string& s) { const auto dot=s.rfind('.'),cut=s.rfind('\\'); return dot==std::string::npos || (cut!=std::string::npos && dot<cut)?s:s.substr(0,dot); }
    static bool ends(const std::string& s,const char* e) { const auto n=strlen(e); return s.size()>=n && !s.compare(s.size()-n,n,e); }
    static bool starts(const std::string& s,const char* e) { return !s.compare(0,strlen(e),e); }
    static std::string text(const fs::path& p) { const auto s=p.u8string(); return std::string(reinterpret_cast<const char*>(s.c_str()),s.size()); }
    static std::string megabytes(u64 n) { char b[32]; snprintf(b,sizeof(b),n<10<<20?"%.1f MB":"%.0f MB",n/1048576.0); return b; }

    static void walk(Mod& m) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(m.root,fs::directory_options::skip_permission_denied,ec),end;!ec && it!=end;it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            File f;
            try { f.name=low(it->path().lexically_relative(m.root).string()); } catch (...) { continue; } // letters of another language
            f.size=it->file_size(ec);
            m.size+=f.size;
            m.files.push_back(std::move(f));
        }
        std::sort(m.files.begin(),m.files.end(),[](auto& a,auto& b) { return a.name<b.name; });
    }
    static void eachSection(const std::string& s,const std::function<void(const std::string& name,const std::string& parents,bool patch)>& f) {
        for (size_t p=0;p<s.size();) {
            auto e=s.find('\n',p);
            if (e==std::string::npos) e=s.size();
            size_t a=p;
            while (a<e && (s[a]==' ' || s[a]=='\t')) ++a;
            const bool patch=a<e && (s[a]=='!' || s[a]=='@');
            while (a<e && (s[a]=='!' || s[a]=='@')) ++a;
            if (a<e && s[a]=='[') if (const auto b=s.find(']',a);b<e) {
                auto rest=s.substr(b+1,e-b-1);
                rest=rest.substr(0,rest.find(';'));
                const auto c=rest.find(':');
                f(low(s.substr(a+1,b-a-1)),c==std::string::npos?"":low(rest.substr(c+1)),patch);
            }
            p=e+1;
        }
    }
    // What a file names. found(target, how): the target is a name in the way of the index
    struct Index {
        const std::unordered_map<std::string,int>&names,&scripts,&sections;
        const std::vector<std::string>& sorted;
    };
    static void read(const std::string& name,const std::string& s,const Index& in,const std::function<void(const std::string& target,int whose,const char* how)>& found) {
        const bool lua=ends(name,".script"),ltx=ends(name,".ltx"),words=lua || ltx || ends(name,".xml") || ends(name,".s") || ends(name,".seq");
        std::unordered_set<std::string> seen;
        auto file=[&](std::string t,bool built) {
            if (const auto at=t.find("gamedata\\");at!=std::string::npos) t.erase(0,at+9);
            while (!t.empty() && (t[0]=='\\' || t[0]=='.' || t[0]==' ')) t.erase(0,1);
            if (t.size()<4 || !seen.insert((built?"*":"")+t).second) return;
            static const char* folders[]={"","textures\\","meshes\\","sounds\\","anims\\","configs\\","scripts\\"};
            if (built) {
                if (t.find('\\')==std::string::npos && t.size()<6) return;
                for (auto* h:folders) { int n=0; for (auto it=std::lower_bound(in.sorted.begin(),in.sorted.end(),h+t);it!=in.sorted.end() && starts(*it,(h+t).c_str()) && ++n<400;++it) found(*it,in.names.at(*it),"a name put together"); }
                return;
            }
            const auto cut=t.find('\\');
            const auto dot=t.rfind('.');
            const bool known=dot!=std::string::npos && t.size()-dot>=2 && t.size()-dot<=7;
            if (cut==std::string::npos && !known) return;
            const auto bare=known?stem(t):t;
            for (auto* h:folders) {
                auto one=in.names.find(h+bare);
                if (one==in.names.end() && known) one=in.names.find(h+t);
                if (one==in.names.end()) continue;
                found(one->first,one->second,"a file");
                // companions that the engine finds by itself
                for (auto it=std::upper_bound(in.sorted.begin(),in.sorted.end(),one->first);it!=in.sorted.end() && starts(*it,one->first.c_str());++it) {
                    const auto rest=it->substr(one->first.size());
                    if (rest=="_bump" || rest=="_bump#" || rest=="#" || rest=="_mask" || starts(rest,"_bump")) found(*it,in.names.at(*it),"a file");
                }
            }
        };
        auto section=[&](const std::string& t,const char* how) { if (t.size()<3 || !seen.insert("["+t).second) return; if (const auto it=in.sections.find(t);it!=in.sections.end()) found("["+t+"]",it->second,how); };
        auto script=[&](const std::string& t,const char* how) { if (!seen.insert("("+t).second) return; if (const auto it=in.scripts.find(t);it!=in.scripts.end()) found("scripts\\"+t,it->second,how); };
        if (!words) { // names inside of a model or a list
            std::string t;
            for (size_t i=0;i<=s.size();++i) {
                const char c=i<s.size()?s[i]:0;
                if (u8(c)>32 && u8(c)<127 && c!=',') { t+=c; continue; }
                if (t.size()>5 && t.find('\\')!=std::string::npos) file(low(t),false);
                t.clear();
            }
            return;
        }
        if (ltx) eachSection(s,[&](const std::string&,const std::string& parents,bool) { std::istringstream in_(parents); for (std::string one;std::getline(in_,one,',');) { one.erase(0,one.find_first_not_of(" \t\r")); one.erase(one.find_last_not_of(" \t\r")+1); section(one,"a parent section"); } });
        std::istringstream lines(s);
        for (std::string line;std::getline(lines,line);) {
            if (!line.empty() && line.back()=='\r') line.pop_back();
            if (lua) {
                for (size_t i=0;i<line.size();) {
                    const char c=line[i];
                    if (c=='-' && i+1<line.size() && line[i+1]=='-') break;
                    if (c=='"' || c=='\'') {
                        std::string t;
                        size_t k=i+1;
                        for (;k<line.size() && line[k]!=c;++k) { if (line[k]=='\\' && k+1<line.size()) { ++k; t+=line[k]=='\\'?'\\':' '; continue; } t+=line[k]; }
                        auto after=line.find_first_not_of(" \t",std::min(k+1,line.size()));
                        const bool goes=after!=std::string::npos && !line.compare(after,2,"..") && line.compare(after,3,"...");
                        t=low(t);
                        if (goes) file(t,true);
                        else { file(t,false); section(t,"a section by its name"); if (i>3 && line.compare(i-3,3,"_G[")==0) script(t,"a script by its name"); }
                        i=k+1;
                        continue;
                    }
                    if (isalpha(u8(c)) || c=='_') {
                        size_t k=i;
                        while (k<line.size() && (isalnum(u8(line[k])) || line[k]=='_')) ++k;
                        const bool inner=i && (line[i-1]=='.' || line[i-1]==':');
                        if (!inner && k<line.size() && line[k]=='.' && k+1<line.size() && line[k+1]!='.') script(low(line.substr(i,k-i)),"a call");
                        i=k;
                        continue;
                    }
                    ++i;
                }
                continue;
            }
            if (ltx) line=line.substr(0,line.find(';'));
            std::string t;
            auto done=[&] { if (t.size()>3) { const auto w=low(t); file(w,false); if (ltx) section(w,"a section"); if (const auto dot=w.find('.');ltx && dot!=std::string::npos && dot>2) script(w.substr(0,dot),"a call"); } t.clear(); };
            size_t from=0;
            if (ltx) { const auto eq=line.find('='); if (!line.empty() && line.find('[')!=std::string::npos && eq==std::string::npos) continue; from=eq==std::string::npos?0:eq+1; }
            for (size_t i=from;i<line.size();++i) { const char c=line[i]; if (isalnum(u8(c)) || strchr("_-\\/.#$~+@",c)) t+=c; else done(); }
            done();
        }
    }
    static bool speaks(const std::string& s) { for (auto* e:{".ltx",".xml",".script",".ogf",".thm",".seq",".s"}) if (ends(s,e)) return true; return false; }

    // Of a model only the parts with names are read, not its points: they are gigabytes in the whole profile
    static void names(FILE* f,long from,long end,int depth,std::string& out) {
        for (long at=from;at+8<=end;) {
            u32 head[2];
            if (fseek(f,at,SEEK_SET) || fread(head,4,2,f)!=2) return;
            const u32 id=head[0]&0x7fffffff;
            const long size=long(head[1]),in=at+8;
            if (size<0 || in+size>end) return;
            if (id==9 && depth<3) for (long c=in;c+8<=in+size;) { u32 h[2]; if (fseek(f,c,SEEK_SET) || fread(h,4,2,f)!=2 || h[1]>u32(end)) return; names(f,c+8,std::min(in+size,c+8+long(h[1])),depth+1,out); c+=8+long(h[1]); }
            else if ((id==2 || id==17 || id==19 || id==24 || id==23) && size<1<<18) { std::string s(size_t(size),0); if (fread(s.data(),1,size_t(size),f)!=size_t(size)) return; out+=s; out+='\0'; }
            at=in+size;
        }
    }
    static std::string body(const Mod& m,const std::string& name) {
        const auto path=m.root/fs::path(name);
        if (!ends(name,".ogf")) return BP::contents(path);
        std::string out;
        FILE* f=nullptr;
        if (_wfopen_s(&f,path.c_str(),L"rb") || !f) return out;
        fseek(f,0,SEEK_END);
        const long end=ftell(f);
        names(f,0,end,0,out);
        fclose(f);
        return out;
    }
    static std::map<std::string,std::string> layers() {
        std::map<std::string,std::string> out; // by the number, with zeros before
        std::istringstream in(BP::contents(fs::current_path()/"gre.mounts.ltx"));
        for (std::string line;std::getline(in,line);) {
            int n=0;
            if (sscanf_s(line.c_str(),"$gre_layer_%d$",&n)!=1) continue;
            const auto a=line.find('|'),b=a==std::string::npos?a:line.find('|',a+1),c=b==std::string::npos?b:line.find('|',b+1);
            if (c==std::string::npos) continue;
            auto path=line.substr(b+1,c-b-1);
            while (!path.empty() && (path.back()=='\\' || path.back()==' ')) path.pop_back();
            char key[16]; snprintf(key,sizeof(key),"%06d",n);
            out[key]=path;
        }
        return out;
    }
    void begin() {
        if (state) return;
        state=1; part=0;
        string_path root;
        FS.update_path(root,"$game_data$","");
        FS_FileSet set;
        FS.file_list(set,root,FS_ListFiles);
        for (auto& f:set) {
            const auto* one=FS.exist((std::string(root)+f.name.c_str()).c_str());
            if (!one || one->vfs==0xffffffff) continue;
            auto name=low(f.name.c_str());
            if (starts(name,"configs\\") && ends(name,".ltx")) waiting.push_back(name);
            base.insert(std::move(name));
        }
    }
    void pump() {
        if (state==1) {
            const auto t=GetTickCount64();
            string_path root;
            FS.update_path(root,"$game_data$","");
            while (!waiting.empty() && GetTickCount64()-t<12) {
                if (auto* r=FS.r_open((root+waiting.back()).c_str())) {
                    eachSection(std::string(static_cast<const char*>(r->pointer()),size_t(r->length())),[&](const std::string& n,const std::string&,bool) { baseSections.insert(n); });
                    FS.r_close(r);
                }
                waiting.pop_back();
            }
            if (!waiting.empty()) return;
            state=2;
            worker=std::thread([this,list=layers()] { scan(list); });
        }
        if (state==3 && worker.joinable()) worker.join();
        if (const HANDLE p=unpacking.load();p && WaitForSingleObject(p,0)==WAIT_OBJECT_0) {
            CloseHandle(p);
            unpacking=nullptr;
            if (!attach(unpackedTo,unpackedTo.filename())) note="There is no gamedata in this archive";
        }
    }
    void scan(const std::map<std::string,std::string>& list) {
        std::vector<Mod> mods;
        for (auto& [key,path]:list) {
            Mod m;
            m.root=path;
            m.name=text(m.root.parent_path().filename());
            walk(m);
            if (!m.files.empty()) mods.push_back(std::move(m));
            if (stop) return;
            part=std::min(30,int(mods.size()*30/std::max<size_t>(1,list.size())));
        }
        std::unordered_map<std::string,int> last; // full names
        for (int i=0;i<int(mods.size());++i) for (auto& f:mods[i].files) {
            if (const auto it=last.find(f.name);it!=last.end()) { ++mods[i].covers[it->second]; ++mods[it->second].covered[i]; }
            last[f.name]=i;
        }
        std::unordered_map<std::string,int> names,calls,parts;
        std::vector<std::string> order;
        std::unordered_set<std::string> stems;
        for (auto& b:base) stems.insert(stem(b));
        for (auto& [name,whose]:last) {
            if (stems.count(stem(name))) continue; // the game has it anyway, a mod only changes it
            names.emplace(stem(name),whose);
            if (starts(name,"scripts\\") && ends(name,".script")) calls.emplace(stem(name).substr(8),whose);
        }
        for (auto& [n,w]:names) order.push_back(n);
        std::sort(order.begin(),order.end());
        auto contents=[&](const Mod& m,const std::string& name) { return body(m,name); };
        for (int i=0;i<int(mods.size()) && !stop;++i) for (auto& f:mods[i].files) if (last[f.name]==i && starts(f.name,"configs\\") && ends(f.name,".ltx") && !base.count(f.name))
            eachSection(contents(mods[i],f.name),[&](const std::string& n,const std::string&,bool patch) { if (!patch && !baseSections.count(n)) parts.emplace(n,i); });
        part=45;
        const Index index{names,calls,parts,order};
        std::atomic<int> next{0};
        std::vector<std::thread> crew;
        std::mutex lock;
        for (unsigned k=0;k<std::clamp(std::thread::hardware_concurrency()/2,1u,6u);++k) crew.emplace_back([&] {
            for (int i;(i=next++)<int(mods.size()) && !stop;) {
                auto& m=mods[i];
                for (auto& f:m.files) {
                    if (stop || last[f.name]!=i || !speaks(f.name) || f.size>256u<<20) continue;
                    read(f.name,contents(m,f.name),index,[&](const std::string& target,int whose,const char* how) {
                        if (whose==i) return;
                        auto& t=m.needs[whose];
                        ++t.count;
                        t.how.insert(how);
                        if (t.examples.size()<8) t.examples.push_back(f.name+"  →  "+target);
                    });
                }
                part=45+int(next)*55/int(mods.size());
            }
        });
        for (auto& t:crew) t.join();
        if (stop) return;
        std::lock_guard<std::mutex> g(guard);
        all=std::move(mods);
        winner=std::move(names); scripts=std::move(calls); sections=std::move(parts); sorted=std::move(order);
        part=100;
        state=3;
    }

    // Folders called gamedata in it are mods of their own: archives often carry several variants
    bool attach(const fs::path& from,const fs::path& name) {
        std::vector<fs::path> roots;
        std::error_code ec;
        if (!_stricmp(from.filename().string().c_str(),"gamedata")) roots.push_back(from);
        else {
            if (fs::is_directory(from/"gamedata",ec)) roots.push_back(from/"gamedata");
            for (fs::recursive_directory_iterator it(from,ec),end;!ec && it!=end;it.increment(ec)) {
                if (it.depth()>4) it.disable_recursion_pending();
                if (it->is_directory(ec) && !_stricmp(it->path().filename().string().c_str(),"gamedata")) { if (roots.empty() || roots[0]!=it->path()) roots.push_back(it->path()); it.disable_recursion_pending(); }
            }
        }
        for (auto& r:roots) {
            Mod m;
            m.root=r;
            m.foreign=true;
            const auto inner=r.parent_path()==from || r==from?fs::path():r.parent_path().lexically_relative(from);
            m.name=text(name)+(inner.empty()?"":", "+text(inner));
            walk(m);
            all.push_back(std::move(m));
            chosen=int(all.size())-1;
        }
        return !roots.empty();
    }
    // {file of the mod: true} for the chosen ones and everything of this mod that they name
    std::set<std::string> closure(const Mod& m,const std::vector<std::string>& wanted,std::vector<std::string>* why=nullptr) const {
        std::unordered_map<std::string,int> names,calls,parts;
        std::unordered_map<std::string,std::vector<std::string>> full;
        std::unordered_map<std::string,std::string> whereSection;
        for (auto& f:m.files) {
            names[stem(f.name)]=1;
            full[stem(f.name)].push_back(f.name);
            if (starts(f.name,"scripts\\") && ends(f.name,".script")) calls[stem(f.name).substr(8)]=1;
            if (starts(f.name,"configs\\") && ends(f.name,".ltx")) eachSection(BP::contents(m.root/f.name),[&](const std::string& n,const std::string&,bool patch) { if (!patch && parts.emplace(n,1).second) whereSection[n]=f.name; });
        }
        std::vector<std::string> order;
        for (auto& [n,w]:names) order.push_back(n);
        std::sort(order.begin(),order.end());
        const Index index{names,calls,parts,order};
        std::set<std::string> out;
        std::vector<std::string> wave;
        auto take=[&](const std::string& f) { if (out.insert(f).second) wave.push_back(f); };
        for (auto& f:wanted) for (auto& one:full[stem(f)]) take(one);
        while (!wave.empty()) {
            const auto f=wave.back();
            wave.pop_back();
            if (!speaks(f)) continue;
            read(f,body(m,f),index,[&](const std::string& target,int,const char*) {
                if (target[0]=='[') take(whereSection[target.substr(1,target.size()-2)]);
                else for (auto& one:full[target]) take(one);
            });
        }
        return out;
    }
    // Files go into gamedata of the project. What the author already has there stays, unless told otherwise
    int bring(Mod& m,const std::vector<std::string>& wanted,bool with,bool replace,int& stays) {
        const auto list=with?closure(m,wanted):std::set<std::string>(wanted.begin(),wanted.end());
        const auto root=fs::current_path()/"gamedata";
        int done=0;
        stays=0;
        for (auto& f:list) {
            std::error_code ec;
            const auto to=root/f;
            if (!replace && fs::exists(to,ec)) { ++stays; continue; }
            fs::create_directories(to.parent_path(),ec);
            if (fs::copy_file(m.root/f,to,fs::copy_options::overwrite_existing,ec)) ++done;
        }
        if (done) { FS.rescan_path((root.string()+"\\").c_str(),true); Catalog::get().renew(); }
        note=std::to_string(done)+" files are in the project"+(stays?", "+std::to_string(stays)+" were there already":"");
        return done;
    }
    void add(const fs::path& what) {
        std::error_code ec;
        note.clear();
        if (fs::is_directory(what,ec)) { if (!attach(what,what.filename())) note="There is no gamedata in this folder"; return; }
        if (unpacking) { note="Another archive is still being unpacked"; return; }
        if (!fs::is_regular_file(what,ec)) { note="There is no such file"; return; }
        unpackedTo=fs::current_path()/"cache"/"mods"/what.stem();
        fs::create_directories(unpackedTo,ec);
        wchar_t system[MAX_PATH]{};
        GetSystemDirectoryW(system,MAX_PATH);
        const auto tar=fs::path(system)/"tar.exe"; // of Windows itself, knows zip, 7z and rar
        auto line=L"\""+tar.wstring()+L"\" -xf \""+what.wstring()+L"\" -C \""+unpackedTo.wstring()+L"\"";
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(tar.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)) { note="The archive can not be opened"; return; }
        CloseHandle(pi.hThread);
        unpacking=pi.hProcess;
    }
    int byName(const std::string& s) const { for (int i=int(all.size());i--;) if (!_stricmp(all[i].name.c_str(),s.c_str())) return i; return -1; }

    void ties(const char* id,const std::map<int,Tie>& list,const char* empty) {
        if (list.empty()) { ImGui::TextDisabled("%s",empty); return; }
        std::vector<std::pair<int,const Tie*>> order;
        for (auto& [i,t]:list) order.push_back({i,&t});
        std::sort(order.begin(),order.end(),[](auto& a,auto& b) { return a.second->count>b.second->count; });
        ImGui::PushID(id);
        for (auto& [i,t]:order) {
            std::string how;
            for (auto& h:t->how) how+=(how.empty()?"":", ")+h;
            const bool open=ImGui::TreeNodeEx((void*)(intptr_t)i,ImGuiTreeNodeFlags_SpanAvailWidth,"%s",all[i].name.c_str());
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) chosen=i;
            ImGui::SameLine();
            ImGui::TextDisabled("%d, %s",t->count,how.c_str());
            if (open) { for (auto& e:t->examples) ImGui::TextUnformatted(e.c_str()); ImGui::TreePop(); }
        }
        ImGui::PopID();
    }
    void layered(const std::map<int,int>& list,const char* empty) {
        if (list.empty()) ImGui::TextDisabled("%s",empty);
        for (auto& [i,n]:list) { if (ImGui::Selectable((all[i].name+"##"+std::to_string(i)).c_str())) chosen=i; ImGui::SameLine(); ImGui::TextDisabled("%d files",n); }
    }
    bool with=true,replace=false;
    void content(Mod& m) {
        ImGui::SetNextItemWidth(220);
        ImGui::InputTextWithHint("##within","find a file",within,sizeof(within));
        ImGui::SameLine(); ImGui::Checkbox("with all they need",&with);
        ImGui::SameLine(); ImGui::Checkbox("replace mine",&replace);
        std::vector<int> shown;
        const auto w=low(within);
        size_t on=0;
        for (int i=0;i<int(m.files.size());++i) { on+=m.files[i].on; if (w.empty() || m.files[i].name.find(w)!=std::string::npos) shown.push_back(i); }
        if (ImGui::Button("Choose all shown")) for (int i:shown) m.files[i].on=true;
        ImGui::SameLine();
        if (ImGui::Button("None")) for (auto& f:m.files) f.on=false;
        ImGui::SameLine();
        ImGui::BeginDisabled(!on);
        if (ImGui::Button(("Bring "+std::to_string(on)+" into the project").c_str())) {
            std::vector<std::string> wanted;
            for (auto& f:m.files) if (f.on) wanted.push_back(f.name);
            int stays=0;
            bring(m,wanted,with,replace,stays);
        }
        ImGui::EndDisabled();
        if (ImGui::BeginChild("##files")) {
            ImGuiListClipper clip;
            clip.Begin(int(shown.size()));
            while (clip.Step()) for (int i=clip.DisplayStart;i<clip.DisplayEnd;++i) { auto& f=m.files[shown[i]]; ImGui::PushID(shown[i]); ImGui::Checkbox(f.name.c_str(),&f.on); ImGui::PopID(); }
        }
        ImGui::EndChild();
    }
public:
    static Mods& get() { static Mods one; return one; }
    ~Mods() { stop=true; if (worker.joinable()) worker.join(); }
    void draw() {
        pump();
        if (auto* beside=ImGui::FindWindowByName("Library")) if (beside->DockId) ImGui::SetNextWindowDockID(beside->DockId,ImGuiCond_FirstUseEver);
        if (front) { front=false; ImGui::SetNextWindowFocus(); }
        if (ImGui::Begin("Mods")) {
            begin();
            if (ImGui::Button("Open a mod")) ImGui::OpenPopup("##add");
            if (ImGui::BeginPopup("##add")) {
                if (ImGui::MenuItem("Archive")) {
                    wchar_t name[MAX_PATH]{};
                    OPENFILENAMEW ask{sizeof(ask)};
                    ask.hwndOwner=GetActiveWindow(); ask.lpstrFilter=L"Mods\0*.zip;*.7z;*.rar\0"; ask.lpstrFile=name; ask.nMaxFile=MAX_PATH; ask.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
                    if (GetOpenFileNameW(&ask)) add(name);
                }
                if (ImGui::MenuItem("Folder")) {
                    BROWSEINFOW ask{GetActiveWindow()};
                    ask.lpszTitle=L"Folder of a mod"; ask.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
                    wchar_t path[MAX_PATH]{};
                    if (auto* picked=SHBrowseForFolderW(&ask)) { SHGetPathFromIDListW(picked,path); CoTaskMemFree(picked); }
                    if (*path) add(path);
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(220);
            ImGui::InputTextWithHint("##search","find",search,sizeof(search));
            ImGui::SameLine();
            if (unpacking) ImGui::TextDisabled("Unpacking");
            else if (!note.empty()) ImGui::TextUnformatted(note.c_str());
            else if (state!=3) ImGui::ProgressBar(part/100.f,ImVec2(200,0));
            else ImGui::TextDisabled("%d mods, lower ones win",int(all.size()));
            if (state==3 || !all.empty()) {
                if (ImGui::BeginChild("##list",ImVec2(ImGui::GetContentRegionAvail().x*.36f,0),ImGuiChildFlags_ResizeX)) {
                    const auto w=low(search);
                    for (int i=0;i<int(all.size());++i) {
                        auto& m=all[i];
                        if (!w.empty() && low(m.name).find(w)==std::string::npos) continue;
                        if (m.foreign) ImGui::PushStyleColor(ImGuiCol_Text,ink(IM_COL32(255,206,96,255)));
                        if (ImGui::Selectable((m.name+"##"+std::to_string(i)).c_str(),chosen==i)) chosen=i;
                        if (m.foreign) ImGui::PopStyleColor();
                        ImGui::SameLine(ImGui::GetWindowWidth()-90);
                        ImGui::TextDisabled("%s",megabytes(m.size).c_str());
                    }
                }
                ImGui::EndChild();
                ImGui::SameLine();
                if (ImGui::BeginChild("##one") && chosen>=0 && chosen<int(all.size())) {
                    auto& m=all[chosen];
                    ImGui::TextUnformatted(m.name.c_str());
                    ImGui::SameLine();
                    ImGui::TextDisabled("%d files, %s",int(m.files.size()),megabytes(m.size).c_str());
                    if (ImGui::BeginTabBar("##tabs")) {
                        if (!m.foreign && ImGui::BeginTabItem("Needs")) { if (ImGui::BeginChild("##c")) ties("needs",m.needs,"It stands by itself"); ImGui::EndChild(); ImGui::EndTabItem(); }
                        if (!m.foreign && ImGui::BeginTabItem("Needed by")) {
                            std::map<int,Tie> back;
                            for (int i=0;i<int(all.size());++i) if (const auto it=all[i].needs.find(chosen);it!=all[i].needs.end()) back[i]=it->second;
                            if (ImGui::BeginChild("##c")) ties("back",back,"Nobody needs it");
                            ImGui::EndChild(); ImGui::EndTabItem();
                        }
                        if (!m.foreign && ImGui::BeginTabItem("Same files")) {
                            if (ImGui::BeginChild("##c")) { ImGui::SeparatorText("Covers"); ImGui::PushID(1); layered(m.covers,"Nothing"); ImGui::PopID(); ImGui::SeparatorText("Is covered by"); ImGui::PushID(2); layered(m.covered,"Nothing"); ImGui::PopID(); }
                            ImGui::EndChild(); ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Files")) { content(m); ImGui::EndTabItem(); }
                        ImGui::EndTabBar();
                    }
                }
                ImGui::EndChild();
            }
        }
        ImGui::End();
    }
    // {} all mods; {"mod":name} its ties; {"open":path} a mod from the disk; {"from":name,"take":[parts of names],"alone":true,"replace":true}
    Bridge::Task serve(const Json& a) {
        begin();
        if (a.value("show",Json(false))==Json(true)) front=true;
        if (a.contains("open") && a["open"].is_string()) add(fs::u8path(a["open"].get<std::string>()));
        return [this,a](Json& reply,std::string& error) {
            pump();
            const bool disk=a.contains("open") || a.contains("from");
            if (unpacking || (state!=3 && !disk)) return false;
            auto str=[&](const char* k) { return a.contains(k) && a[k].is_string()?a[k].get<std::string>():std::string(); };
            auto files=[&](const Mod& m,const std::string& w,int most) { Json list=Json::array(); for (auto& f:m.files) if (low(f.name).find(low(w))!=std::string::npos && int(list.size())<most) list.push_back(f.name); return list; };
            if (a.contains("open")) {
                if (!note.empty()) { error=note; return true; }
                reply={{"mods",Json::array()}};
                for (auto& m:all) if (m.foreign) reply["mods"].push_back({{"mod",m.name},{"files",m.files.size()},{"size",megabytes(m.size)}});
                return true;
            }
            const auto name=str("from").empty()?str("mod"):str("from");
            if (name.empty()) {
                reply={{"mods",Json::array()}};
                for (auto& m:all) { Json n=Json::array(); for (auto& [i,t]:m.needs) n.push_back(all[i].name); reply["mods"].push_back({{"mod",m.name},{"files",m.files.size()},{"needs",n.size()},{"covers",m.covers.size()}}); }
                return true;
            }
            const int i=byName(name);
            if (i<0) { error="There is no such mod"; return true; }
            auto& m=all[i];
            chosen=i;
            if (a.contains("take") && a["take"].is_array()) {
                std::vector<std::string> wanted;
                for (auto& t:a["take"]) if (t.is_string()) for (auto& f:m.files) if (f.name.find(low(t.get<std::string>()))!=std::string::npos) wanted.push_back(f.name);
                if (wanted.empty()) { error="Nothing in this mod is called so"; return true; }
                int stays=0;
                const int n=bring(m,wanted,a.value("alone",Json(false))!=Json(true),a.value("replace",Json(false))==Json(true),stays);
                reply={{"brought",n},{"there_already",stays}};
                return true;
            }
            reply={{"mod",m.name},{"files",m.files.size()},{"size",megabytes(m.size)}};
            auto say=[&](const Tie& t) { return Json{{"times",t.count},{"how",t.how},{"examples",t.examples}}; };
            for (auto& [k,t]:m.needs) reply["needs"][all[k].name]=say(t);
            for (auto& o:all) if (const auto it=o.needs.find(i);it!=o.needs.end()) reply["needed_by"][o.name]=it->second.count;
            for (auto& [k,n]:m.covers) reply["covers"][all[k].name]=n;
            for (auto& [k,n]:m.covered) reply["covered_by"][all[k].name]=n;
            if (!str("find").empty()) reply["found"]=files(m,str("find"),200);
            return true;
        };
    }
};
inline Bridge::Task Bridge::modsTask(const Json& args) { return Mods::get().serve(args); }
inline const bool modsPanel=[] { drawPanels.push_back([] { Mods::get().draw(); }); return true; }();
}
