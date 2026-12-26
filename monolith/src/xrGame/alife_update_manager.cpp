////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_update_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator update manager
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "GammaCoop.h"
#include "../xrCore/GammaSampler.h"
#include "GammaMemo.h"
#include "GammaPlace.h"
#include "ai_object_location.h"
#include "Actor.h"
#include "../xrCDB/GammaCollision.h"
#include "level_graph.h"
#include "game_level_cross_table.h"
#include "alife_update_manager.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_graph_registry.h"
#include "alife_schedule_registry.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "ef_storage.h"
#include "xrserver.h"
#include "level.h"
#include "graph_engine.h"
#include "../xrEngine/x_ray.h"
#include "restriction_space.h"
#include "profiler.h"
#include "mt_config.h"

using namespace ALife;
#ifdef	ENGINE_LUA_ALIFE_UPDAGE_MANAGER_CALLBACKS
 //Alundaio
#endif

extern string_path g_last_saved_game;

class CSwitchPredicate
{
private:
	CALifeSwitchManager* m_switch_manager;

public:
	IC CSwitchPredicate(CALifeSwitchManager* switch_manager)
	{
		m_switch_manager = switch_manager;
	}

	IC bool operator()(CALifeLevelRegistry::_iterator& i, u64 cycle_count, bool) const
	{
		if ((*i).second->m_switch_counter == cycle_count)
			return (false);

		(*i).second->m_switch_counter = cycle_count;
		return (true);
	}

	IC void operator()(CALifeLevelRegistry::_iterator& i, u64 cycle_count) const
	{
		CSE_ALifeDynamicObject* object = (*i).second;
		string256 name = "";
		if (GammaSampler::active()) xr_sprintf(name, "%s, online %d", object->name_replace(), int(object->m_bOnline));
		GammaSampler::Part part(name);
		m_switch_manager->switch_object(object);
	}
};

CALifeUpdateManager::CALifeUpdateManager(xrServer* server, LPCSTR section) :
	CALifeSwitchManager(server, section),
	CALifeSurgeManager(server, section),
	CALifeStorageManager(server, section),
	CALifeSimulatorBase(server, section)
{
	shedule.t_min = pSettings->r_s32(section, "schedule_min");
	shedule.t_max = pSettings->r_s32(section, "schedule_max");
	shedule_register();

	m_max_process_time = pSettings->r_s32(section, "process_time");
	m_update_monster_factor = pSettings->r_float(section, "update_monster_factor");
	m_objects_per_update = pSettings->r_u32(section, "objects_per_update");
	m_changing_level = false;
	m_first_time = true;
}

CALifeUpdateManager::~CALifeUpdateManager()
{
	shedule_unregister();
	Device.remove_from_seq_parallel(
		fastdelegate::FastDelegate0<>(
			this,
			&CALifeUpdateManager::update
		)
	);
}

float CALifeUpdateManager::shedule_Scale()
{
	// The whole world is looked over in small pieces, so the pieces have to come often.
	if (GammaWorld::active()) return 0.f;
	return (.5f); // (schedule_min + schedule_max)*0.5f
}

// Looking over the whole world takes many seconds. After a jump the surroundings of the player go first.
void CALifeUpdateManager::update_near()
{
	static Fvector place = {0, 0, 0};
	static xr_vector<std::pair<float, ALife::_OBJECT_ID>> list; // the nearest is the last
	static u32 began = 0, count = 0;
	const Fvector now = graph().actor()->o_Position;
	const bool jump = now.distance_to_sqr(place) > 100.f * 100.f;
	place = now;
	if (jump)
	{
		list.clear();
		for (const auto& it : graph().level().objects())
		{
			const float away = it.second->o_Position.distance_to(now);
			if (!it.second->m_bOnline && away < online_distance()) list.emplace_back(-away, it.first);
		}
		std::sort(list.begin(), list.end());
		began = Device.dwTimeGlobal;
		count = u32(list.size());
	}
	if (list.empty()) return;
	CTimer timer;
	timer.Start();
	while (!list.empty() && timer.GetElapsed_sec() < .006f)
	{
		CSE_ALifeDynamicObject* object = objects().object(list.back().second, true);
		list.pop_back();
		if (object) switch_object(object);
	}
	if (list.empty()) Msg("* GRE life: %u things around are here after %u ms", count, Device.dwTimeGlobal - began);
}

