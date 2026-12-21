#pragma once
#include <rpc.h>
#include <cstring>
#pragma comment(lib, "Rpcrt4.lib")

namespace GammaSDK {
// Only the clipboard and group templates create new placements. Normal
// deserialization (including the undo stack) restores the saved identity.
inline thread_local unsigned instanceDepth = 0;
struct Instantiate {
    Instantiate() { ++instanceDepth; }
    Instantiate(const Instantiate&) = delete;
    Instantiate& operator=(const Instantiate&) = delete;
    ~Instantiate() { --instanceDepth; }
};

constexpr u32 placementChunk = 0xF909;
static_assert(sizeof(xrGUID) == sizeof(UUID));

inline bool parseId(xrGUID& id, const char* text) {
    UUID parsed{};
    if (!text || std::strlen(text) != 36 ||
        UuidFromStringA(reinterpret_cast<RPC_CSTR>(const_cast<char*>(text)), &parsed) != RPC_S_OK)
        return false;
    std::memcpy(&id, &parsed, sizeof(id));
    return id.g[0] || id.g[1];
}

inline bool readId(xrGUID& id, CInifile& ini, const char* section) {
    return instanceDepth || !ini.line_exist(section, "gamma_id") || parseId(id,ini.r_string(section,"gamma_id"));
}

inline bool readId(xrGUID& id, IReader& input) {
    if (instanceDepth) return true;
    const auto size = input.find_chunk(placementChunk);
    if (!size) return true; // pre-GRE stream
    if (size != sizeof(id)) return false;
    input.r(&id, sizeof(id));
    return id.g[0] || id.g[1];
}

inline void writeId(const xrGUID& id, CInifile& ini, const char* section) {
    char text[40];
    ini.w_string(section, "gamma_id", generate_guid(id, text, sizeof(text)));
}

inline void writeId(xrGUID id, IWriter& output) {
    output.w_chunk(placementChunk, &id, sizeof(id));
}
}
