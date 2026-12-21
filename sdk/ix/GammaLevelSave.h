#pragma once
#include "GammaPublication.h"

namespace GammaSDK {
// Publish a complete part in its own directory. Never rename the previous
// file out of the way before IX finishes serializing the replacement.
inline bool levelFile(const char* name, CMemoryWriter& data) {
    const fs::path target(name);
    std::error_code ec;
    fs::create_directories(target.parent_path(),ec);
    if (ec || !data.size()) return false;
    const bool exists=fs::exists(target,ec);
    if (ec) return false;
    fs::file_time_type stamp;
    if (exists) stamp=fs::last_write_time(target,ec);
    if (!ec && publish(target,data.pointer(),data.size(),exists?&stamp:nullptr)) return true;
    Msg("! GRE failed to publish level file: %s",name);
    return false;
}
inline bool levelFile(const char* name, CInifile& ini) {
    CMemoryWriter bytes;
    ini.save_as(bytes,false);
    return levelFile(name,bytes);
}
}