void CALifeUpdateManager::update_switch()
{
	init_ef_storage();
	if (GammaWorld::active() && graph().actor()) update_near();

	GammaSampler::Part part("life: near or far");
	GammaMemo::report();
	START_PROFILE("ALife/switch")
		;
		// While the world appears everything is looked over at once. One world holds twenty thousand things and what is
		// near has its own list, so there the first frames are enough: the other fifty took 60 ms each.
		graph().level().update(CSwitchPredicate(this), Device.dwPrecacheFrame > (GammaWorld::active() ? 50u : 0u));
	STOP_PROFILE
}

void CALifeUpdateManager::update_scheduled(bool init_ef)
{
	if (init_ef)
		init_ef_storage();

	GammaSampler::Part part("life: squads and places");
	START_PROFILE("ALife/scheduled")
		;
		scheduled().update();
	STOP_PROFILE
}

void CALifeUpdateManager::update()
{
	update_switch();
	if (GammaCoop::guest()) return; // the host lives for all
	if (GammaWorld::active())
	{
		// Squads keep their old pace, but a few come every time instead of all twenty at every eighth.
		static u32 owed = 0;
		owed += scheduled().objects_per_update();
		GammaSampler::Part part("life: squads and places");
		scheduled().update(owed / 8);
		owed %= 8;
		return;
	}
	update_scheduled(false);
}

void CALifeUpdateManager::shedule_Update(u32 dt)
{
	ISheduled::shedule_Update(dt);

	if (!initialized())
		return;

	if (!m_first_time && g_mt_config.test(mtALife))
	{
		Device.seqParallel.push_back(
			fastdelegate::FastDelegate0<>(
				this,
				&CALifeUpdateManager::update
			)
		);
		return;
	}

	m_first_time = false;

	START_PROFILE("ALife/update")
		update();
	STOP_PROFILE
}

void CALifeUpdateManager::set_process_time(int microseconds)
{
	// Without the brackets the limit was 900 seconds, so every object of the world was looked over at once.
	// One world has many times more to look over than a location, so its piece is larger.
	if (GammaWorld::active()) microseconds = _max(microseconds, 3000);
	graph().set_process_time((float(microseconds) - float(microseconds) * update_monster_factor()) / 1000000.f);
}

void CALifeUpdateManager::objects_per_update(const u32& objects_per_update)
{
	scheduled().objects_per_update(objects_per_update);
}

void CALifeUpdateManager::init_ef_storage() const
{
	ai().ef_storage().alife_evaluation(true);
}

void GammaWorld::settle(Fvector& position, u32& level_vertex_id, GameGraph::_GRAPH_ID& game_vertex_id)
{
	if (!ai().get_game_graph() || !ai().game_graph().valid_vertex_id(game_vertex_id)) return;
	const auto* vertex = ai().game_graph().vertex(game_vertex_id);
	const auto& world = places(*ai().game_graph().header().level(vertex->level_id()).name());
	const Fvector& place = vertex->level_point();
	const auto away = [&](const Fvector& offset)
	{
		return _sqr(position.x + offset.x - place.x) + _sqr(position.z + offset.z - place.z);
	};
	float best = away(Fvector().set(0, 0, 0));
	const Location* home = nullptr;
	for (const auto& l : world)
		if (l.distance(place) < 1.f && away(l.offset) < best)
		{
			best = away(l.offset);
			home = &l;
		}
	if (!home) return;
	position.add(home->offset);
	level_vertex_id = vertex->level_vertex_id();
	// A new game creates things before the level is there.
	const CLevelGraph* graph = ai().get_level_graph();
	if (graph && graph->level_id() == vertex->level_id() && graph->valid_vertex_position(position))
	{
		const u32 cell = graph->vertex_id(position);
		if (graph->valid_vertex_id(cell))
		{
			level_vertex_id = cell;
			game_vertex_id = ai().cross_table().vertex(cell).game_vertex_id();
		}
	}
	static u32 moved = 0;
	if (!(moved++ % 1000)) Msg("* GRE world: %u places of old locations moved, now in %s", moved, home->name.c_str());
}

