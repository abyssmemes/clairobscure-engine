#ifndef XRENGINE_ISHEDULED_H_INCLUDED
#define XRENGINE_ISHEDULED_H_INCLUDED

class ENGINE_API ISheduled
{
public:
	struct
	{
		u32 t_min : 14; // minimal bound of update time (sample: 20ms)
		u32 t_max : 14; // maximal bound of update time (sample: 200ms)
		u32 b_RT : 1;
		u32 b_locked : 1;
	} shedule;

#ifdef DEBUG
    u32 dbg_startframe;
    u32 dbg_update_shedule;
#endif

	ISheduled();
	virtual ~ISheduled();

	void shedule_register();
	void shedule_unregister();

	virtual float shedule_Scale() = 0;
	// Those who think cost a lot, so they share the time of a frame: 1 is the most urgent, 6 can wait.
	// 0 is a thing: it costs next to nothing and comes on time.
	virtual float shedule_Weight() { return 0.f; }
	virtual void shedule_Update(u32 dt);
	virtual shared_str shedule_Name() const { return shared_str("unknown"); };
	virtual bool shedule_Needed() = 0;
};

#endif // #ifndef XRENGINE_ISHEDULED_H_INCLUDED
