// Included in Xr_ini.cpp only for named, read-only runtime files.
#include "GammaLtx.h"

static bool GammaReadLayers(CInifile& ini, IReader& original, CInifile::allow_include_func_t allow)
{
    using namespace GammaLtx;
    Text filename=lower(ini.fname());
    if(filename.size()<5 || filename.substr(filename.size()-4)!=".ltx" || !FS.path_exist("$game_config$"))
        return false;
    string_path basePath;
    FS.update_path(basePath,"$game_config$","");
    Text base=lower(basePath);
    std::replace(filename.begin(),filename.end(),'/','\\');
    if(base.empty()||base.back()!='\\'||filename.compare(0,base.size(),base)!=0)return false;
    Text entry=resolve("",filename.substr(base.size()));
    if(entry.empty())return false;
    const auto slash=entry.rfind('/');
    const Text folder=entry.substr(0,slash+1),leaf=entry.substr(slash+1);
    auto mounted=[&](const Text& relative){
        Text full=base+relative;
        std::replace(full.begin(),full.end(),'/','\\');
        return full;
    };
    Text dir=mounted(folder);
    if(dir.size()>=sizeof(string_path))return false;
    const Text stem=lower(leaf.substr(0,leaf.size()-4));
    FS_FileSet files;
    FS.file_list(files,dir.c_str(),FS_ListFiles|FS_RootOnly,("mod_"+stem+"_*.ltx").c_str());
    const bool gamma=FS.path_exist("$gre_gamma$");
    if(!files.empty())FS.file_list(files,dir.c_str(),FS_ListFiles|FS_RootOnly,(stem+"_*.ltx").c_str());
    std::vector<Text> names;
    for(const auto& file:files)names.push_back(file.name.c_str());
    auto patches=companions(leaf,names);
    // Named profile configs can inherit or include masks without mod_*.ltx.
    if(patches.empty() && !gamma)return false;
    for(auto& patch:patches)patch=folder+patch;

    // Apply the same include filter to mods and their nested includes. Preserve
    // the initial reader position so the owning constructor alone closes it.
    auto read=[&](const Text& path,Text& bytes){
        const bool isRoot=path==entry;
        Text full=mounted(path);
        if(full.size()>=sizeof(string_path))return false;
        if(!isRoot&&allow&&!allow(full.c_str())){bytes.clear();return true;}
        IReader* file=isRoot?&original:FS.r_open(full.c_str());
        if(!file)return false;
        const size_t length=file->length();
        const bool valid=length<=64u*1024*1024;
        if(valid&&length)bytes.assign(static_cast<const char*>(file->pointer()),length);
        if(!isRoot)FS.r_close(file);
        return valid;
    };
    auto expand=[&](const Text& pattern,std::vector<Text>& matches){
        const auto pos=pattern.rfind('/');
        const Text sub=pattern.substr(0,pos+1),mask=pattern.substr(pos+1);
        const Text path=mounted(sub);
        if(path.size()>=sizeof(string_path)||sub.find_first_of("*?")!=Text::npos)return false;
        FS_FileSet found;
        FS.file_list(found,path.c_str(),FS_ListFiles|FS_RootOnly,mask.c_str());
        for(auto& match:found)matches.push_back(sub+match.name.c_str());
        return true;
    };
    Settings settings;
    Text error;
    std::vector<Text> skipped;
    Origins origins;
    const bool trace=!!strstr(Core.Params,"-gamma_dltx_trace");
    auto dependency=[](const Source& source,const Text& issue){
        Msg("DLTX GAMMA %s(%u) %s",source.path.c_str(),u32(source.line),issue.c_str());
    };
    if(!loadLayers(settings,entry,patches,read,error,trace?&origins:nullptr,&skipped,expand,
                   gamma?std::function<void(const Source&,const Text&)>(dependency):nullptr,
                   gamma?Inheritance::GammaProfile:Inheritance::Strict)){
        Debug.fatal(DEBUG_INFO,"DLTX %s: %s",ini.fname(),error.c_str());
        return true;
    }
    if(trace)for(auto& name:skipped)Msg("DLTX %s ignored missing [%s]",entry.c_str(),name.c_str());
    auto& sections=ini.sections();
    std::sort(settings.names.begin(),settings.names.end());
    sections.reserve(settings.names.size());
    for(const auto& name:settings.names){
        auto& src=settings.sections.at(name);
        auto* dest=xr_new<CInifile::Sect>();
        dest->Name=name.c_str();
        dest->Ordered_Data.reserve(src.order.size());
        for(auto& key:src.order){
            const auto& value=src.values.at(key);
            CInifile::Item item;
            item.first=key.c_str();
            item.second=value.empty()?nullptr:value.c_str();
            dest->Ordered_Data.push_back(item);
            if(trace){
                const auto& source=origins.at(name).at(key);
                Msg("DLTX [%s] %s <- %s(%u)",name.c_str(),key.c_str(),source.path.c_str(),u32(source.line));
            }
        }
        dest->Data=dest->Ordered_Data;
        std::sort(dest->Data.begin(),dest->Data.end(),[](const CInifile::Item& a,const CInifile::Item& b){
            return xr_strcmp(*a.first,*b.first)<0;
        });
        sections.push_back(dest);
    }
    return true;
}
