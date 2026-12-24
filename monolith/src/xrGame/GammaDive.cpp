#include "stdafx.h"
#include "GammaDive.h"
#include "Level.h"
#include "Actor.h"
#include "ActorCondition.h"
#include "ActorEffector.h"
#include "../xrEngine/EffectorPP.h"
#include "../xrEngine/Environment.h"
#include "../xrEngine/GameMtlLib.h"
#include "../xrCDB/xr_area.h"
#include "../xrCDB/xrCDB.h"

namespace GammaDive
{
float speed = 1.f;

namespace
{
constexpr float Above = 14; // metres to look for a surface over the head
constexpr float Air = 28; // seconds
constexpr EEffectorPPType Id = EEffectorPPType(9133);

float under = 0, air = Air, depth = 0;
u32 looked = 0;
bool hands = false, seen = false; // weapons are down; the picture is changed

// Metres from the place to the surface of water above it, 0 when there is none.
float surface(const Fvector& from)
{
	static CDB::COLLIDER ray;
	const Fvector top = Fvector().set(from.x, from.y + Above, from.z), down = Fvector().set(0, -1, 0);
	ray.ray_options(0);
	ray.r_clear();
	ray.ray_query(Level().ObjectSpace.GetStaticModel(), top, down, Above);
	float best = Above;
	for (int i = 0; i < ray.r_count(); ++i)
	{
		const CDB::RESULT& r = ray.r_begin()[i];
		const SGameMtl* m = GMLib.GetMaterialByIdx(r.material);
		if (m && m->Flags.test(SGameMtl::flLiquid) && r.range < best) best = r.range;
	}
	return Above - best;
}

class Look : public CEffectorPP
{
public:
	Look() : CEffectorPP(Id, flt_max, true) {}
	BOOL Process(SPPInfo& pp) override
	{
		CEffectorPP::Process(pp);
		SPPInfo deep = pp_identity;
		deep.blur = .35f; // the colour of the water comes from the mist and the weather
		deep.duality.h = deep.duality.v = .0012f;
		pp.lerp(pp_identity, deep, under);
		return TRUE;
	}
};

void weapons(CActor* a, bool down)
{
	if (hands == down) return;
	hands = down;
	a->SetWeaponHideState(INV_STATE_BLOCK_ALL, down);
}
}

void frame()
{
	CActor* a = smart_cast<CActor*>(Level().CurrentEntity());
	if (!a || !a->g_Alive())
	{
		speed = 1.f;
		gre_under = under = 0;
		return;
	}
	static float sunk = 0; // the camera
	if (Device.dwTimeGlobal >= looked)
	{
		looked = Device.dwTimeGlobal + 100;
		depth = a->Holder() ? 0 : surface(a->Position());
		sunk = surface(Device.vCameraPosition);
	}
	const float dt = _min(Device.fTimeDelta, .1f);
	under += clampr((sunk > .02f ? 1.f : 0.f) - under, -dt * 5, dt * 5);
	gre_under = under;
	if (under > 0 && !seen)
	{
		a->Cameras().AddPPEffector(xr_new<Look>());
		seen = true;
	}
	else if (under <= 0 && seen)
	{
		a->Cameras().RemovePPEffector(Id);
		seen = false;
	}

	speed = 1.f - .62f * clampr((depth - .35f) / 1.1f, 0.f, 1.f);
	if (depth > 1.35f) weapons(a, true);
	else if (depth < 1.2f) weapons(a, false);
	if (depth > .9f) a->conditions().ChangePower(-.02f * dt);
	if (depth > 1.65f)
	{
		air -= dt;
		if (air <= 0) a->conditions().ChangeHealth(-.09f * dt);
	}
	else air = _min(Air, air + dt * 4);
}

void clear()
{
	speed = 1.f;
	gre_under = under = depth = 0;
	air = Air;
	hands = seen = false;
	looked = 0;
}
}
