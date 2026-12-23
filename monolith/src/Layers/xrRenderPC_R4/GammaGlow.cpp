#include "stdafx.h"
#pragma hdrstop
#include "GammaGlow.h"
#include "GammaLuck.h"
#include "GammaFrameLog.h"
#include "../../xrEngine/environment.h"
#include "../../xrCore/GammaWorld.h"
#include <string>
#include <vector>

namespace GammaGlow
{
float amount = 1.f;
int force = 0;

namespace
{
struct Glow
{
	shared_str name;
	Fvector4 hours;
	std::vector<std::string> weathers;
	std::vector<Fvector4> places; // none = everywhere
	float days = 1, sunGain = 1, far_ = 1, live = 0;
	Fvector sun, sky, shade;
	Air air;
};
std::vector<Glow> list;
Air current;
bool loaded = false;

float between(float a, float b, float x)
{
	x = clampr((x - a) / (b - a), 0.f, 1.f);
	return x * x * (3 - 2 * x);
}

void load()
{
	loaded = true;
	list.clear();
	string_path path, map;
	FS.update_path(path, "$game_config$", "gamma_ray\\glow.ltx");
	FS.update_path(map, "$game_config$", "gamma_ray\\mist.ltx");
	if (!FS.exist(path))
	{
		Msg("! GRE glow: no table %s", path);
		return;
	}
	CInifile ini(path), areas(map);
	for (const auto& line : ini.r_section("list").Data)
	{
		LPCSTR s = *line.first;
		if (!ini.section_exist(s))
		{
			Msg("! GRE glow: no section %s", s);
			continue;
		}
		Glow g;
		g.name = s;
		auto number = [&](LPCSTR k, float d) { return ini.line_exist(s, k) ? ini.r_float(s, k) : d; };
		auto colour = [&](LPCSTR k, float d) { return ini.line_exist(s, k) ? ini.r_fvector3(s, k) : Fvector().set(d, d, d); };
		auto words = [&](LPCSTR k, auto&& take)
		{
			if (!ini.line_exist(s, k)) return;
			LPCSTR all = ini.r_string(s, k);
			string128 one;
			for (int i = 0, n = _GetItemCount(all); i < n; ++i) take(_GetItem(all, i, one));
		};
		g.hours = ini.line_exist(s, "hours") ? ini.r_fvector4(s, "hours") : Fvector4().set(0, 0, 24, 24);
		g.days = number("days", 1);
		g.sun = colour("sun", 1);
		g.sunGain = number("sun_gain", 1);
		g.sky = colour("sky", 1);
		g.shade = colour("shade", 1);
		g.far_ = number("far", 1);
		g.air.density = number("air", 0);
		g.air.height = number("air_height", 40);
		g.air.sun = number("air_sun", 3);
		g.air.around = number("air_around", .5f);
		g.air.low = number("low", 1);
		g.air.ground = colour("ground_light", 0);
		words("weathers", [&](LPCSTR w) { g.weathers.push_back(w); });
		words("places", [&](LPCSTR p)
		{
			Fvector4 b;
			if (areas.line_exist("areas", p) && sscanf(areas.r_string("areas", p), "%f,%f,%f,%f", &b.x, &b.y, &b.z, &b.w) == 4) g.places.push_back(b);
			else Msg("! GRE glow: %s: unknown place %s", s, p);
		});
		list.push_back(g);
	}
	Msg("* GRE glow: %u kinds", u32(list.size()));
}

float hours(const Fvector4& s, float v)
{
	if (v < s.x) v += 24;
	return between(s.x, s.y, v) * (1 - between(s.z, s.w, v));
}

float inside(const Glow& g, const Fvector& eye)
{
	if (g.places.empty()) return 1;
	float in = 0;
	for (const Fvector4& b : g.places)
		in = _max(in, 1 - between(-60, 60, _max(_max(b.x - eye.x, eye.x - b.z), _max(b.y - eye.z, eye.z - b.w))));
	return in;
}
}

const Air& air() { return current; }

void adjust(CEnvironment& env)
{
	current = Air();
	if (!GammaWorld::active() || amount <= 0) return;
	if (!loaded) load();
	auto& now = *env.CurrentEnv;
	const float hour = env.GetGameTime() / 3600.f;
	const u32 day = GammaLuck::day(hour);
	const shared_str weather = env.GetWeather();
	const float dry = 1 - between(.02f, .2f, now.rain_density);

	float sum = 0;
	std::vector<float> share(list.size());
	for (u32 i = 0; i < list.size(); ++i)
	{
		Glow& g = list[i];
		bool fits = GammaLuck::chance(day, 301 + i) < g.days;
		bool known = g.weathers.empty();
		for (const auto& w : g.weathers) known |= weather.size() && strstr(*weather, w.c_str());
		// A minute to come or to go, whatever the reason.
		const float step = Device.fTimeDelta / (force ? 6 : 60), target = fits && known ? 1.f : 0.f;
		const float wish = force ? (int(i) + 1 == force ? 1.f : 0.f) : target;
		g.live += clampr(wish - g.live, -step, step);
		share[i] = force ? g.live : g.live * hours(g.hours, hour) * inside(g, Device.vCameraPosition) * dry;
		sum += share[i];
	}
	static u32 told = 0;
	const bool tell = GammaFrameLog::period && Device.dwTimeGlobal - told > u32(GammaFrameLog::period) * 1000;
	if (tell) told = Device.dwTimeGlobal;
	if (sum <= .001f) return;

	const float whole = _min(sum, 1.f) * _min(amount, 1.f);
	Fvector sun = {0, 0, 0}, sky = {0, 0, 0}, shade = {0, 0, 0};
	float far_ = 0;
	Air a;
	a.height = 0;
	a.low = 0;
	a.shade.set(0, 0, 0);
	for (u32 i = 0; i < list.size(); ++i)
	{
		const float w = share[i] / sum;
		if (w <= 0) continue;
		const Glow& g = list[i];
		sun.mad(g.sun, g.sunGain * w);
		sky.mad(g.sky, w);
		shade.mad(g.shade, w);
		far_ += g.far_ * w;
		a.density += g.air.density * w;
		a.height += g.air.height * w;
		a.sun += g.air.sun * w;
		a.around += g.air.around * w;
		a.low += g.air.low * w;
		a.ground.mad(g.air.ground, w);
		a.shade.mad(g.shade, w);
		if (tell) Msg("GRE glow: %s %.2f of %.2f, weather %s hour %.1f", *g.name, w, whole, *weather, hour);
	}
	a.share = whole;
	current = a;

	const float bright = _max(now.sun_color.x, _max(now.sun_color.y, now.sun_color.z));
	now.sun_color.lerp(Fvector(now.sun_color), Fvector().set(sun).mul(bright), whole);
	auto tint = [&](auto& c, const Fvector& t)
	{
		c.x *= 1 + (t.x - 1) * whole;
		c.y *= 1 + (t.y - 1) * whole;
		c.z *= 1 + (t.z - 1) * whole;
	};
	tint(now.sky_color, sky);
	tint(now.clouds_color, sky);
	tint(now.fog_color, sky);
	tint(now.ambient, shade);
	tint(now.hemi_color, shade);
	now.fog_distance *= 1 + (far_ - 1) * whole;
	now.fog_near = (1.0f - now.fog_density) * 0.85f * now.fog_distance;
	now.fog_far = 0.99f * now.fog_distance;
}
}
