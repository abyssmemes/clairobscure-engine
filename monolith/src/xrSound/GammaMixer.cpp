#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_CoreA.h"
#include "GammaMixer.h"

namespace GammaMixer
{
bool on = false;
namespace
{
constexpr float Silence = -60.f; // dB, the lowest place of a slider is silence

// The effects of OpenAL Soft, it lies in the pack. Its header is not in the SDK of the engine.
enum
{
	MaxSends = 0x20003, DirectFilter = 0x20005, SendFilter = 0x20006, Type = 0x8001,
	BandPass = 3, Gain = 1, GainLow = 2, GainHigh = 3,
	Reverb = 1, ReverbGain = 3, ReverbDecay = 5, ReverbReflections = 7, ReverbReflectionsDelay = 8, ReverbLateDelay = 10,
	Echo = 4, EchoDelay = 1, EchoSpace = 2, EchoFeedback = 4,
	SlotEffect = 1, SlotGain = 2
};
typedef void (AL_APIENTRY *Make)(ALsizei, ALuint*);
typedef void (AL_APIENTRY *SetI)(ALuint, ALenum, ALint);
typedef void (AL_APIENTRY *SetF)(ALuint, ALenum, ALfloat);
Make makeFilters, makeEffects, makeSlots, dropFilters, dropEffects, dropSlots;
SetI filterI, effectI, slotI;
SetF filterF, effectF, slotF;
int sends = 0;
bool effects = false;

float power(float db) { return db <= Silence ? 0.f : powf(10.f, db / 20.f); }
float mix(float a, float b, float t) { return a + (b - a) * t; }

struct Look
{
	float volume = 0, lows = 0, highs = 0, reverb = 0, room = .5f, echo = 0, delay = .15f;
	bool mute = false;
	Look between(const Look& b, float t) const
	{
		if (t >= 1) return b;
		Look l;
		// By loudness, so that silence is not a long way down
		l.volume = mix(power(volume), power(b.volume), t);
		l.volume = l.volume > .001f ? 20 * log10f(l.volume) : Silence;
		l.lows = mix(lows, b.lows, t);
		l.highs = mix(highs, b.highs, t);
		l.reverb = mix(reverb, b.reverb, t);
		l.room = b.room;
		l.echo = mix(echo, b.echo, t);
		l.delay = b.delay;
		l.mute = b.mute;
		return l;
	}
};

struct Effect
{
	ALuint slot = 0, effect = 0;
	float amount = 0, shape = -1;
	bool used = false;
};

struct Bus
{
	shared_str name, into, duck;
	xr_vector<xr_string> folders;
	bool music = false, solo = false;
	float duckBy = 0;
	Look own;
	// Changes of the game
	float extra = 0, extraFrom = 0, extraTo = 0, extraTime = 0, extraPast = 0;
	int muted = -1;
	// Life
	int parent = -1, ducker = -1;
	Look now;
	float ducked = 1, gain = 1, total = 1, sum = 0, level = 0;
	float lows = 1, highs = 1;
	u32 stamp = 1;
	ALuint filter = 0;
	Effect reverb, echo;
	xr_vector<ALuint> slots;
};

struct Mood
{
	shared_str name;
	xr_map<shared_str, Look> looks;
};

struct Heard { shared_str name; int bus; float level; };

xrCriticalSection guard;
struct Lock { Lock() { guard.Enter(); } ~Lock() { guard.Leave(); } };
xr_vector<Bus> buses;
xr_vector<int> order; // a bus after the one it goes into
xr_vector<Mood> moods;
xr_vector<Heard> now, before;
xr_vector<Effect> spare[2]; // places of buses that are gone, sounds may still hold them
shared_str mood_;
xr_vector<Look> from;
float moodTime = 0, moodPast = 1;
u32 layout = 1, stamps = 1, asked = 0;
bool ducks = false;

int find(LPCSTR name)
{
	for (u32 i = 0; i < buses.size(); ++i)
		if (!_stricmp(name ? name : "", buses[i].name.size() ? *buses[i].name : "")) return int(i);
	return -1;
}
const Look& target(const Bus& b)
{
	if (mood_.size())
		for (auto& m : moods)
			if (m.name == mood_)
			{
				const auto at = m.looks.find(b.name);
				if (at != m.looks.end()) return at->second;
			}
	return b.own;
}

template <class T> bool take(T& f, LPCSTR name) { f = (T)alGetProcAddress(name); return f != nullptr; }

void prepare(Effect& e, int kind, float amount, float shape)
{
	const bool use = effects && amount > .001f;
	if (use && !e.slot)
	{
		if (!spare[kind].empty())
		{
			e = spare[kind].back();
			spare[kind].pop_back();
			e.used = false;
		}
		else
		{
			alGetError();
			makeSlots(1, &e.slot);
			makeEffects(1, &e.effect);
			if (alGetError() != AL_NO_ERROR) { e.slot = 0; return; }
			effectI(e.effect, Type, kind ? Echo : Reverb);
		}
		e.shape = -1;
		e.amount = -1;
	}
	if (!e.slot) return;
	if (use && (!e.used || !fsimilar(shape, e.shape, .001f)))
	{
		if (kind)
		{
			effectF(e.effect, EchoDelay, clampr(shape, .01f, .207f));
			effectF(e.effect, EchoSpace, clampr(shape, .01f, .404f));
			effectF(e.effect, EchoFeedback, .45f);
		}
		else
		{
			// From a small room to a great hall
			effectF(e.effect, ReverbGain, .6f);
			effectF(e.effect, ReverbDecay, .4f + shape * shape * 7.f);
			effectF(e.effect, ReverbReflections, mix(.3f, .08f, shape));
			effectF(e.effect, ReverbReflectionsDelay, mix(.003f, .06f, shape));
			effectF(e.effect, ReverbLateDelay, mix(.005f, .08f, shape));
		}
		slotI(e.slot, SlotEffect, e.effect);
		e.shape = shape;
	}
	const float want = use ? amount : 0.f;
	if (!fsimilar(want, e.amount, .001f))
	{
		slotF(e.slot, SlotGain, clampr(want, 0.f, 1.f));
		e.amount = want;
	}
	if (!use && e.used) slotI(e.slot, SlotEffect, 0);
	e.used = use;
}
void leave(Effect& e, int kind)
{
	if (!e.slot) return;
	slotF(e.slot, SlotGain, 0);
	slotI(e.slot, SlotEffect, 0);
	e.used = false;
	spare[kind].push_back(e);
	e = Effect();
}
void destroy(Effect& e)
{
	if (!e.slot) return;
	dropSlots(1, &e.slot);
	dropEffects(1, &e.effect);
	e = Effect();
}

float number(CInifile& ini, LPCSTR section, LPCSTR line, float otherwise, float low, float high)
{
	if (!ini.line_exist(section, line)) return otherwise;
	const float v = float(atof(ini.r_string(section, line)));
	return _valid(v) ? clampr(v, low, high) : otherwise;
}
bool flag(CInifile& ini, LPCSTR section, LPCSTR line) { return ini.line_exist(section, line) && ini.r_bool(section, line); }
LPCSTR word(CInifile& ini, LPCSTR section, LPCSTR line)
{
	LPCSTR s = ini.line_exist(section, line) ? ini.r_string(section, line) : "";
	return s ? s : "";
}
}

void load(LPCSTR text)
{
	Lock lock;
	xr_vector<Bus> old;
	old.swap(buses);
	order.clear();
	moods.clear();
	if (text && *text)
	{
		IReader reader((void*)text, xr_strlen(text));
		CInifile ini(&reader);
		const int count = ini.line_exist("mixer", "buses") ? clampr(ini.r_s32("mixer", "buses"), 0, 64) : 0;
		string32 section;
		for (int i = 0; i < count; ++i)
		{
			xr_sprintf(section, "bus_%d", i);
			if (!ini.section_exist(section) || !*word(ini, section, "name")) continue;
			Bus b;
			b.name = word(ini, section, "name");
			if (find(*b.name) >= 0) continue;
			// The same bus goes on living: its reverb does not break off while a slider moves
			for (auto& o : old)
				if (o.name == b.name) { b = o; o.reverb = o.echo = Effect(); o.filter = 0; break; }
			b.into = word(ini, section, "into");
			b.duck = word(ini, section, "duck");
			b.duckBy = number(ini, section, "duck_by", 0, Silence, 0);
			b.music = flag(ini, section, "music");
			b.solo = flag(ini, section, "solo");
			b.own.volume = number(ini, section, "volume", 0, Silence, 6);
			b.own.lows = number(ini, section, "lows", 0, Silence, 0);
			b.own.highs = number(ini, section, "highs", 0, Silence, 0);
			b.own.mute = flag(ini, section, "mute");
			b.own.reverb = number(ini, section, "reverb", 0, 0, 1);
			b.own.room = number(ini, section, "room", .5f, 0, 1);
			b.own.echo = number(ini, section, "echo", 0, 0, 1);
			b.own.delay = number(ini, section, "delay", .15f, .01f, .207f);
			b.folders.clear();
			LPCSTR folders = word(ini, section, "folders");
			for (int k = 0, n = *folders ? _GetItemCount(folders) : 0; k < n; ++k)
			{
				string_path one;
				_GetItem(folders, k, one);
				_Trim(one);
				strlwr(one);
				for (char* c = one; *c; ++c) if (*c == '/') *c = '\\';
				if (*one) b.folders.push_back(one);
			}
			buses.push_back(b);
		}
		const int count2 = ini.line_exist("mixer", "moods") ? clampr(ini.r_s32("mixer", "moods"), 0, 64) : 0;
		for (int i = 0; i < count2; ++i)
		{
			xr_sprintf(section, "mood_%d", i);
			if (!ini.section_exist(section) || !*word(ini, section, "name")) continue;
			Mood m;
			m.name = word(ini, section, "name");
			for (u32 k = 0; k < buses.size(); ++k)
			{
				string32 line;
				xr_sprintf(line, "look_%d", k);
				if (!ini.line_exist(section, line)) continue;
				int mute = 0;
				Look l;
				if (sscanf(ini.r_string(section, line), "%f,%f,%f,%d,%f,%f,%f,%f", &l.volume, &l.lows, &l.highs, &mute, &l.reverb, &l.room, &l.echo, &l.delay) != 8) continue;
				l.volume = clampr(l.volume, Silence, 6.f);
				l.lows = clampr(l.lows, Silence, 0.f);
				l.highs = clampr(l.highs, Silence, 0.f);
				l.mute = mute != 0;
				l.reverb = clampr(l.reverb, 0.f, 1.f);
				l.room = clampr(l.room, 0.f, 1.f);
				l.echo = clampr(l.echo, 0.f, 1.f);
				l.delay = clampr(l.delay, .01f, .207f);
				m.looks[buses[k].name] = l;
			}
			moods.push_back(m);
		}
	}
	for (auto& o : old)
	{
		leave(o.reverb, 0);
		leave(o.echo, 1);
		if (o.filter) dropFilters(1, &o.filter);
	}
	// Who goes where. A ring or an unknown name leads into the first bus
	ducks = false;
	xr_vector<u8> placed;
	placed.assign(buses.size(), 0);
	for (u32 i = 0; i < buses.size(); ++i)
	{
		auto& b = buses[i];
		b.parent = i ? find(*b.into) : -1;
		if (i && (b.parent < 0 || b.parent == int(i))) b.parent = 0;
		b.ducker = b.duck.size() && b.duckBy < 0 ? find(*b.duck) : -1;
		if (b.ducker == int(i)) b.ducker = -1;
		ducks |= b.ducker >= 0;
	}
	for (u32 i = 0; i < buses.size(); ++i)
	{
		int at = int(i);
		u32 steps = 0;
		while (at > 0 && steps++ <= buses.size()) at = buses[at].parent;
		if (at > 0) buses[i].parent = 0;
	}
	while (order.size() < buses.size())
		for (u32 i = 0; i < buses.size(); ++i)
			if (!placed[i] && (buses[i].parent < 0 || placed[buses[i].parent]))
			{
				placed[i] = true;
				order.push_back(int(i));
			}
	on = !buses.empty();
	moodPast = moodTime; // a change by hand is heard at once
	for (auto& b : buses) b.stamp = ++stamps;
	++layout;
	now.clear();
	before.clear();
}

bool volume(LPCSTR bus, float decibels, float seconds)
{
	Lock lock;
	const int i = find(bus);
	if (i < 0) return false;
	auto& b = buses[i];
	b.extraFrom = b.extra;
	b.extraTo = clampr(decibels, Silence, 6.f);
	b.extraTime = _max(seconds, 0.f);
	b.extraPast = 0;
	return true;
}
bool mute(LPCSTR bus, bool is)
{
	Lock lock;
	const int i = find(bus);
	if (i < 0) return false;
	buses[i].muted = is ? 1 : 0;
	return true;
}
bool mood(LPCSTR name, float seconds)
{
	Lock lock;
	if (name && *name)
	{
		bool known = false;
		for (auto& m : moods)
			if (!_stricmp(*m.name, name)) { known = true; name = *m.name; break; }
		if (!known) return false;
	}
	from.clear();
	for (auto& b : buses) from.push_back(b.now);
	mood_ = name;
	moodTime = _max(seconds, 0.f);
	moodPast = 0;
	return true;
}
void reset()
{
	Lock lock;
	mood_ = nullptr;
	moodTime = moodPast = 0;
	for (auto& b : buses)
	{
		b.extra = b.extraTo = b.extraTime = b.extraPast = 0;
		b.muted = -1;
	}
}

void start(void* handle)
{
	ALCdevice* device = (ALCdevice*)handle;
	effects = alcIsExtensionPresent(device, "ALC_EXT_EFX") == ALC_TRUE &&
		take(makeFilters, "alGenFilters") && take(dropFilters, "alDeleteFilters") && take(filterI, "alFilteri") && take(filterF, "alFilterf") &&
		take(makeEffects, "alGenEffects") && take(dropEffects, "alDeleteEffects") && take(effectI, "alEffecti") && take(effectF, "alEffectf") &&
		take(makeSlots, "alGenAuxiliaryEffectSlots") && take(dropSlots, "alDeleteAuxiliaryEffectSlots") &&
		take(slotI, "alAuxiliaryEffectSloti") && take(slotF, "alAuxiliaryEffectSlotf");
	ALCint got = 0;
	if (effects) alcGetIntegerv(device, MaxSends, 1, &got);
	sends = got;
	string_path file;
	bool there = false;
	if (FS.exist(file, "$game_config$", "gamma_ray\\mixer.ltx"))
		if (IReader* F = FS.r_open(file))
		{
			xr_string text((LPCSTR)F->pointer(), F->length());
			FS.r_close(F);
			load(text.c_str());
			there = true;
		}
	Msg("* GRE mixer: %s, effects %s, %d a sound", there ? "of the project" : "none", effects ? "are there" : "are not there", sends);
}
void stop()
{
	Lock lock;
	for (auto& b : buses)
	{
		destroy(b.reverb);
		destroy(b.echo);
		if (b.filter) dropFilters(1, &b.filter);
	}
	for (int i = 0; i < 2; ++i)
	{
		for (auto& e : spare[i]) destroy(e);
		spare[i].clear();
	}
	buses.clear();
	order.clear();
	moods.clear();
	on = effects = false;
}

void update(float dt)
{
	if (!on) return;
	Lock lock;
	moodPast += dt;
	const float turn = moodTime > 0 ? clampr(moodPast / moodTime, 0.f, 1.f) : 1.f;
	bool solo = false;
	for (auto& b : buses) solo |= b.solo;
	xr_vector<u8> chosen;
	chosen.assign(buses.size(), solo ? 0 : 1);
	if (solo)
		for (u32 i = 0; i < buses.size(); ++i)
			if (buses[i].solo)
			{
				for (int at = int(i); at >= 0; at = buses[at].parent) chosen[at] = true;
				for (u32 k = 0; k < buses.size(); ++k)
					for (int at = int(k); at >= 0; at = buses[at].parent)
						if (at == int(i)) { chosen[k] = true; break; }
			}
	for (auto& b : buses)
	{
		b.level = _sqrt(b.sum);
		b.sum = 0;
	}
	before.swap(now);
	now.clear();
	for (int i : order)
	{
		auto& b = buses[i];
		const Look& want = target(b);
		b.now = turn < 1 && u32(i) < from.size() ? from[i].between(want, turn) : want;
		b.extraPast += dt;
		const float part = b.extraTime > 0 ? clampr(b.extraPast / b.extraTime, 0.f, 1.f) : 1.f;
		b.extra = mix(b.extraFrom, b.extraTo, part);
		if (b.ducker >= 0)
		{
			// Down quickly, back slowly
			const bool loud = buses[b.ducker].level > .01f;
			const float low = power(b.duckBy);
			b.ducked += (loud ? low - b.ducked : 1 - b.ducked) * _min(1.f, dt / (loud ? .06f : .5f));
		}
		else b.ducked = 1;
		const bool quiet = !chosen[i] || (b.muted >= 0 ? b.muted == 1 : b.now.mute);
		const float level = quiet ? 0.f : power(b.now.volume) * power(b.extra) * b.ducked;
		b.gain += (level - b.gain) * _min(1.f, dt / .03f);
		if (_abs(b.gain - level) < .0005f) b.gain = level;
		const Bus* up = b.parent >= 0 ? &buses[b.parent] : nullptr;
		b.total = _min(b.gain * (up ? up->total : 1.f), 2.f);
		if (!effects) continue;
		const float lows = power(b.now.lows) * (up ? up->lows : 1.f), highs = power(b.now.highs) * (up ? up->highs : 1.f);
		bool again = false;
		if (!fsimilar(lows, b.lows, .002f) || !fsimilar(highs, b.highs, .002f) || (!b.filter && (lows < .999f || highs < .999f)))
		{
			b.lows = lows;
			b.highs = highs;
			if (!b.filter)
			{
				makeFilters(1, &b.filter);
				filterI(b.filter, Type, BandPass);
			}
			filterF(b.filter, Gain, 1);
			filterF(b.filter, GainLow, lows);
			filterF(b.filter, GainHigh, highs);
			again = true;
		}
		prepare(b.reverb, 0, b.now.reverb, b.now.room);
		prepare(b.echo, 1, b.now.echo, b.now.delay);
		xr_vector<ALuint> slots;
		if (b.reverb.used) slots.push_back(b.reverb.slot);
		if (b.echo.used) slots.push_back(b.echo.slot);
		if (up) slots.insert(slots.end(), up->slots.begin(), up->slots.end());
		if (int(slots.size()) > sends) slots.resize(sends);
		if (slots != b.slots)
		{
			b.slots.swap(slots);
			again = true;
		}
		if (again) b.stamp = ++stamps;
	}
}

int bus(LPCSTR sound, bool music, u32& stamp)
{
	Lock lock;
	stamp = layout;
	if (buses.empty()) return -1;
	int best = 0;
	size_t length = 0;
	if (music)
		for (u32 i = 0; i < buses.size(); ++i)
			if (buses[i].music) { best = int(i); break; }
	for (u32 i = 0; sound && i < buses.size(); ++i)
		for (auto& f : buses[i].folders)
			if (f.size() > length && !strncmp(sound, f.c_str(), f.size()) && (!sound[f.size()] || sound[f.size()] == '\\' || f.back() == '\\'))
			{
				best = int(i);
				length = f.size();
			}
	return best;
}
u32 current() { return layout; }
float gain(int i) { return on && i >= 0 && u32(i) < buses.size() ? buses[i].total : 1.f; }

void attach(u32 source, int i, u32& stamp)
{
	if (!effects) return;
	Lock lock;
	const bool ours = on && i >= 0 && u32(i) < buses.size();
	const u32 want = ours ? buses[i].stamp : 0;
	if (stamp == want) return;
	stamp = want;
	const ALuint filter = ours && (buses[i].lows < .999f || buses[i].highs < .999f) ? buses[i].filter : 0;
	alSourcei(source, DirectFilter, filter);
	for (int k = 0; k < sends; ++k)
		alSource3i(source, SendFilter, ours && k < int(buses[i].slots.size()) ? buses[i].slots[k] : 0, k, filter);
}

bool listens() { return on && (ducks || GetTickCount() - asked < 2000); }
void heard(int i, float level, LPCSTR sound)
{
	Lock lock;
	if (i < 0 || u32(i) >= buses.size()) return;
	now.push_back({sound, i, level * buses[i].total});
	for (; i >= 0; i = buses[i].parent)
	{
		level *= buses[i].gain;
		buses[i].sum += level * level;
	}
}

void state(xr_string& out)
{
	Lock lock;
	asked = GetTickCount();
	string1024 line;
	xr_sprintf(line, "mood\t%s\n", mood_.size() ? *mood_ : "");
	out = line;
	for (auto& b : buses)
	{
		xr_sprintf(line, "bus\t%s\t%.4f\t%.3f\n", *b.name, b.level, b.ducked);
		out += line;
	}
	for (auto& h : before)
	{
		if (u32(h.bus) >= buses.size()) continue;
		xr_sprintf(line, "sound\t%s\t%s\t%.4f\n", *h.name, *buses[h.bus].name, h.level);
		out += line;
	}
}
void changed(xr_string& out)
{
	Lock lock;
	string512 line;
	out = mood_.size() ? *mood_ : "";
	out += "\n";
	for (auto& b : buses)
	{
		if (fis_zero(b.extraTo) && b.muted < 0) continue;
		xr_sprintf(line, "%s\t%.2f\t%d\n", *b.name, b.extraTo, b.muted);
		out += line;
	}
}
}