namespace
{
struct
{
	bool waits = false;
	Fvector position, angles;
	u32 cell;
	GameGraph::_GRAPH_ID game;
} passage;
}

void GammaPlace::floor(const Fvector& there)
{
	if (GammaWorld::active()) GammaCollision::arrive(there);
}

// The other side of a door may be in memory already: then one simply appears there.
void GammaPlace::pass()
{
	if (!passage.waits) return;
	passage.waits = false;
	CActor* actor = Actor();
	if (!actor || !actor->g_Alive()) return;
	const u32 began = GetTickCount();
	floor(passage.position);
	const Fvector from = actor->Position();
	actor->MoveActor(passage.position, passage.angles);
	// Scripts ask at once where the player is.
	if (ai().level_graph().valid_vertex_id(passage.cell)) actor->ai_location().level_vertex(passage.cell);
	actor->ai_location().game_vertex(passage.game);
	Msg("* GRE world: passed to %.1f %.1f %.1f in %u ms", VPUSH(passage.position), GetTickCount() - began);
	::luabind::functor<void> passed;
	if (ai().script_engine().functor("gre_world.passed", passed)) passed(from, passage.position);
}

bool CALifeUpdateManager::change_level(NET_Packet& net_packet)
{
	if (m_changing_level)
		return (false);

	// A game of a few locations has ways to those that were left out
	{
		const u32 start = net_packet.r_tell();
		GameGraph::_GRAPH_ID game;
		u32 where;
		net_packet.r(&game, sizeof(game));
		net_packet.r(&where, sizeof(where));
		net_packet.r_seek(start);
		const auto& map = ai().game_graph();
		if (!map.valid_vertex_id(game) || !GammaWorld::active() && map.vertex(game)->level_id() == ai().level_graph().level_id() && !ai().level_graph().valid_vertex_id(where))
		{
			Msg("! GRE: this map has no place %u, the player stays", u32(game));
			return false;
		}
		if (ai().game_graph().valid_vertex_id(game))
		{
			const auto& level = ai().game_graph().header().level(ai().game_graph().vertex(game)->level_id());
			string_path name, file;
			strconcat(sizeof(name), name, *level.name(), "\\level");
			if (!FS.exist(file, "$game_levels$", name))
			{
				Msg("! GRE: the level %s is not in this game", *level.name());
				return false;
			}
		}
	}

	if (GammaWorld::active() && graph().actor()->m_holderID == 0xffff)
	{
		const u32 start = net_packet.r_tell();
		GameGraph::_GRAPH_ID game;
		u32 cell;
		Fvector position, angles;
		net_packet.r(&game, sizeof(game));
		net_packet.r(&cell, sizeof(cell));
		net_packet.r_vec3(position);
		net_packet.r_vec3(angles);
		net_packet.r_seek(start);
		if (ai().game_graph().valid_vertex_id(game) &&
			ai().game_graph().vertex(game)->level_id() == ai().level_graph().level_id())
		{
			GammaWorld::settle(position, cell, game);
			passage.position = position;
			passage.angles = angles;
			passage.cell = cell;
			passage.game = game;
			passage.waits = true;
			return false;
		}
	}

#ifdef	ENGINE_LUA_ALIFE_UPDAGE_MANAGER_CALLBACKS
	::luabind::functor<void> funct;
	if (ai().script_engine().functor("_G.CALifeUpdateManager__on_before_change_level", funct))
		funct(&net_packet);
#endif

	//	prepare_objects_for_save		();
	// we couldn't use prepare_objects_for_save since we need 
	// get updates from client 
	// then change actor server entity 
	// then call client net_Save 
	// then restore actor server entity 
	Level().ClientSend();

	m_changing_level = true;

	GameGraph::_GRAPH_ID safe_graph_vertex_id = graph().actor()->m_tGraphID;
	u32 safe_level_vertex_id = graph().actor()->m_tNodeID;
	Fvector safe_position = graph().actor()->o_Position;
	Fvector safe_angles = graph().actor()->o_Angle;
	SRotation safe_torso = graph().actor()->o_torso;

	GameGraph::_GRAPH_ID holder_safe_graph_vertex_id = GameGraph::_GRAPH_ID(-1);
	u32 holder_safe_level_vertex_id = u32(-1);
	Fvector holder_safe_position = Fvector().set(flt_max,flt_max,flt_max);
	Fvector holder_safe_angles = Fvector().set(flt_max,flt_max,flt_max);
	CSE_ALifeObject* holder = 0;

	net_packet.r(&graph().actor()->m_tGraphID, sizeof(graph().actor()->m_tGraphID));
	net_packet.r(&graph().actor()->m_tNodeID, sizeof(graph().actor()->m_tNodeID));
	net_packet.r_vec3(graph().actor()->o_Position);
	GammaWorld::settle(graph().actor()->o_Position, graph().actor()->m_tNodeID, graph().actor()->m_tGraphID);
	net_packet.r_vec3(graph().actor()->o_Angle);

	Level().ClientSave();

	graph().actor()->o_torso.yaw = graph().actor()->o_Angle.y;
	graph().actor()->o_torso.pitch = graph().actor()->o_Angle.x;
	graph().actor()->o_torso.roll = 0.f;

	if (graph().actor()->m_holderID != 0xffff)
	{
		holder = objects().object(graph().actor()->m_holderID);

		holder_safe_graph_vertex_id = holder->m_tGraphID;
		holder_safe_level_vertex_id = holder->m_tNodeID;
		holder_safe_position = holder->o_Position;
		holder_safe_angles = holder->o_Angle;

		holder->m_tGraphID = graph().actor()->m_tGraphID;
		holder->m_tNodeID = graph().actor()->m_tNodeID;
		holder->o_Position = graph().actor()->o_Position;
		holder->o_Angle = graph().actor()->o_Angle;
	}

	string256 autoave_name;
	strconcat(sizeof(autoave_name), autoave_name, Core.UserName, " - ", "autosave");
	LPCSTR temp0 = strstr(**m_server_command_line, "/");
	VERIFY(temp0);
	string256 temp;
	*m_server_command_line = strconcat(sizeof(temp), temp, autoave_name, temp0);

	save(autoave_name);

	graph().actor()->m_tGraphID = safe_graph_vertex_id;
	graph().actor()->m_tNodeID = safe_level_vertex_id;
	graph().actor()->o_Position = safe_position;
	graph().actor()->o_Angle = safe_angles;
	graph().actor()->o_torso = safe_torso;

	if (graph().actor()->m_holderID != 0xffff)
	{
		VERIFY(holder);
		holder->m_tGraphID = holder_safe_graph_vertex_id;
		holder->m_tNodeID = holder_safe_level_vertex_id;
		holder->o_Position = holder_safe_position;
		holder->o_Angle = holder_safe_angles;
	}

	return (true);
}

