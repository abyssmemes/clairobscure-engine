#include "stdafx.h"
#include "GammaBeasts.h"
#include "entity_alive.h"
#include "monster_community.h"
#include "ai_space.h"
#include "script_engine.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/ai_monster_squad.h"
#include "ai/monsters/ai_monster_squad_manager.h"
#include "../xrCore/GammaTables.h"

namespace GammaBeasts
{
	int enabled = 1;

	struct Table
	{
		xr_vector<float> power; // of one, by kind; 0 for those who are not in the table
		xr_vector<float> edge;
		xr_vector<u8> foes;
		xr_vector<float> eats;
		u32 kinds = 0;
		float gives_way = .65f, calms = .85f, smell = 25.f;

		int kind(LPCSTR name) const { return MONSTER_COMMUNITY::IdToIndex(name, -1, true); }

		Table()
		{
			GammaTables::File file("beasts");
			if (!file) return;
			CInifile& ini = *file.ini;
			kinds = u32(MONSTER_COMMUNITY::GetMaxIndex() + 1);
			power.assign(kinds, 0.f);
			edge.assign(kinds * kinds, 1.f);
			foes.assign(kinds * kinds, 0);
			eats.assign(kinds, 0.f);
			if (ini.line_exist("rules", "smell")) smell = ini.r_float("rules", "smell");
			for (const auto& line : ini.r_section("carrion").Data)
				if (const int k = kind(*line.first); k >= 0) eats[k] = float(atof(*line.second));
			if (ini.line_exist("rules", "gives_way")) gives_way = ini.r_float("rules", "gives_way");
			if (ini.line_exist("rules", "calms")) calms = ini.r_float("rules", "calms");
			for (const auto& line : ini.r_section("power").Data)
			{
				const int k = kind(*line.first);
				if (k >= 0) power[k] = float(atof(*line.second));
			}
			for (const auto& line : ini.r_section("edge").Data)
			{
				string64 a, b;
				if (_GetItemCount(*line.first, '-') != 2) continue;
				const int x = kind(_GetItem(*line.first, 0, a, '-')), y = kind(_GetItem(*line.first, 1, b, '-'));
				if (x >= 0 && y >= 0) edge[x * kinds + y] = float(atof(*line.second));
			}
			for (const auto& line : ini.r_section("hunts").Data)
			{
				const int x = kind(*line.first);
				for (int i = 0, n = _GetItemCount(*line.second); x >= 0 && i < n; ++i)
				{
					string64 name;
					const int y = kind(_GetItem(*line.second, i, name));
					if (y < 0) continue;
					foes[x * kinds + y] = foes[y * kinds + x] = 1;
				}
			}
		}
	};

	static const Table& table()
	{
		static const Table* t = nullptr;
		static u32 seen = 0;
		if (GammaTables::again(seen) || !t) t = xr_new<Table>(); // the old one stays: someone may still read it
		return *t;
	}

	static u32 pack(CBaseMonster& beast)
	{
		CMonsterSquad* squad = monster_squad().get_squad(&beast);
		return 1u + (squad ? squad->get_count(&beast, 40.f) : 0u);
	}

	Mood mood(CBaseMonster& who, const CEntityAlive& other, bool afraid)
	{
		if (!enabled) return Nothing;
		CBaseMonster* beast = smart_cast<CBaseMonster*>(const_cast<CEntityAlive*>(&other));
		const Table& t = table();
		if (!beast || !t.kinds) return Nothing;
		const u32 a = u32(who.monster_community->index()), b = u32(beast->monster_community->index());
		if (a >= t.kinds || b >= t.kinds || a == b || t.power[a] <= 0 || t.power[b] <= 0) return Nothing;
		const float ours = t.power[a] * pack(who) * t.edge[a * t.kinds + b], theirs = t.power[b] * pack(*beast) * t.edge[b * t.kinds + a];
		// a frightened beast needs more to calm down than a calm one to get frightened
		return ours < theirs * (afraid ? t.calms : t.gives_way) ? Afraid : Brave;
	}

	bool enemies(const CEntityAlive& who, const CEntityAlive& other)
	{
		if (!enabled) return false;
		const Table& t = table();
		const u32 a = u32(who.monster_community->index()), b = u32(other.monster_community->index());
		return a < t.kinds && b < t.kinds && t.foes[a * t.kinds + b];
	}

	float nose(CBaseMonster& who)
	{
		const Table& t = table();
		const u32 kind = u32(who.monster_community->index());
		return enabled && kind < t.kinds && t.eats[kind] > 0 ? t.smell : 0.f;
	}

	float appetite(CBaseMonster& who)
	{
		const Table& t = table();
		const u32 kind = u32(who.monster_community->index());
		return enabled && kind < t.kinds ? 1.f + t.eats[kind] : 1.f;
	}

	void eaten(const CEntityAlive& corpse)
	{
		if (corpse.m_fFood >= 1) return; // beasts forget a body with less than that
		luabind::functor<void> gone;
		if (ai().script_engine().functor("gre_beasts.eaten", gone)) gone(corpse.ID());
	}
}
