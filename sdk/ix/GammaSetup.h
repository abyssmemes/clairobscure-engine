#pragma once
// One file that installs a finished game: the program of sdk/setup/setup.cpp with the packed files of the game at its end.
// Windows does not start a program over 4 GB, so the files of a bigger game lie in parts beside it (name-1.bin, ...).
// The files make one stream cut into blocks, every block is packed by the compressor of Windows (LZMS) on its own core.
#include <windows.h>
#include <compressapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <deque>
#include <thread>
#include <string>
#include <vector>
#pragma comment(lib,"cabinet.lib")

namespace GammaSDK::Setup {
namespace fs=std::filesystem;
constexpr unsigned long long Block=32ull<<20,Part=1900ull<<20;
struct Group { std::string name; fs::path from; std::string under; }; // what the player may take apart, its folder and where it lies in the game
struct File { std::string name; fs::path from; unsigned group=0; unsigned long long at=0,size=0; };
struct Piece { unsigned part=0,packed=0,raw=0,crc=0; unsigned long long at=0; };
// A group that players have already: its parts stay where they were given away, only the table takes them over
struct Old { std::string group; std::vector<File> files; std::vector<Piece> pieces; std::vector<std::pair<std::string,unsigned long long>> parts; };
struct Order { std::string name,program,source; std::vector<Group> groups; unsigned cores=0; bool beside=false; std::string folder; Old old; }; // folder: where the parts lie after the address

// The first group of an installer that was made before
inline bool former(const fs::path& exe,const std::string& folder,Old& out) {
    std::ifstream in(exe,std::ios::binary);
    unsigned long long foot[3]{};
    if (!in.seekg(-24,std::ios::end) || !in.read(reinterpret_cast<char*>(foot),24) || memcmp(foot,"COESETU2",8) || foot[2]>1ull<<28) return false;
    std::string t(size_t(foot[2]),0);
    if (!in.seekg(std::streamoff(foot[1])) || !in.read(t.data(),std::streamsize(t.size()))) return false;
    size_t p=0;
    bool good=true;
    auto word=[&](auto& v) { v={}; if (p+sizeof(v)>t.size()) { good=false; return; } memcpy(&v,&t[p],sizeof(v)); p+=sizeof(v); };
    auto text=[&] { unsigned short n; word(n); if (p+n>t.size()) { good=false; return std::string(); } p+=n; return t.substr(p-n,n); };
    unsigned n=0;
    for (int i=0;i<3;++i) text();
    word(n); for (unsigned i=0;good && i<n;++i) { const auto s=text(); if (!i) out.group=s; }
    word(n); for (unsigned i=0;good && i<n;++i) { auto s=text(); unsigned long long v; word(v); out.parts.emplace_back(folder+s,v); }
    word(n); for (unsigned i=0;good && i<n;++i) { Piece x; word(x.part); word(x.at); word(x.packed); word(x.raw); word(x.crc); out.pieces.push_back(x); }
    word(n); for (unsigned i=0;good && i<n;++i) { File x; x.name=text(); word(x.group); word(x.at); word(x.size); if (!x.group) out.files.push_back(std::move(x)); }
    if (!good || out.files.empty()) return false;
    unsigned long long end=0;
    for (auto& f:out.files) end=std::max(end,f.at+f.size);
    out.pieces.resize(size_t((end+Block-1)/Block));
    out.parts.resize(out.pieces.back().part+1);
    return true;
}

inline unsigned sum(unsigned c,const unsigned char* p,size_t n) {
    static const auto table=[] { std::array<unsigned,256> t{}; for (unsigned i=0;i<256;++i) { unsigned v=i; for (int k=0;k<8;++k) v=v&1?0xedb88320u^(v>>1):v>>1; t[i]=v; } return t; }();
    c=~c;
    while (n--) c=table[(c^*p++)&255]^(c>>8);
    return ~c;
}
// A block that does not get smaller stays as it is
inline std::vector<char> squeeze(const std::vector<char>& raw) {
    COMPRESSOR_HANDLE c=nullptr;
    std::vector<char> out(raw.size());
    SIZE_T n=0;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS|COMPRESS_RAW,nullptr,&c)) return raw;
    DWORD whole=DWORD(Block);
    SetCompressorInformation(c,COMPRESS_INFORMATION_CLASS_BLOCK_SIZE,&whole,sizeof(whole));
    const bool ok=Compress(c,raw.data(),raw.size(),out.data(),out.size(),&n) && n && n<raw.size();
    CloseCompressor(c);
    if (!ok) return raw;
    out.resize(n);
    return out;
}
// Says what went wrong, or nothing. Works beside the editor
inline std::string make(const fs::path& stub,const Order& order,const fs::path& to,std::atomic<int>& percent) {
    std::error_code ec;
    std::vector<File> files;
    const auto& old=order.old;
    const unsigned shift=old.files.empty()?0:1; // the old group is the first one
    unsigned long long whole=0,stream=old.pieces.size()*Block;
    for (unsigned g=0;g<order.groups.size();++g) {
        const auto& group=order.groups[g];
        const auto first=files.size();
        for (fs::recursive_directory_iterator it(group.from,ec),end;!ec && it!=end;it.increment(ec)) {
            std::error_code one;
            if (!it->is_regular_file(one)) continue;
            File f;
            f.from=it->path(); f.group=g+shift;
            const auto inner=f.from.lexically_relative(group.from).generic_u8string();
            f.name=group.under+std::string(inner.begin(),inner.end());
            // What a game that was started here has left behind does not go to the players
            if (f.name=="game.txt" || f.name.rfind("appdata/",0)==0 && f.name!="appdata/user.ltx") continue;
            f.size=it->file_size(one);
            whole+=f.size;
            files.push_back(std::move(f));
        }
        if (ec || files.size()==first) return "There are no files in "+group.name;
        // Alike files side by side pack better
        std::sort(files.begin()+first,files.end(),[](const File& a,const File& b) { const auto x=a.from.extension(),y=b.from.extension(); return x==y?a.name<b.name:x<y; });
        stream=(stream+Block-1)/Block*Block;
        for (auto i=first;i<files.size();++i) { files[i].at=stream; stream+=files[i].size; }
    }
    if (std::none_of(files.begin(),files.end(),[&](auto& f) { return f.name==order.program; })) return "The finished game has no "+order.program;
    const auto room=fs::space(to.parent_path(),ec);
    if (!ec && room.available<whole+(1ull<<30)) return "Not enough room on the disk: "+std::to_string((whole>>30)+2)+" GB are needed";
    fs::copy_file(stub,to,fs::copy_options::overwrite_existing,ec);
    if (ec) return "The installer can not be written";
    const auto stem=to.stem().u8string();
    auto called=[&](size_t n) { return std::string(stem.begin(),stem.end())+"-"+std::to_string(old.parts.size()+n+1)+".bin"; };
    auto lies=[&](size_t n) { const auto s=called(n); return to.parent_path()/fs::path(std::u8string(s.begin(),s.end())); };
    for (size_t i=0;fs::remove(lies(i),ec);++i);
    std::vector<unsigned long long> parts;
    std::vector<Piece> pieces;
    std::ofstream out;
    const unsigned cores=order.cores?order.cores:std::max(1u,std::thread::hardware_concurrency()/2);
    struct Work { std::vector<char> body; unsigned raw=0,crc=0; };
    std::deque<std::future<Work>> line;
    std::string bad;
    unsigned long long done=0;
    unsigned lastGroup=0;
    auto settle=[&](unsigned group) {
        auto w=line.front().get();
        line.pop_front();
        // The groups lie in parts of their own: a player who takes one does not fetch the other
        if (parts.empty() || group!=lastGroup || parts.back()+w.body.size()>Part) {
            if (out.is_open()) out.close();
            out.open(lies(parts.size()),std::ios::binary|std::ios::trunc);
            parts.push_back(0);
            lastGroup=group;
        }
        pieces.push_back({unsigned(old.parts.size()+parts.size()-1),unsigned(w.body.size()),w.raw,w.crc,parts.back()});
        if (!out.write(w.body.data(),std::streamsize(w.body.size()))) bad="The disk is full";
        parts.back()+=w.body.size();
        done+=w.raw;
        percent=int(done*100/std::max<unsigned long long>(1,whole));
    };
    std::deque<unsigned> groups;
    size_t f=0;
    unsigned long long inside=0;
    std::ifstream in;
    while (f<files.size() && bad.empty()) {
        const unsigned group=files[f].group;
        std::vector<char> raw;
        raw.reserve(size_t(Block));
        while (f<files.size() && files[f].group==group && raw.size()<Block) {
            if (!inside && files[f].size) { in.close(); in.clear(); in.open(files[f].from,std::ios::binary); }
            const auto n=std::min<unsigned long long>(files[f].size-inside,Block-raw.size());
            const auto was=raw.size();
            raw.resize(was+size_t(n));
            if (n && !in.read(raw.data()+was,std::streamsize(n))) { bad=files[f].name+" can not be read"; break; }
            inside+=n;
            if (inside==files[f].size) { ++f; inside=0; }
        }
        if (raw.empty() || !bad.empty()) continue;
        groups.push_back(group);
        line.push_back(std::async(std::launch::async,[raw=std::move(raw)] { Work w; w.raw=unsigned(raw.size()); w.crc=sum(0,reinterpret_cast<const unsigned char*>(raw.data()),raw.size()); w.body=squeeze(raw); return w; }));
        if (line.size()>=cores) { settle(groups.front()); groups.pop_front(); }
    }
    while (!line.empty()) { settle(groups.front()); groups.pop_front(); }
    out.close();
    if (!bad.empty()) return bad;
    std::ofstream head(to,std::ios::binary|std::ios::app);
    head.seekp(0,std::ios::end);
    // A small game goes into the program itself
    unsigned long long packed=0,before=0;
    for (auto n:parts) packed+=n;
    const bool one=!order.beside && !shift && packed<3900ull<<20;
    if (one) {
        std::vector<char> b(8<<20);
        const unsigned long long base=(unsigned long long)head.tellp();
        std::vector<unsigned long long> starts;
        for (size_t i=0;i<parts.size();++i) {
            starts.push_back(base+before); before+=parts[i];
            std::ifstream p(lies(i),std::ios::binary);
            while (p.read(b.data(),std::streamsize(b.size())),p.gcount()) if (!head.write(b.data(),p.gcount())) return "The disk is full";
            p.close();
            fs::remove(lies(i),ec);
        }
        for (auto& p:pieces) { p.at+=starts[p.part]; p.part=0; }
        parts.assign(1,0);
    }
    std::string table;
    auto text=[&](const std::string& s) { const auto n=(unsigned short)s.size(); table.append(reinterpret_cast<const char*>(&n),2); table+=s; };
    auto number=[&](auto v) { table.append(reinterpret_cast<const char*>(&v),sizeof(v)); };
    text(order.name); text(order.program); text(order.source);
    number(unsigned(order.groups.size()+shift)); if (shift) text(old.group); for (auto& g:order.groups) text(g.name);
    number(unsigned(old.parts.size()+parts.size())); for (auto& [n,size]:old.parts) { text(n); number(size); } for (size_t i=0;i<parts.size();++i) { text(one?"":order.folder+called(i)); number(parts[i]); }
    number(unsigned(old.pieces.size()+pieces.size())); for (const auto* list:{&old.pieces,static_cast<const std::vector<Piece>*>(&pieces)}) for (auto& p:*list) { number(p.part); number(p.at); number(p.packed); number(p.raw); number(p.crc); }
    number(unsigned(old.files.size()+files.size())); for (const auto* list:{&old.files,static_cast<const std::vector<File>*>(&files)}) for (auto& x:*list) { text(x.name); number(x.group); number(x.at); number(x.size); }
    const unsigned long long from=(unsigned long long)head.tellp(),size=table.size();
    head.write(table.data(),std::streamsize(size));
    head.write("COESETU2",8);
    head.write(reinterpret_cast<const char*>(&from),8);
    head.write(reinterpret_cast<const char*>(&size),8);
    head.close();
    return head?"":"The installer can not be written";
}
inline std::string make(const fs::path& stub,const fs::path& game,const std::string& name,const fs::path& to,std::atomic<int>& percent) {
    return make(stub,{name,name+".exe","",{{"game",game,""}}},to,percent);
}
}
