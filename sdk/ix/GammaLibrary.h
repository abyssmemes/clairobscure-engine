#pragma once
#include "GammaAsset.h"
#include <fstream>

namespace GammaSDK {
// IX loads the archive version through its VFS. A project override is
// writable only while it still matches the contents that the tab opened.
class LibraryFile {
    std::vector<u8> original;
    fs::path file;
    fs::file_time_type stamp;
    bool local=false;
    bool matches() const {
        std::ifstream input(file,std::ios::binary|std::ios::ate);
        if (!input || input.tellg()!=std::streamoff(original.size())) return false;
        input.seekg(0);
        std::vector<u8> disk(original.size());
        return input.read((char*)disk.data(),disk.size()) && disk==original;
    }
public:
    bool open(const char* name,bool preferLocal=false) {
        string_path fn;
        FS.update_path(fn,"$game_data$",name);
        file=fn;
        std::error_code ec;
        local=fs::exists(file,ec);
        if (ec) return false;
        if (local) stamp=fs::last_write_time(file,ec);
        if (ec) return false;
        if (local && preferLocal) {
            const auto size=fs::file_size(file,ec);
            if (ec || !size || size>64*1024*1024) return false;
            original.resize(size_t(size));
            std::ifstream src(file,std::ios::binary);
            return bool(src.read((char*)original.data(),original.size()));
        }
        auto* stream=FS.r_open(fn);
        if (!stream) return false;
        if (stream->length()>0 && stream->length()<=64*1024*1024) {
            const auto* bytes=static_cast<const u8*>(stream->pointer());
            original.assign(bytes,bytes+stream->length());
        }
        FS.r_close(stream);
        return !original.empty() && (!local || matches());
    }
    IReader reader() { return IReader(original.data(),u32(original.size())); }
    bool commit(CMemoryWriter& data) {
        if (!data.size() || (local && !matches())) return false;
        std::error_code ec;
        fs::create_directories(file.parent_path(),ec);
        if (ec || !publish(file,data.pointer(),data.size(),local ? &stamp : nullptr)) return false;
        local=true;
        stamp=fs::last_write_time(file,ec);
        const auto* bytes=static_cast<const u8*>(data.pointer());
        original.assign(bytes,bytes+data.size());
        return !ec;
    }
};

// Rewrite one table only. Other chunks, including material pairs, shader
// matrices and constants, retain their byte contents and original order.
template<class Visit>
bool rewriteTable(IReader& source,CMemoryWriter& out,u32 section,Visit visit) {
    bool seen=false;
    while (source.elapsed()) {
        if (source.elapsed()<8) return false;
        const u32 type=source.r_u32(),size=source.r_u32();
        if (size>source.elapsed()) return false;
        if (type!=section) out.w_chunk(type,source.pointer(),size);
        else {
            if (seen) return false;
            seen=true;
            IReader table(source.pointer(),size);
            out.open_chunk(type);
            unsigned index=0;
            while (table.elapsed()) {
                if (table.elapsed()<8) return false;
                const u32 key=table.r_u32(),length=table.r_u32();
                if (length>table.elapsed() || (key&0x80000000)) return false;
                IReader row(table.pointer(),length);
                out.open_chunk(key);
                if (!visit(index++,row,out)) return false;
                out.close_chunk();
                table.advance(length);
            }
            out.close_chunk();
        }
        source.advance(size);
    }
    return seen;
}
}
