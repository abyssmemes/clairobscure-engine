#pragma once
#include "GammaGroupResource.h"
#include "GammaObjectCatalog.h"
#include <fswatcher/filewatch.hpp>
#include <condition_variable>

namespace GammaSDK {
// FileWatch runs callbacks on its own thread. Only paths cross into the
// editor. All IX reads, pointer changes and undo work happen between frames.
class Reimport {
    using Watch=filewatch::FileWatch<std::wstring>;
    std::mutex mutex;
    std::condition_variable notified;
    std::map<fs::path,ULONGLONG> pending;
    std::map<fs::path,fs::file_time_type> seen;
    std::unique_ptr<Watch> source,game;

    std::unique_ptr<Watch> startAt(const fs::path& root) {
        return std::make_unique<Watch>(root.wstring(),[this,root](const std::wstring& relative,filewatch::Event event){
            if (event==filewatch::Event::removed || event==filewatch::Event::renamed_old) {
                if (_wcsicmp(fs::path(relative).extension().c_str(),L".object")) return;
            }
            auto path=(root/relative).lexically_normal();
            const auto ext=path.extension().wstring();
            if (_wcsicmp(ext.c_str(),L".group") && _wcsicmp(ext.c_str(),L".grw") && _wcsicmp(ext.c_str(),L".grbp") && _wcsicmp(ext.c_str(),L".object") && !TextDocument::accepts(path)) return;
            std::lock_guard<std::mutex> guard(mutex);
            pending[path]=GetTickCount64()+180;
            notified.notify_one();
        });
    }
    static bool complete(const fs::path& file) {
        // A writer may still be appending chunks. Never feed an incomplete
        // object list to the native group reader (asserts on absent chunks).
        std::ifstream data(file,std::ios::binary|std::ios::ate);
        if (!data) return false;
        auto remaining=std::streamoff(data.tellg());
        data.seekg(0);
        bool version=false,objects=false,slots=false,reference=false;
        while (remaining>=8) {
            u32 header[2];
            if (!data.read(reinterpret_cast<char*>(header),8) || header[1]>remaining-8) return false;
            remaining-=8+header[1];
            switch (header[0]) {
            case 0: {
                u16 v=0;
                if (header[1]!=2 || !data.read(reinterpret_cast<char*>(&v),2) || v!=0x12) return false;
                version=true;
                continue;
            }
            case 1: objects=header[1]>8; break;
            case 4: reference=header[1]>0; break;
            case Prefab::slotsChunk: slots=header[1] && header[1]%sizeof(xrGUID)==0; break;
            }
            data.seekg(header[1],std::ios::cur);
        }
        return data.good() && !remaining && version && objects && slots && reference;
    }
public:
    void start() {
        const auto root=fs::current_path();
        source=startAt(root/"rawdata");
        game=startAt(root/"gamedata");
    }
    void stop() {
        source.reset();
        game.reset();
        pending.clear();
        seen.clear();
    }
    bool waitForPublication(const fs::path& target) {
        std::unique_lock<std::mutex> guard(mutex);
        return notified.wait_for(guard,std::chrono::seconds(3),[&](){
            for (auto& entry:pending) if (!_wcsicmp(entry.first.c_str(),target.c_str())) {
                entry.second=0;
                return true;
            }
            return false;
        });
    }
    template<typename Apply>
    unsigned drain(bool sceneReady,Apply apply) {
        std::vector<fs::path> ready;
        {
            std::lock_guard<std::mutex> guard(mutex);
            if (pending.empty()) return 0;
            const auto now=GetTickCount64();
            for (auto it=pending.begin();it!=pending.end();) {
                if (it->second>now || (!sceneReady && !_wcsicmp(it->first.extension().c_str(),L".group"))) {++it;continue;}
                ready.push_back(it->first);
                it=pending.erase(it);
            }
        }
        std::map<Prefab::Key,std::pair<fs::file_time_type,fs::path>> groups;
        for (const auto& path:ready) {
            std::error_code ec;
            if (!_wcsicmp(path.extension().c_str(),L".object")) { Models::invalidate(); continue; }
            auto file=fs::canonical(path,ec);
            if (ec || _wcsicmp(path.c_str(),file.c_str()) || !fs::is_regular_file(file,ec)) continue;
            auto time=fs::last_write_time(file,ec);
            if (ec) continue;
            if (auto it=seen.find(file);it!=seen.end() && it->second==time) continue;
            seen[file]=time;
            if (_wcsicmp(file.extension().c_str(),L".group")) {
                apply(file,time);
                continue;
            }
            fs::path rel;
            if (!Prefab::local(Prefab::library(),file,rel) || !complete(file)) continue;
            const auto id=Prefab::key(Prefab::identity(file));
            if (id!=Prefab::Key{}) groups[id]={time,rel.replace_extension()};
        }
        if (groups.empty()) return 0;
        ObjectList targets;
        for (auto* base:Scene->ListObj(OBJCLASS_GROUP)) {
            auto* obj=static_cast<CGroupObject*>(base);
            const auto entry=groups.find(Prefab::key(obj->GammaSource));
            if (entry==groups.end()) continue;
            const auto& [time,name]=entry->second;
            if (time!=obj->GammaRevision || !obj->RefCompare(name.string().c_str())) targets.push_back(obj);
        }
        if (targets.empty()) return 0;
        FS.rescan_path(Prefab::library().string().c_str(),true);
        const auto count=Prefab::reload(targets);
        Msg("GRE reimport: updated %u of %u group instances",count,unsigned(targets.size()));
        return count;
    }
};
inline Reimport reimport;
}