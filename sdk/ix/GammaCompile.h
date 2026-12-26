#pragma once
// Use CLevelTool's existing process slot, tick and exclusion with PIE.
#include <filesystem>
#include <fstream>
#include "GammaThings.h"
bool CLevelTool::GammaCompile(const char* mode,const char* region) {
    if (IsCompilerRunning() || IsGameRunning() || !region || !*region) return false;
    string_path tool,worker;
    FS.update_path(tool,"$gre_forge$","xrf-cli.exe");
    FS.update_path(worker,"$gre_runtime$","GammaCook.exe");
    namespace fs=std::filesystem;
    const auto exe=fs::path(worker).wstring();
    {
        // The compiler knows the things of Call of Pripyat only, people and things of the project are listed for it
        std::error_code ec;
        fs::create_directories("cache",ec);
        std::ofstream out("cache/sections.txt",std::ios::binary|std::ios::trunc);
        for (auto& s:pSettings->sections()) if (const auto kind=GammaSDK::Things::value(s,"class");!kind.empty()) out<<s.Name.c_str()<<' '<<kind<<'\n';
    }
    auto command=L"\""+exe+L"\" "+fs::path(mode).wstring()+L" "+fs::path(region).wstring()+
        L" \""+fs::path(tool).wstring()+L"\" gre.mounts.ltx --editor";
    STARTUPINFOW si{};
    si.cb=sizeof(si);
    si.dwFlags=STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE;
    m_CompilerProcess={};
    if (!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
        nullptr,nullptr,&si,&m_CompilerProcess)) {
        Msg("! GRE compile: worker error=%u",unsigned(GetLastError()));
        return false;
    }
    GammaStatus=STILL_ACTIVE;
    Msg("GRE compile: started %s %s",mode,region);
    return true;
}
