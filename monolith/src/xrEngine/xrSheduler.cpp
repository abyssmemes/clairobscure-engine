#include "stdafx.h"
#include "../xrCore/GammaSampler.h"
#include "xrSheduler.h"
#include "xr_object.h"

//#define DEBUG_SCHEDULER

float psShedulerCurrent = 10.f;
float psShedulerTarget = 10.f;
const float psShedulerReaction = 0.1f;
// Milliseconds of a frame for the thoughts of all creatures. It used to grow to 66 under load, so the slower the
// frame was, the more it had to carry. Now a crowd thinks in turns and the frame stays short.
ENGINE_API int gre_ai_budget = 5;
static float extra = 0.f;
// How much longer than usual the pauses between thoughts have to be for all of them to fit into the time given.
ENGINE_API float gre_ai_pressure = 1.f;
ENGINE_API u32 gre_ai_count = 0;
ENGINE_API u64 gre_ai_spent = 0; // by those who think, processor ticks, for the log
ENGINE_API u32 gre_ai_thoughts[3] = {}; // for the log: how many, how late in all, the latest, milliseconds
BOOL g_bSheduleInProgress = FALSE;

//-------------------------------------------------------------------------------------
void CSheduler::Initialize()
{
	m_current_step_obj = NULL;
	m_processing_now = false;
}

void CSheduler::Destroy()
{
	internal_Registration();

	for (u32 it = 0; it < Items.size(); it++)
	{
		if (0 == Items[it].Object)
		{
			Items.erase(Items.begin() + it);
			it--;
		}
	}
#ifdef DEBUG
    if (!Items.empty())
    {
        string1024 _objects;
        _objects[0] = 0;

        Msg("! Sheduler work-list is not empty");
        for (u32 it = 0; it < Items.size(); it++)
            Msg("%s", Items[it].Object->shedule_Name().c_str());
    }
#endif // DEBUG
	ItemsRT.clear();
	Items.clear();
	ItemsProcessed.clear();
	Registration.clear();
}

void CSheduler::internal_Registration()
{
	for (u32 it = 0; it < Registration.size(); it++)
	{
		ItemReg& R = Registration[it];
		if (R.OP)
		{
			// register
			// search for paired "unregister"
			BOOL bFoundAndErased = FALSE;
			for (u32 pair = it + 1; pair < Registration.size(); pair++)
			{
				ItemReg& R_pair = Registration[pair];
				if ((!R_pair.OP) && (R_pair.Object == R.Object))
				{
					bFoundAndErased = TRUE;
					Registration.erase(Registration.begin() + pair);
					break;
				}
			}

			// register if non-paired
			if (!bFoundAndErased)
			{
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal register [%s][%x][%s]", *R.Object->shedule_Name(), R.Object, R.RT ? "true" : "false");
#endif // DEBUG_SCHEDULER
				internal_Register(R.Object, R.RT);
			}
#ifdef DEBUG_SCHEDULER
            else
                Msg("SCHEDULER: internal register skipped, because unregister found [%s][%x][%s]", "unknown", R.Object, R.RT ? "true" : "false");
#endif // DEBUG_SCHEDULER
		}
		else
		{
			// unregister
			internal_Unregister(R.Object, R.RT);
		}
	}
	Registration.clear();
}

void CSheduler::internal_Register(ISheduled* O, BOOL RT)
{
	VERIFY(!O->shedule.b_locked);
	if (RT)
	{
		// Fill item structure
		Item TNext;
		TNext.dwTimeForExecute = Device.dwTimeGlobal;
		TNext.dwTimeOfLastExecute = Device.dwTimeGlobal;
		TNext.Object = O;
		TNext.scheduled_name = O->shedule_Name();
		O->shedule.b_RT = TRUE;

		ItemsRT.push_back(TNext);
	}
	else
	{
		// Fill item structure
		Item TNext;
		TNext.dwTimeForExecute = Device.dwTimeGlobal;
		TNext.dwTimeOfLastExecute = Device.dwTimeGlobal;
		TNext.Object = O;
		TNext.scheduled_name = O->shedule_Name();
		O->shedule.b_RT = FALSE;

		// Insert into priority Queue
		Push(TNext);
	}
}