#include "../xrEngine/igame_persistent.h"

void CALifeUpdateManager::new_game(LPCSTR save_name)
{
	//	g_pGamePersistent->LoadTitle		("st_creating_new_game");
	g_pGamePersistent->LoadTitle();
	Msg("* Creating new game...");

	unload();
	reload(m_section);
	spawns().load(save_name);
	graph().on_load();
	server().PerformIDgen(0x0000);
	time_manager().init(m_section);
	VERIFY(can_register_objects());

	can_register_objects(false);
	spawn_new_objects();
	can_register_objects(true);

	CALifeObjectRegistry::OBJECT_REGISTRY::iterator I = objects().objects().begin();
	CALifeObjectRegistry::OBJECT_REGISTRY::iterator E = objects().objects().end();
	for (; I != E; ++I)
		(*I).second->on_register();

#ifdef DEBUG
	save								(save_name);
#endif // #ifdef DEBUG

	Msg("* New game is successfully created!");
}

void CALifeUpdateManager::load(LPCSTR game_name, bool no_assert, bool new_only)
{
	//	g_pGamePersistent->LoadTitle		("st_loading_alife_simulator");
	g_pGamePersistent->LoadTitle();

#ifdef DEBUG
	Memory.mem_compact					();
	size_t									memory_usage = Memory.mem_usage();
#endif

	xr_strcpy(g_last_saved_game, game_name);

	if (new_only || !CALifeStorageManager::load(game_name))
	{
		R_ASSERT3(new_only || no_assert && xr_strlen(game_name), "Cannot find the specified saved game ", game_name);
		new_game(game_name);
	}

	if (g_pGameLevel)
		Level().OnAlifeSimulatorLoaded();

#ifdef DEBUG
	Msg									("* Loading alife simulator is successfully completed (%7.3f Mb)",float(Memory.mem_usage() - memory_usage)/1048576.0);
#endif
	//	g_pGamePersistent->LoadTitle		("st_server_connecting");
	g_pGamePersistent->LoadTitle(true, g_pGameLevel->name());
}

