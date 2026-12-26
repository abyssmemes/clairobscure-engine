// The installer of a finished game. The editor writes the files of the game to the end of this program (GammaSetup.h), so
// the author gives one file away. Without files at its end it is the uninstaller. It needs no rights of an administrator.
// /S installs without a window, /D=<folder> as the last word says where.
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"dwmapi.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"uuid.lib")
namespace fs=std::filesystem;
using std::wstring;

struct File { std::string name; unsigned long long at=0,size=0; unsigned crc=0; };
std::vector<File> files;
std::string game,program; // the name of the game and its .exe
fs::path self,data,folder;
unsigned long long whole=0;
std::atomic<int> part{0};
std::atomic<bool> stopped{false};
wstring trouble;
bool silent=false,installed=false,working=false;
const bool russian=PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_RUSSIAN;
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
    if (!take(in.h,size.QuadPart-24,foot,24) || memcmp(foot,"COESETUP",8) || foot[1]+foot[2]+24!=(unsigned long long)size.QuadPart || foot[2]>1<<28) return false;
    std::string t(size_t(foot[2]),0);
    if (!take(in.h,foot[1],t.data(),t.size())) return false;
    size_t p=0;
    bool good=true;
    auto word=[&](void* to,size_t n) { if (p+n>t.size()) { good=false; memset(to,0,n); return; } memcpy(to,&t[p],n); p+=n; };
    auto text=[&] { unsigned short n; word(&n,2); std::string s(n,0); word(s.data(),n); return s; };
    game=text(); program=text();
    const auto beside=text();
    data=beside.empty()?self:self.parent_path()/wide(beside);
    unsigned count;
    word(&count,4);
    for (unsigned i=0;good && i<count;++i) { File f; f.name=text(); word(&f.at,8); word(&f.size,8); word(&f.crc,4); whole+=f.size; files.push_back(std::move(f)); }
    return good;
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
    unsigned long long there=0;
    for (auto& f:files) { const auto n=fs::file_size(folder/wide(f.name),ec); if (!ec) there+=n; }
    if (room.QuadPart+there<whole+(256ull<<20)) { trouble=say(L"Not enough room on this disk",L"На этом диске не хватает места"); return false; }
    Handle in(reads(data));
    if (!in.ok()) { trouble=wstring(say(L"There is no file ",L"Нет файла "))+data.filename().wstring(); return false; }
    std::string list;
    for (auto& f:files) list+=f.name+"\n";
    {
        Handle out(CreateFileW((folder/"uninstall.list").c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr));
        const auto text=game+"\n"+list;
        DWORD n=0;
        if (!out.ok() || !WriteFile(out.h,text.data(),DWORD(text.size()),&n,nullptr)) { trouble=say(L"This folder can not be written",L"В эту папку нельзя записать"); return false; }
    }
    std::vector<unsigned char> block(8<<20);
    unsigned long long done=0;
    for (auto& f:files) {
        const fs::path inner=wide(f.name);
        if (inner.is_absolute() || f.name.find("..")!=std::string::npos || f.name.find(':')!=std::string::npos) { trouble=L"?"; return false; }
        const auto to=folder/inner;
        // Settings of the player stay as they are when the game is installed again
        const bool mine=f.name.rfind("appdata",0)==0 && fs::exists(to,ec);
        fs::create_directories(to.parent_path(),ec);
        Handle out(mine?INVALID_HANDLE_VALUE:CreateFileW(to.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr));
        if (!mine && !out.ok()) { trouble=wstring(say(L"Can not write ",L"Не записывается "))+inner.wstring(); return false; }
        unsigned sum=0;
        for (unsigned long long at=0;at<f.size;) {
            if (stopped) { trouble=say(L"Stopped",L"Остановлено"); return false; }
            const auto n=std::min<unsigned long long>(block.size(),f.size-at);
            if (!take(in.h,f.at+at,block.data(),n)) { trouble=say(L"The installer is damaged",L"Установщик повреждён"); return false; }
            sum=crc(sum,block.data(),size_t(n));
            DWORD w=0;
            if (out.ok() && (!WriteFile(out.h,block.data(),DWORD(n),&w,nullptr) || w!=n)) { trouble=say(L"The disk did not take a file",L"Диск не принял файл"); return false; }
            at+=n; done+=n;
            part=int(done*1000/std::max<unsigned long long>(1,whole));
        }
        if (sum!=f.crc) { trouble=say(L"The installer is damaged",L"Установщик повреждён"); return false; }
    }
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
    const auto exe=folder/wide(program);
    link(place(FOLDERID_Programs)/(wide(game)+L".lnk"),exe);
    if (desktop) link(place(FOLDERID_Desktop)/(wide(game)+L".lnk"),exe);
    HKEY k;
    if (!RegCreateKeyExW(HKEY_CURRENT_USER,key().c_str(),0,nullptr,0,KEY_WRITE,nullptr,&k,nullptr)) {
        auto put=[&](const wchar_t* n,const wstring& v) { RegSetValueExW(k,n,0,REG_SZ,reinterpret_cast<const BYTE*>(v.c_str()),DWORD((v.size()+1)*2)); };
        put(L"DisplayName",wide(game));
        put(L"DisplayIcon",exe.wstring());
        put(L"InstallLocation",folder.wstring());
        put(L"UninstallString",L"\""+(folder/"uninstall.exe").wstring()+L"\"");
        const DWORD kb=DWORD(whole>>10),one=1;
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
    const auto saves=folder/"appdata";
    for (auto own:{"logs","shaders_cache","gre_sounds.bin","small_textures.bin","loading_time.ltx"}) fs::remove_all(saves/own,ec); // made by the game itself, not by the player
    RemoveDirectoryW(saves.c_str());
    if (fs::exists(saves,ec) && !fs::is_empty(saves,ec) && !silent && MessageBoxW(nullptr,say(L"Remove saved games and settings too?",L"Удалить также сохранения и настройки?"),wide(game).c_str(),MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES) fs::remove_all(saves,ec);
    std::sort(homes.begin(),homes.end(),[](auto& a,auto& b) { return a.native().size()>b.native().size(); });
    homes.erase(std::unique(homes.begin(),homes.end()),homes.end());
    for (auto& h:homes) RemoveDirectoryW((folder/h).c_str()); // only an empty one goes
    for (auto id:{FOLDERID_Programs,FOLDERID_Desktop}) fs::remove(place(id)/(wide(game)+L".lnk"),ec);
    RegDeleteKeyW(HKEY_CURRENT_USER,key().c_str());
    fs::remove(folder/"uninstall.list",ec);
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
enum { Where=10,Browse,Desktop,Go,Again=1 };
HWND top,where_,browse_,desktop_,go_;
HFONT letters,big;
HBRUSH paper,field;
constexpr COLORREF Paper=RGB(30,31,34),Field=RGB(43,45,48),Ink=RGB(223,225,229),Quiet=RGB(140,143,150),Accent=RGB(232,234,238);
int dpi=96;
int px(int v) { return MulDiv(v,dpi,96); }
void refresh() { InvalidateRect(top,nullptr,TRUE); }
void finish(bool ok) {
    working=false;
    EnableWindow(go_,TRUE);
    SetWindowTextW(go_,ok?say(L"Play",L"Играть"):say(L"Install",L"Установить"));
    for (HWND h:{where_,browse_,desktop_}) { EnableWindow(h,!ok); ShowWindow(h,ok?SW_HIDE:SW_SHOW); }
    refresh();
}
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
        if (installed) wcscpy_s(line,say(L"The game is installed",L"Игра установлена"));
        else if (!trouble.empty() && !working) wcsncpy_s(line,trouble.c_str(),_TRUNCATE);
        else swprintf_s(line,say(L"%.1f GB are needed",L"Нужно места: %.1f ГБ"),double(whole)/(1<<30)+.05);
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
        if (LOWORD(a)==Go && installed) { ShellExecuteW(nullptr,L"open",(folder/wide(program)).c_str(),nullptr,folder.c_str(),SW_SHOW); DestroyWindow(w); }
        else if (LOWORD(a)==Go && !working) {
            wchar_t t[MAX_PATH]{};
            GetWindowTextW(where_,t,MAX_PATH);
            folder=t;
            trouble.clear();
            working=true; part=0;
            const bool desktop=Button_GetCheck(desktop_)==BST_CHECKED;
            EnableWindow(go_,FALSE);
            for (HWND h:{where_,browse_,desktop_}) ShowWindow(h,SW_HIDE);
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
    silent=words.rfind(L"/S",0)==0;
    if (!open()) return uninstall();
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
    RECT r{0,0,px(560),px(290)};
    const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    const int w=r.right-r.left,h=r.bottom-r.top;
    top=CreateWindowW(c.lpszClassName,wide(game).c_str(),style,(GetSystemMetrics(SM_CXSCREEN)-w)/2,(GetSystemMetrics(SM_CYSCREEN)-h)/2,w,h,nullptr,nullptr,me,nullptr);
    BOOL dark=TRUE;
    DwmSetWindowAttribute(top,20,&dark,sizeof(dark));
    auto make=[&](const wchar_t* kind,const wchar_t* text,DWORD s,int x,int y,int cx,int cy,int id) { HWND q=CreateWindowW(kind,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|s,px(x),px(y),px(cx),px(cy),top,HMENU(INT_PTR(id)),me,nullptr); SendMessageW(q,WM_SETFONT,WPARAM(letters),0); return q; };
    where_=make(L"EDIT",folder.c_str(),ES_AUTOHSCROLL,32,130,380,24,Where);
    browse_=make(L"BUTTON",say(L"Browse",L"Обзор"),BS_OWNERDRAW,424,126,104,32,Browse);
    desktop_=make(L"BUTTON",L"",BS_AUTOCHECKBOX,32,177,18,18,Desktop);
    HWND label=make(L"STATIC",say(L"Shortcut on the desktop",L"Значок на рабочем столе"),SS_NOTIFY,56,175,360,24,0);
    (void)label;
    Button_SetCheck(desktop_,BST_CHECKED);
    go_=make(L"BUTTON",say(L"Install",L"Установить"),BS_OWNERDRAW,388,226,140,38,Go);
    SetTimer(top,1,60,nullptr);
    ShowWindow(top,SW_SHOW);
    for (MSG m;GetMessageW(&m,nullptr,0,0)>0;) if (!IsDialogMessageW(top,&m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
