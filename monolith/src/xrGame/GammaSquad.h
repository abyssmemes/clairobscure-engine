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
	u32 most = 0, at = 0, roles = 0;
	bool ready = false;

public:
	static int enabled; // 2 also writes to the log

	void update(CAgentManager& manager);
	// 0 for a place that suits the squad, up to 1 for one that does not
	float price(const CAI_Stalker& who, const Fvector& place) const;
	float confidence() const { return sure; }
};