void CALifeUpdateManager::reload(LPCSTR section)
{
	CALifeSimulatorBase::reload(section);
	set_process_time((int)m_max_process_time);
	objects_per_update(m_objects_per_update);
}

bool CALifeUpdateManager::load_game(LPCSTR game_name, bool no_assert)
{
	{
		string_path temp, file_name;
		strconcat(sizeof(temp), temp, game_name,SAVE_EXTENSION);
		FS.update_path(file_name, "$game_saves$", temp);
		if (!FS.exist(file_name))
		{
			R_ASSERT3(no_assert, "There is no saved game ", file_name);
			return (false);
		}
	}
	string512 S, S1;
	xr_strcpy(S, **m_server_command_line);
	LPSTR temp = strchr(S, '/');
	R_ASSERT2(temp, "Invalid server options!");
	strconcat(sizeof(S1), S1, game_name, temp);
	*m_server_command_line = S1;
	return (true);
}

void CALifeUpdateManager::set_switch_online(ALife::_OBJECT_ID id, bool value)
{
	CSE_ALifeDynamicObject* object = objects().object(id);
	VERIFY(object);
	object->can_switch_online(value);
}

void CALifeUpdateManager::set_switch_offline(ALife::_OBJECT_ID id, bool value)
{
	CSE_ALifeDynamicObject* object = objects().object(id);
	VERIFY(object);
	object->can_switch_offline(value);
}

void CALifeUpdateManager::set_interactive(ALife::_OBJECT_ID id, bool value)
{
	CSE_ALifeDynamicObject* object = objects().object(id);
	VERIFY(object);
	object->interactive(value);
}

void CALifeUpdateManager::jump_to_level(LPCSTR level_name) const
{
	const CGameGraph::SLevel& level = ai().game_graph().header().level(level_name);
	GameGraph::_GRAPH_ID dest = GameGraph::_GRAPH_ID(-1);
	GraphEngineSpace::CGameLevelParams evaluator(level.id());
	bool failed = !ai().graph_engine().search(ai().game_graph(), graph().actor()->m_tGraphID, GameGraph::_GRAPH_ID(-1),
	                                          0, evaluator);
	if (failed)
	{
#ifndef MASTER_GOLD
		Msg								("! Cannot build path via game graph from the current level to the level %s!",level_name);
#endif // #ifndef MASTER_GOLD
		float min_dist = flt_max;
		Fvector current = ai().game_graph().vertex(graph().actor()->m_tGraphID)->game_point();
		GameGraph::_GRAPH_ID n = ai().game_graph().header().vertex_count();
		for (GameGraph::_GRAPH_ID i = 0; i < n; ++i)
			if (ai().game_graph().vertex(i)->level_id() == level.id())
			{
				float distance = ai().game_graph().vertex(i)->game_point().distance_to_sqr(current);
				if (distance < min_dist)
				{
					min_dist = distance;
					dest = i;
				}
			}
		if (!ai().game_graph().vertex(dest))
		{
			Msg("! There is no game vertices on the level %s, cannot jump to the specified level", level_name);
			return;
		}
	}
	else
		dest = (GameGraph::_GRAPH_ID)evaluator.selected_vertex_id();
	NET_Packet net_packet;
	net_packet.w_begin(M_CHANGE_LEVEL);
	net_packet.w(&dest, sizeof(dest));

	u32 vertex_id = ai().game_graph().vertex(dest)->level_vertex_id();
	net_packet.w(&vertex_id, sizeof(vertex_id));

	Fvector level_point = ai().game_graph().vertex(dest)->level_point();
	net_packet.w(&level_point, sizeof(level_point));
	net_packet.w_vec3(Fvector().set(0.f, 0.f, 0.f));
	Level().Send(net_packet, net_flags(TRUE));
}

