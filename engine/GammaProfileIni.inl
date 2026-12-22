// ini_file_ex saves modified settings to the project, never to the physical
// file that supplied a VFS entry. Restrict the binding to that same LTX.
static bool GammaSaveProfileIni(CScriptIniFile* ini, LPCSTR requested)
{
    if (!FS.path_exist("$gre_gamma$") || !ini || !requested || !*requested ||
        !ini->fname() || !*ini->fname()) return false;
    char target[MAX_PATH], original[MAX_PATH], base[MAX_PATH];
    const DWORD n=GetFullPathNameA(requested,MAX_PATH,target,nullptr);
    const DWORD m=GetFullPathNameA(ini->fname(),MAX_PATH,original,nullptr);
    const DWORD root=GetFullPathNameA(FS.get_path("$game_config$")->m_Path,MAX_PATH,base,nullptr);
    if (!n || n>=MAX_PATH || !m || m>=MAX_PATH || !root || root>=MAX_PATH ||
        n<=root+4 || base[root-1]!='\\' || _strnicmp(target,base,root) ||
        _stricmp(target,original) || _stricmp(target+n-4,".ltx") ||
        strchr(target+root,':')) return false;

    // Do not follow links from the project into an installed mod.
    for (char* p=target+3; ; ++p) {
        if (*p && *p!='\\') continue;
        const char end=*p;
        *p=0;
        const DWORD flags=GetFileAttributesA(target);
        *p=end;
        if (flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        if (!end) {
            if (flags!=INVALID_FILE_ATTRIBUTES) {
                HANDLE file=CreateFileA(target,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
                    nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
                if (file==INVALID_HANDLE_VALUE)return false;
                BY_HANDLE_FILE_INFORMATION info{};
                const bool unique=GetFileInformationByHandle(file,&info) && info.nNumberOfLinks==1;
                CloseHandle(file);
                if(!unique)return false;
            }
            break;
        }
    }
    const bool saved=ini->save_as(target);
    if(wcsstr(GetCommandLineW(),L"--gre-gamma-world"))
        Msg("* GRE GAMMA ini save %s result=%d",target+root,int(saved));
    return saved;
}
