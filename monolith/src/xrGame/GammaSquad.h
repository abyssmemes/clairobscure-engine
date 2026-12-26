#pragma once
// A squad as one mind, after the squads of Days Gone: where its front is, how sure of itself it is and who goes
// around the enemy. It gives no orders: it only changes how good a cover looks to a member, the member decides.
// It knows only the places where its members remember the enemies.

class CAgentManager;
class CAI_Stalker;

class GammaSquad
{
	struct Flanker { u16 id; float side; };

	xr_vector<Flanker> flankers;
	Fvector enemy, axis; // the middle of the enemies, the way to them
	float front = 0.f; // how far along the way to the enemies the squad wants to be
	float sure = .5f; // 0 falls back, 1 presses on
	u32 most = 0, at = 0, roles = 0, moves = 0;
	u16 leader = u16(-1), mover = u16(-1);
	xr_vector<u16> holders; // the squad falls back by halves: these cover now
	struct Spot { Fvector place; u32 time; };
	xr_vector<Spot> graves; // where the squad lost its people
	u32 shaken = 0;
	void lead(const xr_vector<CAI_Stalker*>& own);
	bool holds(u16 id) const;
	bool ready = false;

public:
	static int enabled; // 2 also writes to the log

	void update(CAgentManager& manager);
	// 0 for a place that suits the squad, up to 1 for one that does not
	float price(const CAI_Stalker& who, const Fvector& place) const;
	float confidence() const { return sure; }
	u16 led_by() const { return leader; }
	void lost(const CAI_Stalker& who);
	bool covers(const CAI_Stalker& who) const; // a mate is on the way and needs covering fire
	bool may_move(const CAI_Stalker& who); // one at a time leaves the cover
};
