// The installer of a finished game. The editor writes the files of the game to the end of this program (GammaSetup.h), so
// the author gives one file away. Without files at its end it is the uninstaller. It needs no rights of an administrator.
// Parts that do not lie beside it are fetched from the address the author gave, and a broken fetch goes on where it stopped.
// The window speaks the language of Windows, /RU and /EN choose it.
// A big release has groups of files to choose from: the game, the editor and the data for making the ground of the world
// anew. The library and the world are common to them. What was chosen later is added to what is there already.
// /S installs without a window: /GAME /EDITOR /LAND choose, /L takes only the library, /D=<folder> as the last word says where.
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <compressapi.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <mutex>
#include <set>
#include <vector>
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"dwmapi.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"uxtheme.lib")
#pragma comment(lib,"uuid.lib")
#pragma comment(lib,"cabinet.lib")
#pragma comment(lib,"winhttp.lib")
namespace fs=std::filesystem;
using std::wstring;

constexpr unsigned long long Block=32ull<<20;
struct File { std::string name; unsigned group=0; unsigned long long at=0,size=0; };
struct Part { std::string name; unsigned long long size=0; };
struct Piece { unsigned part=0; unsigned long long at=0; unsigned packed=0,raw=0,crc=0; };
std::vector<File> files;
std::vector<Part> parts;
std::vector<Piece> pieces;
std::vector<std::string> groups;
std::string source; // where the parts are fetched from
bool play=true,edit=false,land=false; // what was chosen
std::set<std::string> ready; // parts that are installed in the folder
constexpr const wchar_t* Studio=L"editor\\.build\\ix-out\\bin\\RelWithDebInfo\\GammaRayEditor.exe";
std::string game,program; // the name of the game and its .exe
fs::path self,folder;
unsigned long long whole=0;
std::atomic<int> part{0},fetching{0};
std::atomic<bool> stopped{false};
wstring trouble;
bool silent=false,installed=false,working=false;
bool russian=PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_RUSSIAN;
const wchar_t* say(const wchar_t* en,const wchar_t* ru) { return russian?ru:en; }
wstring wide(const std::string& s) { wstring w(MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0),0); MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),w.data(),int(w.size())); return w; }
std::string utf8(const wstring& w) { std::string s(WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr),0); WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),s.data(),int(s.size()),nullptr,nullptr); return s; }

struct Handle { HANDLE h; explicit Handle(HANDLE v):h(v) {} ~Handle() { if (h!=INVALID_HANDLE_VALUE) CloseHandle(h); } bool ok() const { return h!=INVALID_HANDLE_VALUE; } };
HANDLE reads(const fs::path& p) { return CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr); }
bool take(HANDLE h,unsigned long long at,void* to,unsigned long long size) {
    LARGE_INTEGER p; p.QuadPart=(long long)at;
    if (!SetFilePointerEx(h,p,nullptr,FILE_BEGIN)) return false;
    for (auto* b=static_cast<char*>(to);size;) { DWORD n=0; if (!ReadFile(h,b,DWORD(std::min<unsigned long long>(size,1<<24)),&n,nullptr) || !n) return false; b+=n; size-=n; }
    return true;
}
unsigned table[256];
unsigned crc(unsigned c,const unsigned char* p,size_t n) { c=~c; while (n--) c=table[(c^*p++)&255]^(c>>8); return ~c; }