bool CSheduler::internal_Unregister(ISheduled* O, BOOL RT, bool warn_on_not_found)
{
	//the object may be already dead
	//VERIFY (!O->shedule.b_locked) ;
	if (RT)
	{
		for (u32 i = 0; i < ItemsRT.size(); i++)
		{
			if (ItemsRT[i].Object == O)
			{
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal unregister [%s][%x][%s]", "unknown", O, "true");
#endif // DEBUG_SCHEDULER
				ItemsRT.erase(ItemsRT.begin() + i);
				return (true);
			}
		}
	}
	else
	{
		for (u32 i = 0; i < Items.size(); i++)
		{
			if (Items[i].Object == O)
			{
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal unregister [%s][%x][%s]", *Items[i].scheduled_name, O, "false");
#endif // DEBUG_SCHEDULER
				Items[i].Object = NULL;
				return (true);
			}
		}
	}
	if (m_current_step_obj == O)
	{
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: internal unregister (self unregistering) [%x][%s]", O, "false");
#endif // DEBUG_SCHEDULER

		m_current_step_obj = NULL;
		return true;
	}

#ifdef DEBUG
    if (warn_on_not_found)
        Msg("! scheduled object %s tries to unregister but is not registered", *O->shedule_Name());
#endif // DEBUG

	return (false);
}

#ifdef DEBUG
bool CSheduler::Registered(ISheduled* object) const
{
    u32 count = 0;
    typedef xr_vector<Item> ITEMS;

    {
        ITEMS::const_iterator I = ItemsRT.begin();
        ITEMS::const_iterator E = ItemsRT.end();
        for (; I != E; ++I)
            if ((*I).Object == object)
            {
                // Msg ("0x%8x found in RT",object);
                count = 1;
                break;
            }
    }
    {
        ITEMS::const_iterator I = Items.begin();
        ITEMS::const_iterator E = Items.end();
        for (; I != E; ++I)
            if ((*I).Object == object)
            {
                // Msg ("0x%8x found in non-RT",object);
                VERIFY(!count);
                count = 1;
                break;
            }
    }

    {
        ITEMS::const_iterator I = ItemsProcessed.begin();
        ITEMS::const_iterator E = ItemsProcessed.end();
        for (; I != E; ++I)
            if ((*I).Object == object)
            {
                // Msg ("0x%8x found in process items",object);
                VERIFY(!count);
                count = 1;
                break;
            }
    }

    typedef xr_vector<ItemReg> ITEMS_REG;
    ITEMS_REG::const_iterator I = Registration.begin();
    ITEMS_REG::const_iterator E = Registration.end();
    for (; I != E; ++I)
    {
        if ((*I).Object == object)
        {
            if ((*I).OP)
            {
                // Msg ("0x%8x found in registration on register",object);
                VERIFY(!count);
                ++count;
            }
            else
            {
                // Msg ("0x%8x found in registration on UNregister",object);
                VERIFY(count == 1);
                --count;
            }
        }
    }

    if (!count && (m_current_step_obj == object))
    {
        VERIFY2(m_processing_now, "trying to unregister self unregistering object while not processing now");
        count = 1;
    }
    VERIFY(!count || (count == 1));
    return (count == 1);
}
#endif // DEBUG

void CSheduler::Register(ISheduled* A, BOOL RT)
{
#ifdef DEBUG
	VERIFY(!Registered(A));
#endif
	ItemReg R;
	R.OP = TRUE;
	R.RT = RT;
	R.Object = A;
	R.Object->shedule.b_RT = RT;

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: register [%s][%x]", *A->shedule_Name(), A);
#endif // DEBUG_SCHEDULER

	Registration.push_back(R);
}

void CSheduler::Unregister(ISheduled* A)
{
#ifdef DEBUG
	VERIFY(Registered(A));
#endif
#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: unregister [%s][%x]", *A->shedule_Name(), A);
#endif // DEBUG_SCHEDULER

	if (m_processing_now)
	{
		if (internal_Unregister(A, A->shedule.b_RT, false))
			return;
	}

	ItemReg R;
	R.OP = FALSE;
	R.RT = A->shedule.b_RT;
	R.Object = A;

	Registration.push_back(R);
}

