// Read-only check of the audited MO2 layer order. Use the same archive
// decoder and DLTX evaluator as the engine, without executing profile Lua.
#include "../engine/GammaDatabase.cpp"
#include "../engine/GammaLtx.h"
#include <iostream>
#include <map>
#define NOMINMAX
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib,"shlwapi.lib")

using namespace GammaCore;
using namespace GammaLtx;
struct Input { fs::path file; unsigned layer; };
int auditProfile(bool (*checkIni)(const char*,const GammaLtx::Settings&),
                 bool (*checkFile)(const char*,const char*,size_t)) try {
    Text folderName;
    if(!std::getline(std::cin,folderName))return 1;
    const auto root=fs::u8path(folderName);
    std::map<unsigned,fs::path> paths;
    std::map<Text,Input> files,archives;
    auto collect=[&](const fs::path& layer,const fs::path& dir,unsigned id,bool packed){
        const auto folder=layer/dir;
        if(!fs::is_directory(folder))return;
        for(const auto& item:fs::recursive_directory_iterator(folder)){
            if(!item.is_regular_file())continue;
            auto key=normalize(item.path().lexically_relative(folder).u8string());
            auto ext=lower(item.path().extension().u8string());
            if(packed){
                if(ext.substr(0,3)==".db" && ext.find_first_not_of("0123456789",3)==Text::npos)
                    archives.emplace(normalize(item.path().lexically_relative(layer).u8string()),Input{item.path(),id});
            }else if(ext==".ltx")files.emplace(key,Input{item.path(),id});
        }
    };
    auto mount=[&](const fs::path& path,unsigned id){
        collect(path,"gamedata/configs",id,false);
        collect(path,"db",id,true);
        collect(path,"gamedata/db",id,true);
    };
    mount(root/"Gamma"/"overwrite",0);
    Text line;
    while(std::getline(std::cin,line)){
        if(line=="--shaders")break;
        const auto sep=line.find('|');
        if(sep==Text::npos)return 1;
        const auto name=fs::u8path(line.substr(sep+1));
        if(name.has_parent_path()||name=="."||name=="..")return 1;
        auto path=name=="Anomaly base"?root/"Anomaly":root/"Gamma"/"mods"/name;
        if(!fs::is_directory(path))throw std::runtime_error("absent layer "+line);
        const unsigned id=std::stoul(line.substr(0,sep));
        paths.emplace(id,path);
        mount(path,id);
    }
    Database db;
    std::vector<unsigned> archiveLayers;
    for(auto& item:archives){
        db.mount(item.second.file);
        if(db.archives.size()>archiveLayers.size())archiveLayers.push_back(item.second.layer);
    }
    for(const auto& item:db.records){
        const auto& key=item.first;
        if(key.size()>12&&key.substr(0,8)=="configs/"&&key.substr(key.size()-4)==".ltx")
            files.emplace(key.substr(8),Input{{},archiveLayers.at(item.second.archive)});
    }
    unsigned shaders=0,packedShaders=0,scripts=0,packedScripts=0,emptyScripts=0;
    while(std::getline(std::cin,line)){
        const auto sep=line.find('|');
        if(sep==Text::npos)return 1;
        const auto key=line.substr(sep+1);
        const bool script=key.compare(0,8,"scripts/")==0;
        if((!script && key.compare(0,11,"shaders/r3/")!=0)||key.find("..")!=Text::npos||key.find_first_of(":\\")!=Text::npos)return 1;
        const auto layer=std::stoul(line.substr(0,sep));
        const auto file=paths.at(layer)/"gamedata"/fs::u8path(key);
        Text bytes;
        if(fs::is_regular_file(file)){
            bytes.resize(static_cast<size_t>(fs::file_size(file)));
            if(!std::ifstream(file,std::ios::binary).read(bytes.data(),bytes.size()))return 1;
        }else{
            if(layer!=paths.rbegin()->first || !db.find(key.c_str()))throw std::runtime_error("missing profile file "+key);
            bytes.resize(file_size(&db,key.c_str()));
            if(!read_file(&db,key.c_str(),reinterpret_cast<Byte*>(bytes.data()),bytes.size()))return 1;
            if(script)++packedScripts;
            else ++packedShaders;
        }
        if(!checkFile(key.c_str(),bytes.data(),bytes.size()))
            throw std::runtime_error("VFS mismatch at "+key+" layer "+std::to_string(layer));
        if(script){
            if(key=="scripts/_g.script" && bytes.find("function start_game_callback(")==Text::npos)
                throw std::runtime_error("_G missing A-Life callback");
            if(bytes.empty())++emptyScripts;
            ++scripts;
            continue;
        }
        ++shaders;
    }
    std::cout<<"R3 byte matches="<<shaders<<" packed="<<packedShaders<<std::endl;
    std::cout<<"Lua byte matches="<<scripts<<" packed="<<packedScripts<<" empty="<<emptyScripts<<std::endl;
    if(!packedShaders || shaders<=packedShaders || !packedScripts || scripts<=packedScripts)return 1;
    std::vector<Text> siblings;
    for(const auto& item:files)if(item.first.find('/')==Text::npos)siblings.push_back(item.first);
    auto patches=companions("system.ltx",siblings);
    std::cout<<"Profile LTX="<<files.size()<<" system patches="<<patches.size()<<" archives="<<db.archives.size()<<std::endl;
    if(patches.empty()||!db.find("configs/system.ltx"))return 1;
    auto read=[&](const Text& path,Text& out){
        auto it=files.find(lower(path));
        if(it==files.end())return false;
        const auto& file=it->second.file;
        if(file.empty()){
            auto key="configs/"+it->first;
            auto size=file_size(&db,key.c_str());
            if(size>64u*1024*1024)return false;
            out.resize(size);
            return read_file(&db,key.c_str(),reinterpret_cast<Byte*>(out.data()),size);
        }
        const auto n=fs::file_size(file);
        if(n>64u*1024*1024)return false;
        out.resize(size_t(n));
        return bool(std::ifstream(file,std::ios::binary).read(out.data(),n));
    };
    auto expand=[&](const Text& path,std::vector<Text>& results){
        auto mask=lower(path);
        auto start=mask.find_last_of('/')+1;
        auto dir=mask.substr(0,start);
        if(dir.find_first_of("*?")!=Text::npos)return false;
        for(auto it=files.lower_bound(dir);it!=files.end()&&it->first.compare(0,start,dir)==0;++it)
            if(it->first.find('/',start)==Text::npos&&PathMatchSpecA(it->first.c_str()+start,mask.c_str()+start))
                results.push_back(it->first);
        return true;
    };
    // Verify an independent, known-good entry through the same MO2 mount
    // before attempting the global inheritance graph.
    const Text folder="items/items/";
    std::vector<Text> items;
    for(const auto& item:files)if(item.first.compare(0,folder.size(),folder)==0)
        items.push_back(item.first.substr(folder.size()));
    auto animations=companions("animations_settings.ltx",items);
    for(auto& path:animations)path=folder+path;
    Settings fdda;
    Text error;
    if(!loadLayers(fdda,folder+"animations_settings.ltx",animations,read,error,nullptr,nullptr,expand))
        throw std::runtime_error(error);
    auto sound=fdda.lookup("flask","snd");
    if(!sound||*sound!="interface\\item_usage\\new_drink_flask")
        throw std::runtime_error("unexpected FDDA layer precedence");
    if(!checkIni("items\\items\\animations_settings.ltx",fdda))return 1;
    std::cout<<"Profile FDDA sections="<<fdda.names.size()<<std::endl;
    Settings result;
    std::vector<Text> skipped;
    size_t count=0;
    auto report=[&](const Source& source,const Text& message){
        ++count;
        std::cout<<"Layer "<<files.at(lower(source.path)).layer<<" "<<source.path<<"("<<source.line<<") "<<message<<'\n';
    };
    if(!loadLayers(result,"system.ltx",patches,read,error,nullptr,&skipped,expand,report,Inheritance::GammaProfile)){
        std::cerr<<error<<'\n';
        return 2;
    }
    if(!checkIni("system.ltx",result))return 1;
    std::cout<<"Inheritance diagnostics="<<count<<'\n';
    std::cout<<"Resolved sections="<<result.names.size()<<" skipped optional overrides="<<skipped.size()<<'\n';
    return 0;
}catch(const std::exception& error){
    std::cerr<<"Profile input: "<<error.what()<<'\n';
    return 1;
}
