#pragma	once

class smapvis : public R_feedback
{
public:
	enum
	{
		state_counting = 0,
		state_working = 1,
		state_usingTC = 3,
	} state;

	xr_vector<dxRender_Visual*> invisible;

	u32 frame_sleep;
	u32 test_count;
	u32 test_current;
	dxRender_Visual* testQ_V;
	u32 testQ_id;
	bool asked = false; // the card has not answered yet
	u32 asked_born = 0;
public:
	smapvis();
	~smapvis();

	void invalidate();
	void begin(); // should be called before 'marker++' and before graph-build
	void end();
	void mark();
	void flushoccq(); // takes the answer if it is there, never waits

	void resetoccq(); // forgets the question that is still open

	IC bool sleep() { return Device.dwFrame > frame_sleep; }

	virtual void rfeedback_static(dxRender_Visual* V);
};
