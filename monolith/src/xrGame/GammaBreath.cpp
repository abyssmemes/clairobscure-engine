#include "stdafx.h"
#include "GammaBreath.h"
#include "Level.h"
#include "ZoneCampfire.h"
#include "Actor.h"
#include "ActorCondition.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "../Include/xrRender/Kinematics.h"
#include "../xrEngine/Environment.h"
#include "../xrEngine/IGame_Persistent.h"
#include "../xrCore/GammaCold.h"
#include "../xrCore/GammaTables.h"

namespace GammaBreath
{
namespace
{
constexpr float Near = 22, Far = 40;
constexpr u32 Most = 224;

struct Kind { shared_str part; float size, seconds, ahead; };
struct Breather
{
	u16 id;
	float size, seconds, ahead; // of the cloud, of one breath at rest, from the bone of the head to the mouth
	bool beast;
	float phase, tired, wait, cold; // how cold it is around this one, 0..1
	Fvector last, speed;
	bool known;
};
struct Cloud
{
	Fvector p, v;
	float age, life, size, alpha, seed;
};
xr_vector<Kind> kinds;
xr_vector<Breather> all;
struct Warm { u16 id; float radius, height, away; };
xr_vector<Warm> warm;
xr_vector<Cloud> clouds;
bool loaded = false;
u32 looked = 0;

void load()
{
	loaded = true;
	kinds.clear();
	GammaTables::File file("cold");
	if (!file) return;
	CInifile& ini = *file.ini;
	if (!ini.section_exist("beasts")) return;
	for (const auto& line : ini.r_section("beasts").Data)
	{
		Kind k;
		k.part = line.first;
		if (sscanf(*line.second, "%f,%f,%f", &k.size, &k.seconds, &k.ahead) == 3) kinds.push_back(k);
		else Msg("! GRE breath: cannot read %s", *line.first);
	}
	Msg("* GRE breath: %u kinds of beasts", u32(kinds.size()));
}

// Who is near enough: twice a second is plenty.
void look(const Fvector& eye)
{
	if (Device.dwTimeGlobal - looked < 500) return;
	looked = Device.dwTimeGlobal;
	xr_vector<Breather> now;
	warm.clear();
	for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
	{
		CObject* o = Level().Objects.o_get_by_iterator(i);
		if (!o || o->getDestroy() || o->Position().distance_to_sqr(eye) > Far * Far) continue;
		if (CZoneCampfire* fire = smart_cast<CZoneCampfire*>(o))
		{
			if (fire->is_on()) warm.push_back({o->ID(), 3.5f, 0, o->Position().distance_to(eye)});
			continue;
		}
		if (!o->Visual()) continue;
		if (smart_cast<CEntityAlive*>(o))
		{
			const Fbox& box = o->Visual()->getVisData().box;
			warm.push_back({o->ID(), clampr(_max(box.max.x - box.min.x, box.max.z - box.min.z) * .55f, .5f, 3.f), clampr(box.max.y + .35f, .6f, 4.f), o->Position().distance_to(eye)});
		}
		Breather b = {};
		b.id = o->ID();
		b.seconds = 3.6f;
		if (o == Level().CurrentEntity() && smart_cast<CActor*>(o)) b.size = 1;
		else if (smart_cast<CAI_Stalker*>(o)) b.size = 1, b.ahead = .13f;
		else if (smart_cast<CBaseMonster*>(o))
		{
			for (const Kind& k : kinds)
				if (strstr(*o->cNameSect(), *k.part)) b.size = k.size, b.seconds = k.seconds, b.ahead = k.ahead;
			b.beast = true;
		}
		if (b.size <= 0) continue;
		b.phase = ::Random.randF();
		for (const Breather& old : all) if (old.id == b.id) b = old;
		// It is about six degrees warmer under a roof.
		Fvector top = o->Position();
		top.y += 1.5f;
		const bool roof = Level().ObjectSpace.RayTest(top, Fvector().set(0, 1, 0), 30, collide::rqtStatic, nullptr, nullptr);
		const float x = clampr((GammaCold::degrees + (roof ? 6 : 0) - 3) / 6, 0.f, 1.f);
		b.cold = 1 - x * x * (3 - 2 * x);
		now.push_back(b);
	}
	all.swap(now);
	std::sort(warm.begin(), warm.end(), [](const Warm& l, const Warm& r) { return l.away < r.away; });
	if (warm.size() > 32) warm.resize(32);
}
}

void clear()
{
	all.clear();
	warm.clear();
	clouds.clear();
	GammaCold::puffs.clear();
	GammaCold::bodies.clear();
}

void frame()
{
	GammaCold::puffs.clear();
	GammaCold::bodies.clear();
	if (GammaCold::breath < .02f && clouds.empty()) return;
	if (!g_pGamePersistent || !g_pGameLevel) return;
	static u32 seen = 0;
	if (GammaTables::again(seen) || !loaded) load();
	const float dt = Device.fTimeDelta;
	if (dt <= 0 || dt > .5f) return;
	const Fvector eye = Device.vCameraPosition;
	const auto& now = *g_pGamePersistent->Environment().CurrentEnv;
	const float strength = clampr(_max(now.wind_velocity, 60.f) * .001f, 0.f, 1.f), angle = -now.wind_direction + PI_DIV_2;
	const Fvector wind = {_cos(angle) * (.15f + 5 * strength), .1f, _sin(angle) * (.15f + 5 * strength)};

	if (GammaCold::breath >= .02f) look(eye);
	else all.clear(), warm.clear();
	for (const Warm& w : warm)
		if (CObject* o = Level().Objects.net_Find(w.id)) if (!o->getDestroy()) GammaCold::bodies.push_back({o->Position(), w.radius, w.height});
	for (Breather& b : all)
	{
		CObject* o = Level().Objects.net_Find(b.id);
		if (!o || o->getDestroy() || !o->Visual()) continue;
		CEntityAlive* who = smart_cast<CEntityAlive*>(o);
		if (!who || !who->g_Alive()) continue;
		CActor* me = smart_cast<CActor*>(o);
		const float wish = GammaCold::wish[me ? GammaCold::Mine : b.beast ? GammaCold::Beasts : GammaCold::People];
		if (wish <= 0 || b.cold < .03f) continue;
		if (!b.known) b.last = o->Position(), b.known = true;
		Fvector moved = Fvector().sub(o->Position(), b.last);
		b.last = o->Position();
		if (moved.magnitude() > 2) moved.set(0, 0, 0);
		b.speed.lerp(Fvector(b.speed), moved.div(dt), clampr(dt * 5, 0.f, 1.f));
		const float pace = b.speed.magnitude();
		// Running tires in some seconds, the breath calms down slower.
		const float wants = me ? _max(clampr((pace - 2) / 4, 0.f, 1.f), 1 - me->conditions().GetPower()) : clampr((pace - 1.8f) / 4, 0.f, 1.f);
		b.tired += clampr(wants - b.tired, -dt / 14, dt / 5);
		b.phase += dt / (b.seconds * (1 - .62f * b.tired));
		if (b.phase >= 1) b.phase = fmodf(b.phase, 1), b.wait = 0;
		const float out = .34f;
		if (b.phase > out) continue;
		if ((b.wait -= dt) > 0) continue;
		const float away = o->Position().distance_to(eye);
		b.wait = away > Near ? .3f : .085f;
		if (clouds.size() >= Most) continue;

		Fvector mouth, dir;
		if (me && me->cam_FirstEye() == me->cam_Active())
		{
			dir = Device.vCameraDirection;
			mouth.mad(eye, dir, .2f).mad(Device.vCameraTop, -.13f);
			dir.mad(Device.vCameraTop, -.25f).normalize_safe();
		}
		else
		{
			if (b.beast && !static_cast<CBaseMonster*>(who->cast_base_monster())->can_be_seen()) continue;
			if (away > 6 && !::Render->ViewBase.testSphere_dirty(Fvector(o->Position()), 3)) continue;
			IKinematics* k = o->Visual()->dcast_PKinematics();
			const u16 bone = k ? k->LL_BoneID("bip01_head") : BI_NONE;
			if (bone == BI_NONE) continue;
			Fmatrix head;
			head.mul_43(o->XFORM(), k->LL_GetTransform(bone));
			dir = o->XFORM().k;
			if (CCustomMonster* c = smart_cast<CCustomMonster*>(o)) dir = c->eye_matrix.k;
			dir.normalize_safe();
			mouth.mad(head.c, dir, b.ahead);
			if (!b.beast) mouth.y += .01f;
		}
		const float swell = _sin(b.phase / out * PI); // weak, strong, weak
		Cloud c;
		c.p.set(mouth);
		c.v.mul(dir, (1.1f + .9f * b.tired) * (.4f + .6f * swell) * _sqrt(b.size));
		c.v.add(b.speed);
		c.v.add(Fvector().random_dir().mul(.09f));
		c.age = 0;
		c.life = (.9f + .7f * b.cold) * ::Random.randF(.8f, 1.2f) * (.8f + .3f * b.size);
		c.size = b.size;
		c.alpha = (.07f + .14f * b.cold) * (b.beast ? 1.5f : 1.f) * (.35f + .65f * swell) * wish * (away > Near ? 1.6f : 1.f) * (me && dir.dotproduct(Device.vCameraDirection) > .5f ? .4f : 1.f);
		c.seed = ::Random.randF();
		clouds.push_back(c);
	}
	for (u32 i = 0; i < clouds.size();)
	{
		Cloud& c = clouds[i];
		c.age += dt;
		if (c.age >= c.life)
		{
			c = clouds.back();
			clouds.pop_back();
			continue;
		}
		c.v.lerp(Fvector(c.v), wind, 1 - expf(-3.2f * dt));
		c.p.mad(c.v, dt);
		const float t = c.age / c.life;
		GammaCold::puffs.push_back({c.p, (.025f + .24f * _sqrt(t)) * c.size, c.alpha * _min(1.f, t * 8) * _sqr(1 - t), c.seed, {0, 0}});
		++i;
	}
}
}
