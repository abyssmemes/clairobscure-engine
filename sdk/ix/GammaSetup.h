#pragma once
// One file that installs a finished game: the program of sdk/setup/setup.cpp with the files of the game at its end.
// Windows does not start a program over 4 GB, so the files of a bigger game lie in a second file beside it.
#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace GammaSDK::Setup {
namespace fs=std::filesystem;
inline unsigned sum(unsigned c,const unsigned char* p,size_t n) {
    static const auto table=[] { std::array<unsigned,256> t{}; for (unsigned i=0;i<256;++i) { unsigned v=i; for (int k=0;k<8;++k) v=v&1?0xedb88320u^(v>>1):v>>1; t[i]=v; } return t; }();
    c=~c;
    while (n--) c=table[(c^*p++)&255]^(c>>8);
    return ~c;
}
// Says what went wrong, or nothing. Works beside the editor
inline std::string make(const fs::path& stub,const fs::path& game,const std::string& name,const fs::path& to,std::atomic<int>& percent) {
    std::error_code ec;
    struct File { std::string name; fs::path from; unsigned long long at=0,size=0; unsigned crc=0; };
    std::vector<File> files;
    unsigned long long whole=0;
    for (fs::recursive_directory_iterator it(game,ec),end;!ec && it!=end;it.increment(ec)) {
        std::error_code one;
        if (!it->is_regular_file(one)) continue;
        File f;
        f.from=it->path();
        const auto inner=f.from.lexically_relative(game).generic_u8string();
        f.name.assign(inner.begin(),inner.end());
        // What a game that was started here has left behind does not go to the players
        if (f.name=="game.txt" || f.name.rfind("appdata/",0)==0 && f.name!="appdata/user.ltx") continue;
        f.size=it->file_size(one);
        whole+=f.size;
        files.push_back(std::move(f));
    }
    if (ec || files.empty()) return "The finished game is not there";
    const auto exe=name+".exe";
    if (!std::any_of(files.begin(),files.end(),[&](auto& f) { return f.name==exe; })) return "The finished game has no "+exe;
    const auto room=fs::space(to.parent_path(),ec);
    if (!ec && room.available<whole+(1ull<<30)) return "Not enough room on the disk: "+std::to_string((whole>>30)+2)+" GB are needed";
    fs::copy_file(stub,to,fs::copy_options::overwrite_existing,ec);
    if (ec) return "The installer can not be written";
    const bool two=whole>3900ull<<20;
    auto body=to;
    body.replace_extension(".bin");
    fs::remove(body,ec);
    std::ofstream head(to,std::ios::binary|std::ios::app),second;
    head.seekp(0,std::ios::end);
    if (two) second.open(body,std::ios::binary|std::ios::trunc);
    auto& out=two?second:head;
    unsigned long long at=two?0:(unsigned long long)head.tellp(),done=0;
    std::vector<char> block(8<<20);
    for (auto& f:files) {
        std::ifstream in(f.from,std::ios::binary);
        f.at=at;
        for (unsigned long long left=f.size;left;) {
            const auto n=std::min<unsigned long long>(left,block.size());
            if (!in.read(block.data(),std::streamsize(n))) return f.name+" can not be read";
            f.crc=sum(f.crc,reinterpret_cast<const unsigned char*>(block.data()),size_t(n));
            if (!out.write(block.data(),std::streamsize(n))) return "The disk is full";
            left-=n; at+=n; done+=n;
            percent=int(done*100/whole);
        }
    }
    std::string table;
    auto text=[&](const std::string& s) { const auto n=(unsigned short)s.size(); table.append(reinterpret_cast<const char*>(&n),2); table+=s; };
    auto number=[&](auto v) { table.append(reinterpret_cast<const char*>(&v),sizeof(v)); };
    const auto beside=body.filename().u8string();
    text(name); text(exe); text(two?std::string(beside.begin(),beside.end()):"");
    number(unsigned(files.size()));
    for (auto& f:files) { text(f.name); number(f.at); number(f.size); number(f.crc); }
    const unsigned long long from=(unsigned long long)head.tellp(),size=table.size();
    head.write(table.data(),std::streamsize(size));
    head.write("COESETUP",8);
    head.write(reinterpret_cast<const char*>(&from),8);
    head.write(reinterpret_cast<const char*>(&size),8);
    head.close();
    if (two) second.close();
    return head && (!two || second)?"":"The installer can not be written";
}
}