void CSheduler::EnsureOrder(ISheduled* Before, ISheduled* After)
{
	VERIFY(Before->shedule.b_RT && After->shedule.b_RT);

	for (u32 i = 0; i < ItemsRT.size(); i++)
	{
		if (ItemsRT[i].Object == After)
		{
			Item A = ItemsRT[i];
			ItemsRT.erase(ItemsRT.begin() + i);
			ItemsRT.push_back(A);
			return;
		}
	}
}

void CSheduler::Push(Item& I)
{
	Items.push_back(I);
	std::push_heap(Items.begin(), Items.end());
}

void CSheduler::Pop()
{
	std::pop_heap(Items.begin(), Items.end());
	Items.pop_back();
}

static u32 PauseOf(ISheduled* object, float scale)
{
	const u32 least = _max(u32(30), object->shedule.t_min), most = _max(least, u32(1000 + object->shedule.t_max) / 2);
	return _min(most, least + u32(float(most - least) * _max(scale, 0.f)));
}

constexpr float LongestPause = 3000.f;
// Finds how much longer the pauses have to be, so that the thoughts of all just fit into the time given to them.
void CSheduler::ShareTime()
{
	static float frame = 16.f, each = 1.f, given = 5.f;
	static u32 at = 0;
	static u64 spent = 0;
	static u32 count = 0;
	frame += (Device.fTimeDelta * 1000.f - frame) * 0.05f;
	given += (psShedulerCurrent - given) * 0.05f;
	if (Device.dwTimeGlobal >= at && Device.dwTimeGlobal - at < 250) return;
	at = Device.dwTimeGlobal;
	if (gre_ai_count - count > 4)
	{
		each += (float(double(gre_ai_spent - spent) * 1000. / CPU::qpc_freq) / (gre_ai_count - count) - each) * 0.2f;
		spent = gre_ai_spent;
		count = gre_ai_count;
	}
	static xr_vector<std::pair<float, float>> all; // the usual pause and the weight
	all.clear();
	for (const Item& item : Items)
	{
		if (!item.Object || !item.Object->shedule_Needed()) continue;
		const float weight = item.Object->shedule_Weight();
		if (weight <= 0.f) continue;
		const float scale = item.Object->shedule_Scale();
		if (scale <= 2.25f || !GammaWorld::active()) all.push_back({float(PauseOf(item.Object, scale)), weight});
	}
	const float room = _max(given - 1.f, 1.f) / _max(frame, 1.f); // a millisecond is for the things
	auto needed = [&](float pressure)
	{
		float sum = 0.f;
		for (auto& [pause, weight] : all) sum += each / _min(pause * (1.f + (pressure - 1.f) * weight), LongestPause);
		return sum;
	};
	float low = 1.f, high = 30.f;
	if (needed(1.f) <= room) high = 1.f;
	for (int i = 0; i < 12 && high > 1.f; ++i)
	{
		const float middle = (low + high) * 0.5f;
		(needed(middle) > room ? low : high) = middle;
	}
	gre_ai_pressure += (high - gre_ai_pressure) * 0.5f;
	if (gre_ai_pressure < 1.02f) gre_ai_pressure = 1.f;
}

