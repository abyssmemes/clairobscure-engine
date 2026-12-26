#include "stdafx.h"
#include "GammaTalk.h"
#include "../xrSound/GammaVoice.h"
#include "Level.h"
#include "Entity_alive.h"
#include "../xrCDB/xr_area.h"
#include <map>
#include <set>

namespace GammaTalk
{
int enabled = 1, open_microphone = 0;
float volume = 1, reach = 40, threshold = .012f;
char device[128] = "";
namespace
{
constexpr u32 Piece = 640; // 40 ms
bool held = false, listening = false, failed = false;
u32 tail = 0; // the end of a word is not cut
float mine = 0;
string128 used = "";
xr_vector<s16> ready;
struct State { s32 value = 0; s32 step = 0; };
State out;
std::set<u16> muted;
std::map<u16, u32> speakers;

const s16 steps[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
	253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
	4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const s8 moves[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
void follow(State& s, u8 code)
{
	const s32 step = steps[s.step];
	s32 d = step >> 3;
	if (code & 4) d += step;
	if (code & 2) d += step >> 1;
	if (code & 1) d += step >> 2;
	s.value = _min(32767, _max(-32768, s.value + (code & 8 ? -d : d)));
	s.step = _min(88, _max(0, s.step + moves[code & 7]));
}
u8 squeeze(State& s, s16 sample) // IMA ADPCM: four bits for a sample
{
	s32 d = sample - s.value, step = steps[s.step];
	u8 code = 0;
	if (d < 0) code = 8, d = -d;
	if (d >= step) code |= 4, d -= step;
	if (d >= step >> 1) code |= 2, d -= step >> 1;
	if (d >= step >> 2) code |= 1;
	follow(s, code);
	return code;
}

void feel_room()
{
	static u32 last = 0;
	static float size = 0, echo = 0;
	if (Device.dwTimeGlobal - last < 400) return;
	last = Device.dwTimeGlobal;
	// Walls around the one who listens: how far they are and how many sides are closed
	const Fvector from = Device.vCameraPosition;
	float sum = 0;
	int closed = 0;
	constexpr int Rays = 14;
	for (int i = 0; i < Rays; ++i)
	{
		const float y = 1.f - 2.f * (i + .5f) / Rays, r = _sqrt(1.f - y * y), a = i * 2.39996f;
		const Fvector dir = {r * _cos(a), y, r * _sin(a)};
		collide::rq_result hit;
		if (Level().ObjectSpace.RayPick(from, dir, 60.f, collide::rqtStatic, hit, nullptr)) sum += hit.range, ++closed;
	}
	const float shut = float(closed) / Rays, wide = closed ? sum / closed : 60.f;
	// Outside about half of the rays go to the sky
	const float want = clampr((shut - .72f) / .28f, 0.f, 1.f);
	size += (clampr(wide / 22.f, 0.f, 1.f) - size) * .5f;
	echo += (want * .55f - echo) * .5f;
	GammaVoice::room(size, echo);
}
}

void hold(bool on) { held = on; }
void mute(u16 body, bool on) { on ? (void)muted.insert(body) : (void)muted.erase(body); }

void frame(const std::function<void(const std::vector<u8>&)>& send)
{
	const bool want = enabled && (open_microphone || held || Device.dwTimeGlobal < tail);
	if (held) tail = Device.dwTimeGlobal + 250;
	if (xr_strcmp(used, device)) listening ? (void)GammaVoice::microphone(false, nullptr) : (void)0, listening = failed = false, xr_strcpy(used, device);
	if (want != listening && !(want && failed))
	{
		ready.clear(), out = State(), mine = 0;
		listening = want && GammaVoice::microphone(true, device);
		if (want && !listening) failed = true;
		if (!want) GammaVoice::microphone(false, nullptr);
	}
	if (!want) failed = false;
	if (listening)
	{
		s16 part[2048];
		while (const u32 n = GammaVoice::listen(part, 2048)) ready.insert(ready.end(), part, part + n);
		size_t at = 0;
		static u32 speaking = 0;
		for (; ready.size() - at >= Piece; at += Piece)
		{
			float sum = 0;
			for (u32 i = 0; i < Piece; ++i) sum += float(ready[at + i]) * ready[at + i];
			mine = _sqrt(sum / Piece) / 32768.f;
			if (mine > threshold) speaking = Device.dwTimeGlobal + 400;
			if (open_microphone && !held && Device.dwTimeGlobal > speaking) { mine = 0; continue; }
			std::vector<u8> piece(4 + Piece / 2);
			const s16 value = s16(out.value);
			memcpy(&piece[0], &value, 2);
			piece[2] = u8(out.step), piece[3] = 0;
			for (u32 i = 0; i < Piece; i += 2)
			{
				const u8 low = squeeze(out, ready[at + i]);
				piece[4 + i / 2] = u8(low | squeeze(out, ready[at + i + 1]) << 4);
			}
			send(piece);
		}
		ready.erase(ready.begin(), ready.begin() + at);
	}
	else mine = 0;

	for (auto i = speakers.begin(); i != speakers.end();)
	{
		CObject* o = Level().Objects.net_Find(i->first);
		if (!o || Device.dwTimeGlobal - i->second > 20000) { GammaVoice::drop(i->first); i = speakers.erase(i); continue; }
		Fvector head = o->Position();
		head.y += 1.6f;
		GammaVoice::place(i->first, head, muted.count(i->first) ? 0.f : volume * 1.6f, reach);
		++i;
	}
	if (!speakers.empty()) feel_room();
}
void heard(u16 body, const u8* data, size_t size)
{
	if (!enabled || muted.count(body) || size != 4 + Piece / 2 || data[2] > 88) return;
	State s;
	s16 value;
	memcpy(&value, data, 2);
	s.value = value, s.step = data[2];
	s16 sound[Piece];
	for (u32 i = 0; i < Piece; i += 2)
	{
		follow(s, data[4 + i / 2] & 15), sound[i] = s16(s.value);
		follow(s, data[4 + i / 2] >> 4), sound[i + 1] = s16(s.value);
	}
	speakers[body] = Device.dwTimeGlobal;
	GammaVoice::put(body, sound, Piece);
}
void gone(u16 body) { GammaVoice::drop(body), speakers.erase(body), muted.erase(body); }
void close()
{
	speakers.clear(), muted.clear(), ready.clear();
	held = listening = failed = false, tail = 0, mine = 0;
	GammaVoice::close();
}
float loud(u16 body) { return body == 0xffff ? mine : GammaVoice::level(body); }
}
