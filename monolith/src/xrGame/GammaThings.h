#pragma once
// One world for several people: things that lie on the ground, in boxes and on the dead, and the boxes themselves.
// The host has the true ones. A guest gets a copy of what is near; what a guest takes or puts down is asked of the host.
#include <string>
#include <vector>
class CGameObject;
class CSE_ALifeDynamicObject;
namespace GammaCoop
{
constexpr u16 Nobody = 0xffff;
using Bytes = std::vector<u8>;
struct Out
{
	Bytes b;
	Out(u8 kind) { b.push_back(kind); }
	template <class T> Out& put(const T& v) { const u8* p = reinterpret_cast<const u8*>(&v); b.insert(b.end(), p, p + sizeof(T)); return *this; }
	Out& text(const char* s) { const size_t n = s ? _min(xr_strlen(s), 4000) : 0; put(u16(n)); b.insert(b.end(), s, s + n); return *this; }
	Out& raw(const void* p, size_t n) { b.insert(b.end(), (const u8*)p, (const u8*)p + n); return *this; }
};
struct In
{
	const u8* at; size_t left; bool good = true;
	template <class T> T get() { T v{}; if (left < sizeof(T)) { good = false; left = 0; return v; } memcpy(&v, at, sizeof(T)); at += sizeof(T); left -= sizeof(T); return v; }
	std::string text() { return raw(get<u16>()); }
	std::string raw(size_t n) { if (left < n) { good = false; left = 0; return {}; } std::string s((const char*)at, n); at += n; left -= n; return s; }
	Fvector place() { Fvector v; v.x = get<float>(); v.y = get<float>(); v.z = get<float>(); if (!_valid(v)) { good = false; v.set(0, 0, 0); } return v; }
};

// Things and bodies come and go differently when they are in the scene
CSE_ALifeDynamicObject* let_in(CSE_ALifeDynamicObject* e);
void let_go(CSE_ALifeDynamicObject* e);

namespace Things
{
enum : u8 { Add = 'a', Gone = 'g', Take = 't', Put = 'p', Given = 'v', Lost = 'l' };
// How the rest of the game together is reached
struct World
{
	u16 (*here)(u16 theirs); // a body, living or dead
	u16 (*there)(u16 id);
	void (*send)(u32 peer, const Out& o);
};
extern World world;
void clear();
void forget(u32 peer);
void tell(u32 peer, const Fvector& near_to); // the host, now and then for each friend
u16 here(u16 host); // the number of a thing or a body of the host in this game and back
u16 there(u16 id);
void ask(); // a guest, a few times in a second
bool heard(u32 peer, u8 kind, In& r, bool host); // true: it was about things
}
}