void CALifeUpdateManager::teleport_object(ALife::_OBJECT_ID id, GameGraph::_GRAPH_ID game_vertex_id,
                                          u32 level_vertex_id, const Fvector& position)
{
	CSE_ALifeDynamicObject* object = objects().object(id, true);
	if (!object)
	{
		Msg("! cannot teleport entity with id %d", id);
		return;
	}

#ifdef DEBUG
	if (psAI_Flags.test(aiALife)) {
		Msg									("[LSS] teleporting object [%s][%s][%d] from level [%s], position [%f][%f][%f] to level [%s], position [%f][%f][%f]",
			object->name_replace(),
			*object->s_name,
			object->ID,
			*(ai().game_graph().header().level(ai().game_graph().vertex(object->m_tGraphID)->level_id()).name()),
			VPUSH(ai().game_graph().vertex(object->m_tGraphID)->level_point()),
			*(ai().game_graph().header().level(ai().game_graph().vertex(game_vertex_id)->level_id()).name()),
			VPUSH(ai().game_graph().vertex(game_vertex_id)->level_point())
		);
	}
#endif

	if (object->m_bOnline)
		switch_offline(object);
	graph().change(object, object->m_tGraphID, game_vertex_id);
	object->m_tNodeID = level_vertex_id;
	object->o_Position = position;
	CSE_ALifeMonsterAbstract* monster_abstract = smart_cast<CSE_ALifeMonsterAbstract*>(object);
	if (monster_abstract)
		monster_abstract->m_tNextGraphID = object->m_tGraphID;
}

void CALifeUpdateManager::add_restriction(ALife::_OBJECT_ID id, ALife::_OBJECT_ID restriction_id,
                                          const RestrictionSpace::ERestrictorTypes& restriction_type)
{
	CSE_ALifeDynamicObject* object = objects().object(id, true);
	if (!object)
	{
		Msg(
			"! cannot add restriction with id %d to the entity with id %d, because there is no creature with the specified id",
			restriction_id, id);
		return;
	}

	CSE_ALifeDynamicObject* object_restrictor = objects().object(restriction_id, true);
	if (!object_restrictor)
	{
		Msg(
			"! cannot add restriction with id %d to the entity with id %d, because there is no space restrictor with the specified id",
			restriction_id, id);
		return;
	}

	CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
	if (!creature)
	{
		Msg(
			"! cannot add restriction with id %d to the entity with id %d, because there is an object with the specified id, but it is not a creature",
			restriction_id, id);
		return;
	}

	CSE_ALifeSpaceRestrictor* restrictor = smart_cast<CSE_ALifeSpaceRestrictor*>(object_restrictor);
	if (!restrictor)
	{
		Msg(
			"! cannot add restriction with id %d to the entity with id %d, because there is an object with the specified id, but it is not a space restrictor",
			restriction_id, id);
		return;
	}

	switch (restriction_type)
	{
	case RestrictionSpace::eRestrictorTypeOut:
		{
#ifdef DEBUG
			if (std::find(creature->m_dynamic_out_restrictions.begin(),creature->m_dynamic_out_restrictions.end(),restriction_id) != creature->m_dynamic_out_restrictions.end()) {
				Msg							("! cannot add out-restriction with id %d, name %s to the entity with id %d, name %s, because it is already added",restriction_id,restrictor->name_replace(),id,creature->name_replace());
				return;
			}
#endif

			creature->m_dynamic_out_restrictions.push_back(restriction_id);

			break;
		}
	case RestrictionSpace::eRestrictorTypeIn:
		{
#ifdef DEBUG
			if (std::find(creature->m_dynamic_in_restrictions.begin(),creature->m_dynamic_in_restrictions.end(),restriction_id) != creature->m_dynamic_in_restrictions.end()) {
				LogStackTrace				("cannot add in-restriction stack trace");
				Msg							("! cannot add in-restriction with id %d, name %s to the entity with id %d, name %s, because it is already added",restriction_id,restrictor->name_replace(),id,creature->name_replace());
				Msg							("! Please report this log file to Lain");
				return;
			}
#endif

			creature->m_dynamic_in_restrictions.push_back(restriction_id);

			break;
		}
	default:
		{
			Msg("! Invalid restriction type!");
			return;
		}
	}
}

