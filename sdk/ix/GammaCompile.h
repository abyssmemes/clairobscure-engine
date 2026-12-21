#pragma once
// Use CLevelTool's existing process slot, tick and exclusion with PIE.
#include <filesystem>
bool CLevelTool::GammaCompile(const char* mode,const char* region) {
    if (IsCompilerRunning() || IsGameRunning() || !region || !*region) return false;
    string_path tool,worker,archive;
    FS.update_path(tool,"$gre_forge$","xrf-cli.exe");
    FS.update_path(worker,"$gre_runtime$","GammaCook.exe");
    FS.update_path(archive,"$gre_archives$","");
    namespace fs=std::filesystem;
    auto base=fs::path(archive).parent_path();
    if (base.filename()=="resources") base=base.parent_path();
    const auto exe=fs::path(worker).wstring();
    auto command=L"\""+exe+L"\" "+fs::path(mode).wstring()+L" "+fs::path(region).wstring()+
        L" \""+fs::path(tool).wstring()+L"\" \""+base.wstring()+L"\" --editor";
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