void CSheduler::ProcessStep()
{
	// Normal priority
	u32 dwTime = Device.dwTimeGlobal;
	CTimer eTimer;
	for (int i = 0; !Items.empty() && Top().dwTimeForExecute < dwTime; ++i)
	{
		u32 delta_ms = dwTime - Top().dwTimeForExecute;

		// Update
		Item T = Top();
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: process step [%s][%x][false]", *T.scheduled_name, T.Object);
#endif // DEBUG_SCHEDULER
		u32 Elapsed = dwTime - T.dwTimeOfLastExecute;
		bool condition;

		condition = (NULL == T.Object || !T.Object->shedule_Needed());
		if (condition)
		{
			// Erase element
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister [%s][%x][%s]", *T.scheduled_name, T.Object, "false");
#endif // DEBUG_SCHEDULER
			// if (T.Object)
			// Msg ("0x%08x UNREGISTERS because shedule_Needed() returned false",T.Object);
			// else
			// Msg ("UNREGISTERS unknown object");
			Pop();
			continue;
		}

		// Insert into priority Queue
		Pop();

		// Real update call
		// Msg ("------- %d:",Device.dwFrame);
#ifdef DEBUG
        T.Object->dbg_startframe = Device.dwFrame;
        eTimer.Start();
        // LPCSTR _obj_name = T.Object->shedule_Name().c_str();
#endif // DEBUG

		// Calc next update interval
		u32 dwMin = _max(u32(30), T.Object->shedule.t_min);
		u32 dwMax = (1000 + T.Object->shedule.t_max) / 2;
		float scale = T.Object->shedule_Scale();
		u32 dwUpdate = dwMin + iFloor(float(dwMax - dwMin) * scale);
		clamp(dwUpdate, u32(_max(dwMin, u32(20))), dwMax);
		// Thousands of zones of the one world lie far away. Nobody lives there while the player is not near,
		// so there is nothing for them to notice. The scale is the distance in units of 200 m.
		if (scale > 2.25f && GammaWorld::active()) dwUpdate = 15000 + (u32(size_t(T.Object) >> 4) & 8191);
		else if (gre_ai_budget && gre_ai_pressure > 1.f)
		{
			// Too many creatures for the time given: the near and the fighting ones keep their pace,
			// the others wait longer. Before that all waited alike, the anomalies too.
			const float weight = T.Object->shedule_Weight();
			const float longer = weight > 0.f ? 1.f + (gre_ai_pressure - 1.f) * weight : _min(gre_ai_pressure, 3.f);
			dwUpdate = _min(u32(dwUpdate * longer), _max(dwUpdate, u32(LongestPause)));
		}


		++gre_ai_thoughts[0];
		gre_ai_thoughts[1] += delta_ms;
		gre_ai_thoughts[2] = _max(gre_ai_thoughts[2], delta_ms);
		m_current_step_obj = T.Object;
		// try {
		{
			GammaSampler::Part part(*T.scheduled_name);
			const bool thinks = T.Object->shedule_Weight() > 0.f;
			const u64 began = CPU::QPC();
			T.Object->shedule_Update(clampr(Elapsed, u32(1), u32(_max(u32(T.Object->shedule.t_max), u32(1000)))));
			if (thinks) gre_ai_spent += CPU::QPC() - began, ++gre_ai_count;
		}
		if (!m_current_step_obj)
		{
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister (self unregistering) [%s][%x][%s]", *T.scheduled_name, T.Object, "false");
#endif // DEBUG_SCHEDULER
			continue;
		}
		// } catch (...) {
#ifdef DEBUG
		// Msg ("! xrSheduler: object '%s' raised an exception", _obj_name);
		// throw ;
#endif // DEBUG
		// }
		m_current_step_obj = NULL;

#ifdef DEBUG
		// u32 execTime = eTimer.GetElapsed_ms ();
#endif // DEBUG

		// Fill item structure
		Item TNext;
		TNext.dwTimeForExecute = dwTime + dwUpdate;
		TNext.dwTimeOfLastExecute = dwTime;
		TNext.Object = T.Object;
		TNext.scheduled_name = T.Object->shedule_Name();
		ItemsProcessed.push_back(TNext);


#ifdef DEBUG
		// u32 execTime = eTimer.GetElapsed_ms ();
        // VERIFY3 (T.Object->dbg_update_shedule == T.Object->dbg_startframe, "Broken sequence of calls to 'shedule_Update'", _obj_name );
        if (delta_ms > 3 * dwUpdate)
        {
            //Msg ("! xrSheduler: failed to shedule object [%s] (%dms)", _obj_name, delta_ms );
        }
        // if (execTime> 15) {
		// Msg ("* xrSheduler: too much time consumed by object [%s] (%dms)", _obj_name, execTime );
		// }
#endif // DEBUG

		//
		if (!gre_ai_budget && (i % 3) != (3 - 1))
			continue;

		if (Device.dwPrecacheFrame == 0 && CPU::QPC() > cycles_limit)
		{
			// we have maxed out the load - increase heap
			psShedulerTarget += (psShedulerReaction * 3);
			break;
		}
	}

	// Push "processed" back
	while (ItemsProcessed.size())
	{
		Push(ItemsProcessed.back());
		ItemsProcessed.pop_back();
	}

	// While the frame is short enough and the creatures are late with their thoughts, they get the spare time.
	static u32 seen[2] = {};
	static float late = 0.f;
	if (gre_ai_thoughts[0] < seen[0]) seen[0] = seen[1] = 0;
	const u32 thoughts = gre_ai_thoughts[0] - seen[0];
	late += ((thoughts ? float(gre_ai_thoughts[1] - seen[1]) / thoughts : 0.f) - late) * 0.05f;
	seen[0] = gre_ai_thoughts[0];
	seen[1] = gre_ai_thoughts[1];
	ShareTime();
	const bool crowded = late > 200.f || gre_ai_pressure > 1.3f;
	if (Device.fTimeDelta > 0.0325f || (late < 100.f && gre_ai_pressure < 1.05f)) extra -= 0.3f;
	else if (Device.fTimeDelta < 0.030f && crowded) extra += Device.fTimeDelta < 0.027f ? 0.3f : 0.1f;
	clamp(extra, 0.f, 2.f * gre_ai_budget);

	// always try to decrease target
	psShedulerTarget -= psShedulerReaction;
}