// The end of the file: magic, where the table begins and its length. The table: name, program, where the data is, files
bool open() {
    for (unsigned i=0;i<256;++i) { unsigned c=i; for (int k=0;k<8;++k) c=c&1?0xedb88320u^(c>>1):c>>1; table[i]=c; }
    Handle in(reads(self));
    LARGE_INTEGER size{};
    if (!in.ok() || !GetFileSizeEx(in.h,&size) || size.QuadPart<24) return false;
    unsigned long long foot[3];
    if (!take(in.h,size.QuadPart-24,foot,24) || memcmp(foot,"COESETU2",8) || foot[1]+foot[2]+24!=(unsigned long long)size.QuadPart || foot[2]>1<<28) return false;
    std::string t(size_t(foot[2]),0);
    if (!take(in.h,foot[1],t.data(),t.size())) return false;
    size_t p=0;
    bool good=true;
    auto word=[&](void* to,size_t n) { if (p+n>t.size()) { good=false; memset(to,0,n); return; } memcpy(to,&t[p],n); p+=n; };
    auto text=[&] { unsigned short n; word(&n,2); std::string s(n,0); word(s.data(),n); return s; };
    game=text(); program=text();
    source=text();
    auto count=[&] { unsigned n=0; word(&n,4); return good?n:0u; };
    for (auto n=count();good && n;--n) groups.push_back(text());
    for (auto n=count();good && n;--n) { Part p; p.name=text(); word(&p.size,8); parts.push_back(std::move(p)); }
    for (auto n=count();good && n;--n) { Piece p; word(&p.part,4); word(&p.at,8); word(&p.packed,4); word(&p.raw,4); word(&p.crc,4); if (p.part>=parts.size() || p.raw>Block || p.packed>Block) good=false; pieces.push_back(p); }
    for (auto n=count();good && n;--n) { File f; f.name=text(); word(&f.group,4); word(&f.at,8); word(&f.size,8); if (f.name.empty() || f.name[0]=='/' || f.name.find("..")!=std::string::npos || f.name.find_first_of(":\\")!=std::string::npos || (f.at+f.size+Block-1)/Block>pieces.size()) good=false; files.push_back(std::move(f)); }
    return good;
}
// Files under @ru go only to those who read Russian, to their places in the game
bool local(const File& f) { return f.name.rfind("@ru/",0)==0; }
std::string at(const File& f) { return local(f)?f.name.substr(4):f.name; }
bool choice() { return std::find(groups.begin(),groups.end(),"editor")!=groups.end(); }
bool chosen(unsigned group) {
    if (groups.size()<2 || group>=groups.size()) return true;
    const auto& g=groups[group];
    return g=="game"?play:g=="world"?play||edit:g=="editor"?edit:g=="land"?edit && land:true;
}
bool taken(const File& f) { return chosen(f.group) && (russian || !local(f)); }
unsigned long long needed() { unsigned long long n=0; for (auto& f:files) if (taken(f)) n+=f.size; return n; }
std::vector<char> wanted() { // blocks that hold something of the files to install
    std::vector<char> w(pieces.size(),0);
    for (auto& f:files) if (f.size && taken(f)) for (auto b=f.at/Block;b<=(f.at+f.size-1)/Block;++b) w[size_t(b)]=1;
    return w;
}
// The name of a part is its address after the common one: older parts stay in the release they came with
wstring called(const Part& p) { return wide(p.name.substr(p.name.rfind('/')+1)); }
fs::path beside(const Part& p) { return p.name.empty()?self:self.parent_path()/called(p); }
std::string id(unsigned part) { for (auto& p:pieces) if (p.part==part) return parts[part].name+" "+std::to_string(parts[part].size)+" "+std::to_string(p.crc); return {}; }
// Parts that an earlier installation has left in the folder. True when it was stopped in the middle
bool remember() {
    ready.clear();
    std::error_code ec;
    if (!fs::exists(folder/"uninstall.list",ec)) return false;
    Handle in(reads(folder/"setup.state"));
    LARGE_INTEGER n{};
    if (!in.ok() || !GetFileSizeEx(in.h,&n) || n.QuadPart>1<<20) return false;
    std::string t(size_t(n.QuadPart),0),last;
    if (take(in.h,0,t.data(),t.size())) for (size_t a=0,b;(b=t.find('\n',a))!=t.npos;a=b+1) { last=t.substr(a,b-a); ready.insert(last); }
    return last!="done";
}
bool there(const fs::path& p,unsigned long long size) { std::error_code ec; return fs::file_size(p,ec)==size && !ec; }
unsigned long long toFetch() {
    std::set<unsigned> used;
    const auto w=wanted();
    for (size_t i=0;i<w.size();++i) if (w[i]) used.insert(pieces[i].part);
    unsigned long long n=0;
    for (auto i:used) if (!parts[i].name.empty() && !ready.count(id(i)) && !there(beside(parts[i]),parts[i].size)) n+=parts[i].size;
    return n;
}
unsigned long long toWrite() { unsigned long long n=0; const auto w=wanted(); for (size_t i=0;i<w.size();++i) if (w[i] && !ready.count(id(pieces[i].part))) n+=pieces[i].raw; return n; }
void fail(const wchar_t* en,const wchar_t* ru) { static std::mutex m; std::lock_guard<std::mutex> l(m); if (trouble.empty()) trouble=say(en,ru); }