void CALifeUpdateManager::remove_restriction(ALife::_OBJECT_ID id, ALife::_OBJECT_ID restriction_id,
                                             const RestrictionSpace::ERestrictorTypes& restriction_type)
{
	CSE_ALifeDynamicObject* object = objects().object(id, true);
	if (!object)
	{
		Msg(
			"! cannot remove restriction with id %d to the entity with id %d, because there is no creature with the specified id",
			restriction_id, id);
		return;
	}

	CSE_ALifeDynamicObject* object_restrictor = objects().object(restriction_id, true);
	if (!object_restrictor)
	{
		Msg(
			"! cannot remove restriction with id %d to the entity with id %d, because there is no space restrictor with the specified id",
			restriction_id, id);
		return;
	}

	CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
	if (!creature)
	{
		Msg(
			"! cannot remove restriction with id %d to the entity with id %d, because there is an object with the specified id, but it is not a creature",
			restriction_id, id);
		return;
	}

	CSE_ALifeSpaceRestrictor* restrictor = smart_cast<CSE_ALifeSpaceRestrictor*>(object_restrictor);
	if (!restrictor)
	{
		Msg(
			"! cannot remove restriction with id %d to the entity with id %d, because there is an object with the specified id, but it is not a space restrictor",
			restriction_id, id);
		return;
	}

	switch (restriction_type)
	{
	case RestrictionSpace::eRestrictorTypeOut:
		{
			xr_vector<ALife::_OBJECT_ID>::iterator I = std::find(creature->m_dynamic_out_restrictions.begin(),
			                                                     creature->m_dynamic_out_restrictions.end(),
			                                                     restriction_id);
			if (I == creature->m_dynamic_out_restrictions.end())
			{
				Msg(
					"~ cannot remove restriction with id [%d][%s] to the entity with id [%d][%s], because it is not added",
					restriction_id, object_restrictor->name_replace(), id, object->name_replace());
				return;
			}

			creature->m_dynamic_out_restrictions.erase(I);

			break;
		}
	case RestrictionSpace::eRestrictorTypeIn:
		{
			xr_vector<ALife::_OBJECT_ID>::iterator I = std::find(creature->m_dynamic_in_restrictions.begin(),
			                                                     creature->m_dynamic_in_restrictions.end(),
			                                                     restriction_id);
			if (I == creature->m_dynamic_in_restrictions.end())
			{
				Msg(
					"~ cannot remove restriction with id [%d][%s] to the entity with id [%d][%s], because it is not added",
					restriction_id, object_restrictor->name_replace(), id, object->name_replace());
				return;
			}

			creature->m_dynamic_in_restrictions.erase(I);

			break;
		}
	default:
		{
			Msg("! Invalid restriction type!");
			return;
		}
	}
}

void CALifeUpdateManager::remove_all_restrictions(ALife::_OBJECT_ID id,
                                                  const RestrictionSpace::ERestrictorTypes& restriction_type)
{
	CSE_ALifeDynamicObject* object = objects().object(id, true);
	if (!object)
	{
		Msg("! cannot remove restrictions to the entity with id %d, because there is no creature with the specified id",
		    id);
		return;
	}

	CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
	if (!creature)
	{
		Msg(
			"! cannot remove restriction to the entity with id %d, because there is an object with the specified id, but it is not a creature",
			id);
		return;
	}

	switch (restriction_type)
	{
	case RestrictionSpace::eRestrictorTypeOut:
		{
			creature->m_dynamic_out_restrictions.clear();
			break;
		}
	case RestrictionSpace::eRestrictorTypeIn:
		{
			creature->m_dynamic_in_restrictions.clear();
			break;
		}
	default: NODEFAULT;
	}
}
