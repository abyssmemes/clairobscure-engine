// Packs a release with the code of the editor (sdk/ix/GammaSetup.h):
// pack <ClairSetup.exe> <out.exe> <name> <program> <address of the parts or -> <cores> <group>=<folder>[><folder in the game>] ...
// The address may end with a bar and the folder of this release: https://host/download/|v2/
// old=<installer.exe>|v1/ takes the first group of an older installer, its parts stay where they are
#include "../../sdk/ix/GammaSetup.h"
#include <cstdio>
int wmain(int n,wchar_t** a) {
    if (n<8) { puts("pack <stub> <out.exe> <name> <program> <address|-> <cores> <group>=<folder>[><inside>] ..."); return 2; }
    auto utf8=[](const wchar_t* w) { const auto s=std::filesystem::path(w).u8string(); return std::string(s.begin(),s.end()); };
    GammaSDK::Setup::Order o;
    o.name=utf8(a[3]); o.program=utf8(a[4]);
    if (wcscmp(a[5],L"-")) { o.source=utf8(a[5]); o.beside=true; if (const auto bar=o.source.find('|');bar!=o.source.npos) { o.folder=o.source.substr(bar+1); o.source.resize(bar); } }
    o.cores=unsigned(_wtoi(a[6]));
    for (int i=7;i<n;++i) {
        std::wstring s=a[i];
        const auto e=s.find(L'='),g=s.find(L'>',e==s.npos?0:e);
        if (e==s.npos) { puts("a group is name=folder"); return 2; }
        if (s.rfind(L"old=",0)==0) { const auto bar=s.find(L'|'); if (bar==s.npos || !GammaSDK::Setup::former(s.substr(4,bar-4),utf8(s.substr(bar+1).c_str()),o.old)) { puts("the old installer can not be read"); return 2; } continue; }
        o.groups.push_back({utf8(s.substr(0,e).c_str()),s.substr(e+1,g==s.npos?g:g-e-1),g==s.npos?"":utf8(s.substr(g+1).c_str())});
    }
    std::atomic<int> percent{0};
    std::atomic<bool> end{false};
    std::thread tell([&] { for (int was=-1;!end;Sleep(500)) if (percent!=was) { was=percent; printf("%d%%\n",was); fflush(stdout); } });
    const auto why=GammaSDK::Setup::make(a[1],o,a[2],percent);
    end=true; tell.join();
    puts(why.empty()?"done":why.c_str());
    return why.empty()?0:1;
}