// One part from the address of the author. What is already here is not fetched again
bool fetch(const Part& p,const fs::path& to,const std::function<void(unsigned long long)>& tell) {
    const auto address=wide(source+p.name);
    URL_COMPONENTS u{sizeof(u)};
    wchar_t host[256]{},path[2048]{};
    u.lpszHostName=host; u.dwHostNameLength=256; u.lpszUrlPath=path; u.dwUrlPathLength=2048;
    if (!WinHttpCrackUrl(address.c_str(),0,0,&u) || u.nScheme!=INTERNET_SCHEME_HTTPS) return false;
    struct Net { HINTERNET h=nullptr; ~Net() { if (h) WinHttpCloseHandle(h); } };
    for (int attempt=0;attempt<30 && !stopped;++attempt) {
        if (attempt) for (int i=0;i<std::min(attempt,10)*10 && !stopped;++i) Sleep(100);
        std::error_code ec;
        auto at=fs::exists(to,ec)?fs::file_size(to,ec):0;
        if (at>p.size) { fs::remove(to,ec); at=0; }
        tell(at);
        if (at==p.size) return true;
        Net session,link,ask;
        session.h=WinHttpOpen(L"ClairSetup/1.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0);
        if (!session.h) continue;
        WinHttpSetTimeouts(session.h,15000,15000,30000,30000);
        link.h=WinHttpConnect(session.h,host,u.nPort,0);
        if (!link.h) continue;
        ask.h=WinHttpOpenRequest(link.h,L"GET",path,nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE);
        if (!ask.h) continue;
        const auto range=L"Range: bytes="+std::to_wstring(at)+L"-";
        if (at) WinHttpAddRequestHeaders(ask.h,range.c_str(),DWORD(-1),WINHTTP_ADDREQ_FLAG_ADD);
        if (!WinHttpSendRequest(ask.h,nullptr,0,nullptr,0,0,0) || !WinHttpReceiveResponse(ask.h,nullptr)) continue;
        DWORD code=0,len=4;
        WinHttpQueryHeaders(ask.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&len,nullptr);
        if (code==404) { fail(L"The files are not on the server any more",L"Этих файлов больше нет на сервере"); return false; }
        if (code!=200 && code!=206) continue;
        if (code==200) at=0;
        Handle out(CreateFileW(to.c_str(),GENERIC_WRITE,0,nullptr,at?OPEN_EXISTING:CREATE_ALWAYS,0,nullptr));
        LARGE_INTEGER end{};
        if (!out.ok() || !SetFilePointerEx(out.h,end,nullptr,FILE_END)) { fail(L"This folder can not be written",L"В эту папку нельзя записать"); return false; }
        std::vector<char> b(1<<20);
        for (DWORD n=0,w=0;!stopped && WinHttpReadData(ask.h,b.data(),DWORD(b.size()),&n) && n;) {
            if (!WriteFile(out.h,b.data(),n,&w,nullptr) || w!=n) { fail(L"The disk did not take a file",L"Диск не принял файл"); return false; }
            at+=n;
            attempt=0;
            tell(at);
        }
    }
    return false;
}
bool plain(const wstring& s) { for (auto c:s) if (c<32 || c>126) return false; return true; }
wstring lie() { // the folder on the disk with the most room
    wstring best=L"C:\\";
    unsigned long long most=0;
    wchar_t names[512]{};
    GetLogicalDriveStringsW(511,names);
    for (const wchar_t* d=names;*d;d+=wcslen(d)+1) {
        ULARGE_INTEGER room{};
        if (GetDriveTypeW(d)==DRIVE_FIXED && GetDiskFreeSpaceExW(d,&room,nullptr,nullptr) && room.QuadPart>most) { most=room.QuadPart; best=d; }
    }
    return best+L"Games\\"+wide(game);
}
wstring key() { return L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ClairObscure_"+wide(game); }
bool link(const fs::path& at,const fs::path& to) {
    IShellLinkW* l=nullptr;
    IPersistFile* f=nullptr;
    bool ok=false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&l)))) {
        l->SetPath(to.c_str());
        l->SetWorkingDirectory(to.parent_path().c_str());
        if (SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&f)))) { ok=SUCCEEDED(f->Save(at.c_str(),TRUE)); f->Release(); }
        l->Release();
    }
    return ok;
}
fs::path place(REFKNOWNFOLDERID id) { wchar_t* p=nullptr; fs::path out; if (SUCCEEDED(SHGetKnownFolderPath(id,0,nullptr,&p))) out=p; CoTaskMemFree(p); return out; }

