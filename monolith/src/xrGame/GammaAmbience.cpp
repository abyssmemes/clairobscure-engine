#include "stdafx.h"
#include "GammaAmbience.h"
#include "GammaPlace.h"
#include "Level.h"
#include "../xrEngine/Environment.h"
#include "../xrCore/GammaSampler.h"

namespace GammaAmbience
{
namespace
{
constexpr float Stranger = 60; // metres: how much further a location seems to one who is in another
constexpr float Soft = 40; // metres: the larger, the wider they mix
constexpr float Least = .03f; // less than that of the strongest is not heard
constexpr float Pass = 8; // seconds from silence to full voice

struct Voice
{
	CEnvAmbient::SSndChannel* channel = nullptr;
	ref_sound* sound = nullptr;
	Fvector offset = {0, 0, 0}; // from the ears
	float target = 0, level = 0;
	u32 next = 0;
};

xr_vector<Share> shares;
xr_map<shared_str, Voice> voices; // by channel: what two locations have in common goes on without a break
u32 looked = 0, asked = 0;

void add(const CEnvDescriptor* sky, float weight)
{
	if (!sky || !sky->env_ambient || weight <= 0) return;
	for (const Share& s : around())
		for (auto* channel : g_pGamePersistent->Environment().ambient_of(s.place, sky->env_ambient->name())->get_snd_channels())
		{
			Voice& v = voices[channel->name()];
			if (!v.sound) v.channel = channel;
			v.target += s.share * weight;
		}
}
}

const xr_vector<Share>& around()
{
	if (!GammaWorld::active() || (!shares.empty() && Device.dwTimeGlobal < looked + 500)) return shares;
	looked = Device.dwTimeGlobal;
	shares.clear();
	const shared_str home = GammaPlace::name();
	for (const auto& l : GammaWorld::locations)
		if (l.room && l.name == home)
		{
			shares.push_back({home, 1.f});
			return shares;
		}
	float nearest = flt_max;
	for (const auto& l : GammaWorld::locations)
	{
		if (l.land || l.room) continue;
		const float d = l.distance(Device.vCameraPosition) + (l.name == home ? 0.f : Stranger);
		nearest = _min(nearest, d);
		shares.push_back({l.name, d});
	}
	float sum = 0;
	for (Share& s : shares)
	{
		s.share = powf((nearest + Soft) / (s.share + Soft), 4);
		if (s.share < Least) s.share = 0;
		sum += s.share;
	}
	shares.erase(std::remove_if(shares.begin(), shares.end(), [](const Share& s) { return s.share == 0; }), shares.end());
	for (Share& s : shares) s.share /= sum;
	std::sort(shares.begin(), shares.end(), [](const Share& a, const Share& b) { return a.share > b.share; });
	return shares;
}

void frame()
{
	GammaSampler::Part part("background sounds");
	const u32 now = Device.dwTimeGlobal;
	CEnvironment& sky = g_pGamePersistent->Environment();
	if (now >= asked + 250 || voices.empty())
	{
		asked = now;
		for (auto& v : voices) v.second.target = 0;
		if (sky.m_paused || !sky.Current[0] || !sky.Current[1]) add(sky.CurrentEnv, 1);
		else
		{
			add(sky.Current[0], 1 - sky.CurrentEnv->weight);
			add(sky.Current[1], sky.CurrentEnv->weight);
		}
	}
	const float step = Device.fTimeDelta / Pass;
	for (auto it = voices.begin(); it != voices.end();)
	{
		Voice& v = it->second;
		v.level = v.level < v.target ? _min(v.level + step, v.target) : _max(v.level - step, v.target);
		if (v.level <= 0 && v.target <= 0)
		{
			if (v.sound) v.sound->stop();
			it = voices.erase(it);
			continue;
		}
		if (!v.next) v.next = now + v.channel->get_rnd_sound_first_time() + 1;
		else if (now > v.next)
		{
			v.sound = &v.channel->get_rnd_sound();
			const float angle = ::Random.randF(PI_MUL_2);
			v.offset.set(_cos(angle), 0, _sin(angle)).mul(v.channel->get_rnd_sound_dist());
			v.offset.y += 10.f;
			v.sound->play_at_pos(0, Fvector().add(Device.vCameraPosition, v.offset));
			v.next = now + iFloor(v.sound->get_length_sec() * 1000.f) + v.channel->get_rnd_sound_time();
		}
		if (v.sound && v.sound->_feedback())
		{
			v.sound->set_position(Fvector().add(Device.vCameraPosition, v.offset));
			v.sound->set_volume(_sqrt(v.level)); // two half voices are as loud as one
		}
		++it;
	}
	static u32 told = 0;
	if (now > told + 20000)
	{
		told = now;
		string1024 line = "";
		string256 word;
		for (const Share& s : around()) xr_sprintf(word, " %s %.2f", *s.place, s.share), xr_strcat(line, word);
		for (const auto& v : voices) xr_sprintf(word, ", %s %.2f%s", *v.first, v.second.level, v.second.sound && v.second.sound->_feedback() ? "" : " silent"), xr_strcat(line, word);
		Msg("GRE ambience:%s", line);
	}
}

void clear()
{
	for (auto& v : voices)
		if (v.second.sound) v.second.sound->stop();
	voices.clear();
	shares.clear();
	looked = asked = 0;
}
}