/*
void CSheduler::Switch ()
{
if (fibered)
{
fibered = FALSE;
SwitchToFiber (fiber_main);
}
}
*/
void CSheduler::Update()
{
	R_ASSERT(Device.Statistic);
	// Initialize
	Device.Statistic->Sheduler.Begin();
	cycles_start = CPU::QPC();
	cycles_limit = CPU::qpc_freq * u64(iCeil(psShedulerCurrent)) / 1000i64 + cycles_start;
	internal_Registration();
	g_bSheduleInProgress = TRUE;

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: PROCESS STEP %d", Device.dwFrame);
#endif // DEBUG_SCHEDULER
	// Realtime priority
	m_processing_now = true;
	u32 dwTime = Device.dwTimeGlobal;
	for (u32 it = 0; it < ItemsRT.size(); it++)
	{
		Item& T = ItemsRT[it];
		R_ASSERT(T.Object);
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: process step [%s][%x][true]", *T.Object->shedule_Name(), T.Object);
#endif // DEBUG_SCHEDULER
		if (!T.Object->shedule_Needed())
		{
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister [%s][%x][%s]", *T.Object->shedule_Name(), T.Object, "false");
#endif // DEBUG_SCHEDULER
			T.dwTimeOfLastExecute = dwTime;
			continue;
		}

		u32 Elapsed = dwTime - T.dwTimeOfLastExecute;
#ifdef DEBUG
        VERIFY(T.Object->dbg_startframe != Device.dwFrame);
        T.Object->dbg_startframe = Device.dwFrame;
#endif
		{
			GammaSampler::Part part(*T.scheduled_name);
			T.Object->shedule_Update(Elapsed);
		}
		T.dwTimeOfLastExecute = dwTime;
	}

	// The player jumped to another place: those who slept there have to notice it.
	static Fvector eye = {0, 0, 0};
	if (GammaWorld::active() && eye.distance_to_sqr(Device.vCameraPosition) > 100.f * 100.f)
	{
		// Only those around, and the far ones step back: thousands of them would keep the near waiting for seconds.
		for (Item& item : Items)
		{
			if (!item.Object) continue;
			if (item.Object->shedule_Scale() < 2.25f) item.dwTimeForExecute = _min(item.dwTimeForExecute, dwTime + ::Random.randI(300));
			else item.dwTimeForExecute = _max(item.dwTimeForExecute, dwTime + 4000 + ::Random.randI(15000));
		}
		std::make_heap(Items.begin(), Items.end());
	}
	eye = Device.vCameraPosition;

	// Normal (sheduled)
	ProcessStep();
	m_processing_now = false;
#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: PROCESS STEP FINISHED %d", Device.dwFrame);
#endif // DEBUG_SCHEDULER
	clamp(psShedulerTarget, 3.f, gre_ai_budget ? float(gre_ai_budget) + extra : 66.f);
	psShedulerCurrent = 0.9f * psShedulerCurrent + 0.1f * psShedulerTarget;
	Device.Statistic->fShedulerLoad = psShedulerCurrent;

	// Finalize
	g_bSheduleInProgress = FALSE;
	internal_Registration();
	Device.Statistic->Sheduler.End();
}

#include "bone.h"
ENGINE_API BoneCallback gre_bones_apart[4] = {};