bool install(bool desktop) {
    std::error_code ec;
    if (!folder.is_absolute() || !plain(folder.wstring())) { trouble=say(L"The folder must have a full path of Latin letters",L"Путь к папке должен быть полным и из латинских букв"); return false; }
    fs::create_directories(folder,ec);
    // Files of somebody else are left alone
    if (!fs::exists(folder/"uninstall.list",ec) && !fs::is_empty(folder,ec)) { trouble=say(L"This folder is not empty, choose another one",L"Эта папка не пустая, выберите другую"); return false; }
    ULARGE_INTEGER room{};
    if (!GetDiskFreeSpaceExW(folder.c_str(),&room,nullptr,nullptr)) { trouble=say(L"The folder can not be made",L"Не удалось создать папку"); return false; }
    const bool again=remember();
    const auto need=needed();
    unsigned long long have=0,biggest=0;
    for (auto& f:files) if (taken(f)) { const auto n=fs::file_size(folder/wide(at(f)),ec); if (!ec) have+=n; }
    if (toFetch()) for (auto& p:parts) biggest=std::max(biggest,p.size);
    if (room.QuadPart+have<need+biggest+(256ull<<20)) { trouble=say(L"Not enough room on this disk",L"На этом диске не хватает места"); return false; }
    const auto state=folder/"setup.state";
    {
        // What was installed here before stays in the list
        std::set<std::string> names;
        { Handle in(reads(folder/"uninstall.list")); LARGE_INTEGER n{}; if (in.ok() && GetFileSizeEx(in.h,&n) && n.QuadPart<1<<26) { std::string t(size_t(n.QuadPart),0); if (take(in.h,0,t.data(),t.size())) for (size_t a=0,b;(b=t.find('\n',a))!=t.npos;a=b+1) if (a) names.insert(t.substr(a,b-a)); } }
        for (auto& f:files) if (taken(f)) names.insert(at(f));
        std::string list=game+"\n";
        for (auto& n:names) list+=n+"\n";
        list+="setup.state\ngamedata/configs/axr_options.ltx\n"; // the second one is written by the game
        Handle out(CreateFileW((folder/"uninstall.list").c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr));
        DWORD n=0;
        if (!out.ok() || !WriteFile(out.h,list.data(),DWORD(list.size()),&n,nullptr)) { trouble=say(L"This folder can not be written",L"В эту папку нельзя записать"); return false; }
    }
    std::vector<size_t> order; // files with something in them, as they lie in the stream
    std::vector<char> keep(files.size(),0);
    std::set<fs::path> homes;
    for (size_t i=0;i<files.size();++i) {
        const auto& f=files[i];
        if (!taken(f)) continue;
        const auto to=folder/wide(at(f));
        // Settings of the player stay as they are when the game is installed again
        if ((local(f) || f.name.rfind("appdata",0)==0) && fs::exists(to,ec) && !again) { keep[i]=1; continue; }
        if (homes.insert(to.parent_path()).second) fs::create_directories(to.parent_path(),ec);
        if (f.size) order.push_back(i);
        else Handle(CreateFileW(to.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr));
    }
    std::sort(order.begin(),order.end(),[](size_t a,size_t b) { return files[a].at<files[b].at; });
    const auto want=wanted();
    // A part with a file that is gone is installed again
    {
        std::vector<char> known(parts.size(),0);
        for (unsigned i=0;i<parts.size();++i) known[i]=ready.count(id(i))!=0;
        for (auto i:order) {
            const auto a=pieces[size_t(files[i].at/Block)].part,z=pieces[size_t((files[i].at+files[i].size-1)/Block)].part;
            bool all=true;
            for (auto p=a;p<=z;++p) all=all && known[p];
            if (all && !fs::exists(folder/wide(at(files[i])),ec)) for (auto p=a;p<=z;++p) ready.erase(id(p));
        }
    }
    std::vector<std::vector<size_t>> work(parts.size());
    unsigned long long total=1,passed=0;
    for (size_t i=0;i<pieces.size();++i) if (want[i]) { work[pieces[i].part].push_back(i); total+=pieces[i].raw; }
    std::atomic<unsigned long long> done{0};
    std::vector<unsigned long long> fetched(parts.size(),0);
    const unsigned long long load=toFetch();
    unsigned long long loaded=0;
    total+=load;
    auto show=[&] { part=int((done+passed)*1000/total); };
    for (size_t n=0;n<parts.size();++n) {
        if (work[n].empty()) continue;
        auto from=beside(parts[n]);
        const bool own=parts[n].name.empty() || there(from,parts[n].size);
        if (ready.count(id(unsigned(n)))) { for (auto i:work[n]) done+=pieces[i].raw; show(); continue; }
        if (!own) {
            if (source.empty()) { trouble=wstring(say(L"There is no file ",L"Нет файла "))+called(parts[n]); return false; }
            from=folder/(called(parts[n])+L".part");
            fetching=int(n+1);
            const bool ok=fetch(parts[n],from,[&](unsigned long long at) { passed=loaded+at; show(); });
            fetching=0;
            if (!ok) { if (stopped) trouble=say(L"Stopped. Install again to go on",L"Остановлено. Нажмите «Установить», чтобы продолжить"); else fail(L"The internet does not answer. Install again to go on",L"Нет связи. Нажмите «Установить», чтобы продолжить"); return false; }
            loaded+=parts[n].size;
        }
        // Every core unpacks its own block
        std::atomic<size_t> next{0};
        std::atomic<bool> bad{false};
        auto toil=[&] {
            Handle in(reads(from));
            DECOMPRESSOR_HANDLE d=nullptr;
            CreateDecompressor(COMPRESS_ALGORITHM_LZMS|COMPRESS_RAW,nullptr,&d);
            DWORD most=DWORD(Block);
            SetDecompressorInformation(d,COMPRESS_INFORMATION_CLASS_BLOCK_SIZE,&most,sizeof(most));
            std::vector<unsigned char> packed,raw;
            for (size_t i;!bad && !stopped && (i=next++)<work[n].size();) {
                const auto b=work[n][i];
                const auto& p=pieces[b];
                packed.resize(p.packed);
                SIZE_T got=0;
                bool ok=in.ok() && d && take(in.h,p.at,packed.data(),packed.size());
                if (ok && p.packed==p.raw) raw=packed;
                else if (ok) { raw.resize(p.raw); ok=Decompress(d,packed.data(),packed.size(),raw.data(),raw.size(),&got) && got==p.raw; }
                if (!ok || crc(0,raw.data(),raw.size())!=p.crc) { fail(L"The installer is damaged",L"Установщик повреждён"); bad=true; break; }
                const unsigned long long a=b*Block,z=a+raw.size();
                auto f=std::upper_bound(order.begin(),order.end(),a,[](unsigned long long v,size_t k) { return v<files[k].at+files[k].size; });
                for (;f!=order.end() && files[*f].at<z;++f) {
                    const auto& x=files[*f];
                    const auto l=std::max(a,x.at),r=std::min(z,x.at+x.size);
                    Handle out(CreateFileW((folder/wide(at(x))).c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,0,nullptr));
                    LARGE_INTEGER to; to.QuadPart=(long long)(l-x.at);
                    DWORD w=0;
                    if (!out.ok()) { fail(L"A file can not be written, close the game",L"Файл не записывается, закройте игру"); bad=true; break; }
                    if (!SetFilePointerEx(out.h,to,nullptr,FILE_BEGIN) || !WriteFile(out.h,raw.data()+(l-a),DWORD(r-l),&w,nullptr) || w!=r-l) { fail(L"The disk did not take a file",L"Диск не принял файл"); bad=true; break; }
                    if (r==x.at+x.size) SetEndOfFile(out.h); // an older file may have been longer
                }
                done+=raw.size();
                show();
            }
            if (d) CloseDecompressor(d);
        };
        std::vector<std::thread> hands;
        for (unsigned i=0,m=std::clamp(std::thread::hardware_concurrency()/2,1u,8u);i<m;++i) hands.emplace_back(toil);
        for (auto& h:hands) h.join();
        if (!own && (bad || !stopped)) fs::remove(from,ec); // a damaged part is fetched anew, a used one gives its room back
        if (bad) return false;
        if (stopped) { trouble=say(L"Stopped. Install again to go on",L"Остановлено. Нажмите «Установить», чтобы продолжить"); return false; }
        Handle note(CreateFileW(state.c_str(),FILE_APPEND_DATA,0,nullptr,OPEN_ALWAYS,0,nullptr));
        const auto text=id(unsigned(n))+"\n";
        DWORD w=0;
        WriteFile(note.h,text.data(),DWORD(text.size()),&w,nullptr);
    }
    // Kept, so that the other half can be added later without fetching the common parts again
    if (parts.size()>1) { Handle note(CreateFileW(state.c_str(),FILE_APPEND_DATA,0,nullptr,OPEN_ALWAYS,0,nullptr)); DWORD w=0; WriteFile(note.h,"done\n",5,&w,nullptr); }
    else fs::remove(state,ec);
    // The uninstaller is this program without the files of the game
    {
        unsigned long long clean=0;
        Handle me(reads(self));
        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS64 nt{};
        if (me.ok() && take(me.h,0,&dos,sizeof(dos)) && take(me.h,dos.e_lfanew,&nt,sizeof(nt))) {
            std::vector<IMAGE_SECTION_HEADER> s(nt.FileHeader.NumberOfSections);
            take(me.h,dos.e_lfanew+sizeof(nt),s.data(),s.size()*sizeof(s[0]));
            for (auto& one:s) clean=std::max<unsigned long long>(clean,one.PointerToRawData+one.SizeOfRawData);
        }
        std::vector<char> body(size_t(clean),0);
        Handle out(CreateFileW((folder/"uninstall.exe").c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr));
        DWORD w=0;
        if (clean && take(me.h,0,body.data(),clean) && out.ok()) WriteFile(out.h,body.data(),DWORD(clean),&w,nullptr);
    }
    const auto exe=folder/wide(program),studio=folder/Studio;
    for (auto where:{FOLDERID_Programs,FOLDERID_Desktop}) {
        if (where==FOLDERID_Desktop && !desktop) continue;
        if (fs::exists(exe,ec)) link(place(where)/(wide(game)+L".lnk"),exe);
        if (fs::exists(studio,ec)) link(place(where)/(wide(game)+L" Editor.lnk"),studio);
    }
    HKEY k;
    if (!RegCreateKeyExW(HKEY_CURRENT_USER,key().c_str(),0,nullptr,0,KEY_WRITE,nullptr,&k,nullptr)) {
        auto put=[&](const wchar_t* n,const wstring& v) { RegSetValueExW(k,n,0,REG_SZ,reinterpret_cast<const BYTE*>(v.c_str()),DWORD((v.size()+1)*2)); };
        put(L"DisplayName",wide(game));
        put(L"DisplayIcon",(fs::exists(exe,ec)?exe:fs::exists(studio,ec)?studio:folder/"uninstall.exe").wstring());
        put(L"InstallLocation",folder.wstring());
        put(L"UninstallString",L"\""+(folder/"uninstall.exe").wstring()+L"\"");
        const DWORD kb=DWORD(needed()>>10),one=1;
        RegSetValueExW(k,L"EstimatedSize",0,REG_DWORD,reinterpret_cast<const BYTE*>(&kb),4);
        RegSetValueExW(k,L"NoModify",0,REG_DWORD,reinterpret_cast<const BYTE*>(&one),4);
        RegSetValueExW(k,L"NoRepair",0,REG_DWORD,reinterpret_cast<const BYTE*>(&one),4);
        RegCloseKey(k);
    }
    installed=true;
    return true;
}

