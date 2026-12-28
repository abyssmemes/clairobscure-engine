#pragma once
// The editor started by its icon has no project yet: the one that was open last, or the big world the first time, is
// prepared by tools/editor-project.ps1, which opens the editor again with it. Works with the PowerShell of Windows.
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <nlohmann/json.hpp>

namespace GammaSDK::Start {
namespace fs=std::filesystem;
inline fs::path program() { wchar_t path[1024]{}; GetModuleFileNameW(nullptr,path,1024); return path; }
inline std::wstring command(const fs::path& script,const std::wstring& arguments) {
    wchar_t windows[MAX_PATH]{};
    GetSystemDirectoryW(windows,MAX_PATH);
    return L"\""+(fs::path(windows)/"WindowsPowerShell"/"v1.0"/"powershell.exe").wstring()+L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \""+script.wstring()+L"\" "+arguments;
}
// The words of the script go to a file. Nothing when it did not start
inline HANDLE launch(const fs::path& script,const std::wstring& arguments,const fs::path& report) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    const HANDLE log=CreateFileW(report.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&inherit,CREATE_ALWAYS,0,nullptr);
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=si.hStdError=log;
    PROCESS_INFORMATION pi{};
    auto line=command(script,arguments);
    const BOOL begun=CreateProcessW(nullptr,line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);
    if (log!=INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!begun) return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
inline std::string contents(const fs::path& p) { std::ifstream in(p,std::ios::binary); return {std::istreambuf_iterator<char>(in),{}}; }
// Why the script has stopped, it says so in a line "failed: ..."
inline std::string reason(const fs::path& report) {
    std::istringstream in(contents(report));
    std::string why;
    for (std::string line;std::getline(in,line);) if (const auto at=line.find("failed: ");at!=line.npos) { why=line.substr(at+8); why.erase(why.find_last_not_of(" \r\t")+1); }
    return why;
}
inline bool world(const fs::path& project) {
    const auto j=nlohmann::json::parse(contents(project/"project.gamma.json"),nullptr,false);
    return j.is_object() && j.contains("world") && j["world"].is_boolean() && j["world"].get<bool>();
}
// Empty when the editor opens again by itself, otherwise what went wrong
inline std::string open() {
    std::error_code ec;
    const auto bin=program().parent_path(),root=fs::weakly_canonical(bin/".."/".."/".."/"..",ec);
    fs::path project;
    long long last=-1;
    const auto known=nlohmann::json::parse(contents(bin/"projects.json"),nullptr,false);
    if (known.is_array()) for (auto& e:known) if (e.is_object() && e.contains("path") && e["path"].is_string() && e.contains("when") && e["when"].is_number()) {
        const fs::path where=e["path"].get<std::string>();
        if (e["when"].get<long long>()>last && fs::exists(where/"project.gamma.json",ec)) { last=e["when"].get<long long>(); project=where; }
    }
    const bool fresh=project.empty();
    // An installed editor lies beside the world, the one that was built from the source keeps projects in .build
    if (fresh) project=fs::exists(root/".."/"world"/"gamedata",ec)?fs::weakly_canonical(root/".."/"projects"/"Zone",ec):root/".build"/"coe-world";
    const auto report=bin/"project.txt";
    const HANDLE process=launch(root/"tools"/"editor-project.ps1",L"-Project \""+project.wstring()+L"\""+(fresh || world(project)?L" -World":L"")+L" -Open",report);
    if (!process) return "PowerShell did not start";
    WaitForSingleObject(process,INFINITE);
    DWORD code=1;
    GetExitCodeProcess(process,&code);
    CloseHandle(process);
    if (!code) return {};
    const auto why=reason(report);
    return why.empty()?"The project can not be prepared, see "+report.string():why;
}
}
