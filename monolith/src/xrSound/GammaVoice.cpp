#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_CoreA.h"
#include "GammaVoice.h"

namespace GammaVoice
{
namespace
{
enum
{
	DirectFilter = 0x20005, SendFilter = 0x20006, FilterType = 0x8001, LowPass = 1, LowGain = 1, LowHigh = 2,
	EffectType = 0x8001, Reverb = 1, ReverbGain = 3, ReverbHigh = 4, ReverbDecay = 5, ReverbReflections = 7, ReverbReflectionsDelay = 8, ReverbLate = 9, ReverbLateDelay = 10,
	SlotEffect = 1, SlotGain = 2
};
typedef void (AL_APIENTRY *Make)(ALsizei, ALuint*);
typedef void (AL_APIENTRY *SetI)(ALuint, ALenum, ALint);
typedef void (AL_APIENTRY *SetF)(ALuint, ALenum, ALfloat);
Make makeFilters, makeEffects, makeSlots, dropFilters, dropEffects, dropSlots;
SetI filterI, effectI, slotI;
SetF filterF, effectF, slotF;
template <class T> bool take(T& f, LPCSTR name) { f = (T)alGetProcAddress(name); return f != nullptr; }

struct Speaker
{
	ALuint source = 0, filter = 0;
	xr_vector<ALuint> spare;
	float wall = 1, level = 0;
	u32 last = 0, looked = 0, buffers = 0;
};
xr_map<u32, Speaker> speakers;
ALCdevice* ear = nullptr;
int effects = -1; // not asked yet
ALuint slot = 0, effect = 0;
float size_now = -1, echo_now = -1;

bool ready()
{
	if (!alcGetCurrentContext()) return false;
	if (effects < 0)
	{
		effects = take(makeFilters, "alGenFilters") && take(dropFilters, "alDeleteFilters") && take(filterI, "alFilteri") && take(filterF, "alFilterf") &&
			take(makeEffects, "alGenEffects") && take(dropEffects, "alDeleteEffects") && take(effectI, "alEffecti") && take(effectF, "alEffectf") &&
			take(makeSlots, "alGenAuxiliaryEffectSlots") && take(dropSlots, "alDeleteAuxiliaryEffectSlots") &&
			take(slotI, "alAuxiliaryEffectSloti") && take(slotF, "alAuxiliaryEffectSlotf");
		if (effects)
		{
			alGetError();
			makeSlots(1, &slot);
			makeEffects(1, &effect);
			if (alGetError() != AL_NO_ERROR) slot = 0;
			else effectI(effect, EffectType, Reverb);
		}
	}
	return true;
}
}

void microphones(xr_vector<xr_string>& names)
{
	names.clear();
	if (const ALCchar* s = alcGetString(nullptr, ALC_CAPTURE_DEVICE_SPECIFIER)) for (; *s; s += xr_strlen(s) + 1) names.push_back(s);
}
bool microphone(bool on, LPCSTR device)
{
	if (ear) { alcCaptureStop(ear); alcCaptureCloseDevice(ear); ear = nullptr; }
	if (!on) return true;
	const bool chosen = device && *device && xr_strcmp(device, "usual");
	if (chosen) ear = alcCaptureOpenDevice(device, Rate, AL_FORMAT_MONO16, Rate / 2);
	if (!ear) ear = alcCaptureOpenDevice(nullptr, Rate, AL_FORMAT_MONO16, Rate / 2);
	if (!ear) { Msg("! GRE voice: there is no microphone"); return false; }
	alcCaptureStart(ear);
	return true;
}
u32 listen(s16* to, u32 most)
{
	if (!ear) return 0;
	ALCint have = 0;
	alcGetIntegerv(ear, ALC_CAPTURE_SAMPLES, 1, &have);
	const u32 n = _min(u32(_max(have, 0)), most);
	if (n) alcCaptureSamples(ear, to, n);
	return n;
}

void put(u32 who, const s16* sound, u32 count)
{
	if (!count || !ready()) return;
	Speaker& s = speakers[who];
	alGetError();
	if (!s.source)
	{
		alGenSources(1, &s.source);
		if (alGetError() != AL_NO_ERROR) { s.source = 0; return; }
		if (effects) makeFilters(1, &s.filter), filterI(s.filter, FilterType, LowPass);
	}
	ALint done = 0;
	alGetSourcei(s.source, AL_BUFFERS_PROCESSED, &done);
	while (done-- > 0) { ALuint b = 0; alSourceUnqueueBuffers(s.source, 1, &b); s.spare.push_back(b); }
	ALint waiting = 0, state = 0;
	alGetSourcei(s.source, AL_BUFFERS_QUEUED, &waiting);
	if (waiting > 20) return; // late words are not worth hearing
	ALuint b = 0;
	if (s.spare.empty()) { alGenBuffers(1, &b); ++s.buffers; }
	else b = s.spare.back(), s.spare.pop_back();
	alBufferData(b, AL_FORMAT_MONO16, sound, count * 2, Rate);
	alSourceQueueBuffers(s.source, 1, &b);
	alGetSourcei(s.source, AL_SOURCE_STATE, &state);
	// two pieces ahead, so that a late packet does not tear the word
	if (state != AL_PLAYING && waiting >= 2) alSourcePlay(s.source);
	float sum = 0;
	for (u32 i = 0; i < count; ++i) sum += float(sound[i]) * sound[i];
	s.level = _sqrt(sum / count) / 32768.f;
	s.last = GetTickCount();
}
void place(u32 who, const Fvector& p, float loud, float reach)
{
	const auto it = speakers.find(who);
	if (it == speakers.end() || !it->second.source) return;
	Speaker& s = it->second;
	const float far_off = ::Sound->listener_position().distance_to(p);
	if (GetTickCount() - s.looked > 100)
	{
		s.looked = GetTickCount();
		static Fvector occ[8][3];
		Fvector at = p;
		const float open = far_off < reach ? SoundRender->get_occlusion(at, .2f, occ[who % 8]) : 1.f;
		s.wall += (open - s.wall) * .4f;
	}
	// one half at three metres and the end at the reach, as an ordinary voice does
	const float near_ = 3.f / _max(3.f, far_off), end = clampr(1.f - far_off / _max(reach, 1.f), 0.f, 1.f);
	alSource3f(s.source, AL_POSITION, p.x, p.y, -p.z);
	alSourcei(s.source, AL_SOURCE_RELATIVE, AL_FALSE);
	alSourcef(s.source, AL_ROLLOFF_FACTOR, 0.f);
	alSourcef(s.source, AL_MAX_GAIN, 4.f);
	alSourcef(s.source, AL_GAIN, clampr(loud * near_ * _sqrt(end) * (.35f + .65f * s.wall), 0.f, 4.f));
	if (s.filter)
	{
		filterF(s.filter, LowGain, 1.f);
		filterF(s.filter, LowHigh, clampr(.08f + .92f * s.wall * s.wall, 0.f, 1.f) * (.5f + .5f * end));
		alSourcei(s.source, DirectFilter, s.filter);
		if (slot) alSource3i(s.source, SendFilter, slot, 0, 0);
	}
}
void room(float size, float echo)
{
	if (speakers.empty() || !ready() || !slot) return;
	if (_abs(size - size_now) > .02f)
	{
		size_now = size;
		effectF(effect, ReverbGain, .5f);
		effectF(effect, ReverbHigh, .7f);
		effectF(effect, ReverbDecay, .5f + size * size * 6.f + size * 1.5f);
		effectF(effect, ReverbReflections, .5f - .3f * size);
		effectF(effect, ReverbReflectionsDelay, .004f + .07f * size);
		effectF(effect, ReverbLate, 1.f + size);
		effectF(effect, ReverbLateDelay, .006f + .07f * size);
		slotI(slot, SlotEffect, effect);
	}
	if (_abs(echo - echo_now) > .01f) echo_now = echo, slotF(slot, SlotGain, clampr(echo, 0.f, 1.f));
}
float level(u32 who)
{
	const auto it = speakers.find(who);
	return it != speakers.end() && GetTickCount() - it->second.last < 250 ? it->second.level : 0.f;
}
void drop(u32 who)
{
	const auto it = speakers.find(who);
	if (it == speakers.end()) return;
	Speaker& s = it->second;
	if (s.source && alcGetCurrentContext())
	{
		alSourceStop(s.source);
		ALint n = 0;
		alGetSourcei(s.source, AL_BUFFERS_QUEUED, &n);
		while (n-- > 0) { ALuint b = 0; alSourceUnqueueBuffers(s.source, 1, &b); s.spare.push_back(b); }
		alDeleteSources(1, &s.source);
		if (s.filter) dropFilters(1, &s.filter);
		if (!s.spare.empty()) alDeleteBuffers(ALsizei(s.spare.size()), s.spare.data());
	}
	speakers.erase(it);
}
void close()
{
	microphone(false, nullptr);
	while (!speakers.empty()) drop(speakers.begin()->first);
	if (slot && alcGetCurrentContext()) slotI(slot, SlotEffect, 0), dropSlots(1, &slot), dropEffects(1, &effect);
	slot = effect = 0, effects = -1, size_now = echo_now = -1;
}
}