// Only what the installer has written goes away. Saved games are asked for
int uninstall() {
    folder=self.parent_path();
    Handle in(reads(folder/"uninstall.list"));
    LARGE_INTEGER size{};
    if (!in.ok() || !GetFileSizeEx(in.h,&size) || size.QuadPart>1<<26) { if (!silent) MessageBoxW(nullptr,say(L"There is nothing to install or to remove here",L"Здесь нечего ставить или удалять"),L"Clair Obscure",MB_ICONINFORMATION); return 1; }
    std::string text(size_t(size.QuadPart),0);
    if (!take(in.h,0,text.data(),text.size())) return 1;
    CloseHandle(in.h); in.h=INVALID_HANDLE_VALUE;
    std::vector<std::string> list;
    for (size_t a=0,b;(b=text.find('\n',a))!=text.npos;a=b+1) list.push_back(text.substr(a,b-a));
    if (list.empty()) return 1;
    game=list[0];
    if (!silent && MessageBoxW(nullptr,(wstring(say(L"Remove ",L"Удалить "))+wide(game)+L"?").c_str(),wide(game).c_str(),MB_YESNO|MB_ICONQUESTION)!=IDYES) return 0;
    std::error_code ec;
    std::vector<fs::path> homes;
    for (size_t i=1;i<list.size();++i) {
        const fs::path inner=wide(list[i]);
        if (inner.empty() || inner.is_absolute() || list[i].find("..")!=std::string::npos || list[i].find(':')!=std::string::npos || list[i].rfind("appdata",0)==0) continue;
        fs::remove(folder/inner,ec);
        for (auto p=inner.parent_path();!p.empty();p=p.parent_path()) homes.push_back(p);
    }
    // What the editor has made for its own work. The projects of the author are never touched, wherever they lie
    const auto studio=folder/"editor",stage=folder/"world"/"play";
    if (fs::exists(studio,ec)) {
        RemoveDirectoryW((studio/".build"/"gre-one").c_str()); // the way to the world, not the world
        bool author=false;
        for (fs::recursive_directory_iterator it(studio,ec),end;!ec && it!=end;it.increment(ec)) author=author || (it->path().filename()=="project.gamma.json");
        if (!author && !ec) fs::remove_all(studio,ec);
    }
    for (auto own:{"gamedata","fsgame.ltx","fsgame_project.ltx","axr_options.ltx","soft_oal.dll","alsoft.ini","appdata/logs","appdata/shaders_cache"}) fs::remove_all(stage/own,ec);
    const auto saves=folder/"appdata";
    for (auto own:{"logs","shaders_cache","gre_sounds.bin","small_textures.bin","loading_time.ltx"}) fs::remove_all(saves/own,ec); // made by the game itself, not by the player
    RemoveDirectoryW(saves.c_str());
    const auto left=[&](const fs::path& p) { std::error_code e; return fs::exists(p,e) && !fs::is_empty(p,e); };
    if ((left(saves) || left(stage/"appdata")) && !silent && MessageBoxW(nullptr,say(L"Remove saved games and settings too?",L"Удалить также сохранения и настройки?"),wide(game).c_str(),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES) { fs::remove_all(saves,ec); fs::remove_all(stage,ec); }
    std::sort(homes.begin(),homes.end(),[](auto& a,auto& b) { return a.native().size()>b.native().size(); });
    homes.erase(std::unique(homes.begin(),homes.end()),homes.end());
    for (auto& h:homes) RemoveDirectoryW((folder/h).c_str()); // only an empty one goes
    for (auto id:{FOLDERID_Programs,FOLDERID_Desktop}) for (auto* end:{L".lnk",L" Editor.lnk"}) fs::remove(place(id)/(wide(game)+end),ec);
    RegDeleteKeyW(HKEY_CURRENT_USER,key().c_str());
    fs::remove(folder/"uninstall.list",ec);
    fs::remove(folder/"setup.state",ec);
    // A program can not remove itself while it works: the command line does it a moment later
    wchar_t cmd[MAX_PATH]{};
    GetEnvironmentVariableW(L"ComSpec",cmd,MAX_PATH);
    auto line=L"\""+wstring(cmd)+L"\" /d /c \"ping -n 2 127.0.0.1 >nul & del /q \""+self.wstring()+L"\" & rd \""+folder.wstring()+L"\"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(cmd,line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,fs::temp_directory_path(ec).c_str(),&si,&pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    return 0;
}

// --- the window
enum { Where=10,Browse,Desktop,Go,Game,Editor,Ground };
HWND top,where_,browse_,desktop_,go_,game_,editor_,land_;
std::vector<HWND> before; // everything that is seen only before the installation
HFONT letters,big;
HBRUSH paper,field;
constexpr COLORREF Paper=RGB(30,31,34),Field=RGB(43,45,48),Ink=RGB(223,225,229),Quiet=RGB(140,143,150),Accent=RGB(232,234,238);
int dpi=96;
int px(int v) { return MulDiv(v,dpi,96); }
void refresh() { InvalidateRect(top,nullptr,TRUE); }
void finish(bool ok) {
    working=false;
    EnableWindow(go_,TRUE);
    SetWindowTextW(go_,ok?play?say(L"Play",L"Играть"):edit?say(L"Open the editor",L"Открыть редактор"):say(L"Close",L"Закрыть"):say(L"Install",L"Установить"));
    for (HWND h:before) ShowWindow(h,ok?SW_HIDE:SW_SHOW);
    if (!ok) remember();
    refresh();
}
void look() { wchar_t t[MAX_PATH]{}; GetWindowTextW(where_,t,MAX_PATH); folder=t; remember(); refresh(); }
LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    switch (m) {
    case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC: SetTextColor(HDC(a),Ink); SetBkColor(HDC(a),HWND(b)==where_?Field:Paper); return LRESULT(HWND(b)==where_?field:paper);
    case WM_DRAWITEM: {
        auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(b);
        const bool main=d->CtlID==Go,down=d->itemState&ODS_SELECTED,off=d->itemState&ODS_DISABLED;
        const HBRUSH h=CreateSolidBrush(main&&!off?(down?RGB(200,202,206):Accent):down?RGB(60,62,66):Field);
        FillRect(d->hDC,&d->rcItem,h);
        DeleteObject(h);
        wchar_t t[64];
        GetWindowTextW(d->hwndItem,t,64);
        SetBkMode(d->hDC,TRANSPARENT);
        SetTextColor(d->hDC,off?Quiet:main?RGB(24,25,27):Ink);
        SelectObject(d->hDC,letters);
        DrawTextW(d->hDC,t,-1,&d->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        return TRUE;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(w,&ps);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,Ink);
        SelectObject(dc,big);
        RECT r{px(32),px(26),px(528),px(76)};
        DrawTextW(dc,wide(game).c_str(),-1,&r,DT_SINGLELINE|DT_END_ELLIPSIS);
        SelectObject(dc,letters);
        SetTextColor(dc,Quiet);
        r={px(32),px(88),px(528),px(112)};
        wchar_t line[200];
        if (installed) wcscpy_s(line,play && edit?say(L"The game and the editor are installed",L"Игра и редактор установлены"):play?say(L"The game is installed",L"Игра установлена"):edit?say(L"The editor is installed",L"Редактор установлен"):say(L"The library is installed",L"Библиотека установлена"));
        else if (const int n=fetching;working && n) swprintf_s(line,say(L"Fetching part %d of %d. It can be stopped and goes on later",L"Скачивается часть %d из %d. Можно прервать и продолжить позже"),n,int(parts.size()));
        else if (!trouble.empty() && !working) wcsncpy_s(line,trouble.c_str(),_TRUNCATE);
        else if (!toWrite()) wcscpy_s(line,say(L"All of this is installed here",L"Всё выбранное здесь уже установлено"));
        else if (const auto n=toFetch()) swprintf_s(line,say(L"%.1f GB are needed, %.1f GB will be fetched",L"Нужно места: %.1f ГБ, скачается %.1f ГБ"),double(toWrite())/(1<<30)+.05,double(n)/(1<<30)+.05);
        else swprintf_s(line,say(L"%.1f GB are needed",L"Нужно места: %.1f ГБ"),double(toWrite())/(1<<30)+.05);
        DrawTextW(dc,line,-1,&r,DT_SINGLELINE|DT_END_ELLIPSIS);
        if (working || installed) {
            r={px(32),px(128),px(528),px(134)};
            FillRect(dc,&r,field);
            r.right=r.left+(r.right-r.left)*part/1000;
            const HBRUSH h=CreateSolidBrush(Accent);
            FillRect(dc,&r,h);
            DeleteObject(h);
        }
        EndPaint(w,&ps);
        return 0;
    }
    case WM_TIMER: if (working) { RECT r{0,px(80),px(560),px(140)}; InvalidateRect(w,&r,TRUE); } return 0;
    case WM_APP: finish(a); return 0;
    case WM_COMMAND:
        if (LOWORD(a)==Browse) {
            IFileOpenDialog* d=nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&d)))) {
                d->SetOptions(FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM);
                IShellItem* item=nullptr;
                wchar_t* p=nullptr;
                if (SUCCEEDED(d->Show(w)) && SUCCEEDED(d->GetResult(&item))) { if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&p))) { SetWindowTextW(where_,(fs::path(p)/wide(game)).c_str()); CoTaskMemFree(p); } item->Release(); }
                d->Release();
            }
        }
        if (LOWORD(a)==Where && HIWORD(a)==EN_CHANGE && !working && !installed) look();
        if (LOWORD(a)>=Game && LOWORD(a)<=Ground && !working) {
            play=Button_GetCheck(game_)==BST_CHECKED; edit=Button_GetCheck(editor_)==BST_CHECKED;
            EnableWindow(land_,edit);
            if (!edit) Button_SetCheck(land_,BST_UNCHECKED);
            land=Button_GetCheck(land_)==BST_CHECKED;
            trouble.clear();
            refresh();
        }
        if (LOWORD(a)==Go && installed && !play && !edit) DestroyWindow(w);
        else if (LOWORD(a)==Go && installed) { ShellExecuteW(nullptr,L"open",(play?folder/wide(program):folder/Studio).c_str(),nullptr,(play?folder:(folder/Studio).parent_path()).c_str(),SW_SHOW); DestroyWindow(w); }
        else if (LOWORD(a)==Go && !working) {
            wchar_t t[MAX_PATH]{};
            GetWindowTextW(where_,t,MAX_PATH);
            folder=t;
            trouble.clear(); stopped=false;
            working=true; part=0;
            const bool desktop=Button_GetCheck(desktop_)==BST_CHECKED;
            EnableWindow(go_,FALSE);
            for (HWND h:before) ShowWindow(h,SW_HIDE);
            refresh();
            std::thread([desktop] { CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED); const bool ok=install(desktop); CoUninitialize(); PostMessageW(top,WM_APP,ok,0); }).detach();
        }
        return 0;
    case WM_CLOSE: if (working) { stopped=true; Sleep(200); } DestroyWindow(w); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w,m,a,b);
}

int WINAPI wWinMain(HINSTANCE me,HINSTANCE,LPWSTR line,int) {
    wchar_t p[MAX_PATH*2]{};
    GetModuleFileNameW(nullptr,p,MAX_PATH*2);
    self=p;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    const wstring words=line;
    const auto has=[keys=L" "+words.substr(0,words.find(L"/D="))+L" "](const wchar_t* k) { return keys.find(L" "+wstring(k)+L" ")!=keys.npos; };
    silent=has(L"/S");
    if (has(L"/EN")) russian=false;
    if (has(L"/RU")) russian=true;
    if (!open()) return uninstall();
    if (has(L"/GAME") || has(L"/EDITOR") || has(L"/L")) play=has(L"/GAME");
    edit=has(L"/EDITOR"); land=edit && has(L"/LAND");
    folder=lie();
    if (const auto at=words.find(L"/D=");at!=words.npos) {
        auto to=words.substr(at+3);
        while (!to.empty() && (to.back()==L' ' || to.back()==L'"' || to.back()==L'\\')) to.pop_back();
        folder=to;
    }
    if (silent) {
        if (install(false)) return 0;
        // Whoever started it without a window gets the reason on the error stream
        const auto why=utf8(trouble)+"\n";
        DWORD n=0;
        WriteFile(GetStdHandle(STD_ERROR_HANDLE),why.data(),DWORD(why.size()),&n,nullptr);
        return 1;
    }
    dpi=GetDpiForSystem();
    letters=CreateFontW(-px(15),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    big=CreateFontW(-px(30),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    paper=CreateSolidBrush(Paper); field=CreateSolidBrush(Field);
    WNDCLASSW c{};
    c.lpfnWndProc=proc; c.hInstance=me; c.hbrBackground=paper; c.lpszClassName=L"ClairSetup"; c.hCursor=LoadCursorW(nullptr,IDC_ARROW); c.hIcon=LoadIconW(me,MAKEINTRESOURCEW(1));
    RegisterClassW(&c);
    const int more=choice()?84:0; // the choice of the game and the editor
    RECT r{0,0,px(560),px(290+more)};
    const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    const int w=r.right-r.left,h=r.bottom-r.top;
    top=CreateWindowW(c.lpszClassName,wide(game).c_str(),style,(GetSystemMetrics(SM_CXSCREEN)-w)/2,(GetSystemMetrics(SM_CYSCREEN)-h)/2,w,h,nullptr,nullptr,me,nullptr);
    BOOL dark=TRUE;
    DwmSetWindowAttribute(top,20,&dark,sizeof(dark));
    auto make=[&](const wchar_t* kind,const wchar_t* text,DWORD s,int x,int y,int cx,int cy,int id) { HWND q=CreateWindowW(kind,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|s,px(x),px(y),px(cx),px(cy),top,HMENU(INT_PTR(id)),me,nullptr); SendMessageW(q,WM_SETFONT,WPARAM(letters),0); return q; };
    auto tick=[&](const wchar_t* text,int x,int y,int id,bool on) {
        const HWND q=make(L"BUTTON",text,BS_AUTOCHECKBOX,x,y,500-x,24,id);
        SetWindowTheme(q,L"",L""); // the colours of this window, not of the theme
        Button_SetCheck(q,on?BST_CHECKED:BST_UNCHECKED);
        before.push_back(q);
        return q;
    };
    where_=make(L"EDIT",folder.c_str(),ES_AUTOHSCROLL,32,130,380,24,Where);
    browse_=make(L"BUTTON",say(L"Browse",L"Обзор"),BS_OWNERDRAW,424,126,104,32,Browse);
    before={where_,browse_};
    if (more) {
        game_=tick(say(L"The game",L"Игра"),32,174,Game,play);
        editor_=tick(say(L"The editor: change the world, make mods and games",L"Редактор: менять мир, делать моды и свои игры"),32,202,Editor,edit);
        land_=tick(say(L"Data for making the ground of the world anew",L"Данные, чтобы переделывать землю мира"),54,230,Ground,land);
        EnableWindow(land_,edit);
    }
    desktop_=tick(say(L"Shortcut on the desktop",L"Значок на рабочем столе"),32,174+more,Desktop,true);
    go_=make(L"BUTTON",say(L"Install",L"Установить"),BS_OWNERDRAW,372,226+more,156,38,Go);
    look();
    SetTimer(top,1,60,nullptr);
    ShowWindow(top,SW_SHOW);
    for (MSG m;GetMessageW(&m,nullptr,0,0)>0;) if (!IsDialogMessageW(top,&m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
