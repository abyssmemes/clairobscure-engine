#pragma once
#include "../xrCore/xrCore.h"
#include "../xrCore/_matrix.h"

class IRenderVisual;

// A small three-dimensional picture that needs no level: the place behind the menu, the thing to turn around while the
// game loads, the person being made. xrGame says what is on it, the renderer draws it.
struct GammaStage
{
	struct Model
	{
		shared_str visual;
		shared_str motions; // names through a comma, the first one that the model has is played
		shared_str hide; // bones that are not shown, through a comma
		Fvector at = {0, 0, 0};
		float yaw = 0, pitch = 0, roll = 0;
		int holder = -1; // what is in the hands of that model
		Fmatrix grip = Fidentity;
		float size = 0; // of its ball on the stage; 0 keeps metres and stands with the feet at the point
		IRenderVisual* made = nullptr;
		bool ready = false, failed = false, hidden = false;
		bool again = false; // other motions were given
		float pose = -1; // seconds from the beginning of the motion where it stays for ever, -1 lives
		float pace = 0; // metres a second at which the feet of its motion do not slide
	};
	xr_vector<Model> models;
	shared_str scenery; // file in configs, made by tools/menu-scene.mjs
	Fvector eye = {0, 1.6f, -4}, look = {0, 1, 0};
	float fov = 40, shift = 0, rise = 0; // shift and rise move the middle of the picture, in halves of the screen
	Fvector sun = {-.5f, -.5f, -.7f}; // where its light goes
	float power = 3, around = .35f, rim = 1;
	float fog = .012f, fogHeight = 25, sky = 1; // sky 0 is a black room
	float colour = 0, shade = 1, grain = 1;
	// the air: night, clouds, rain, lightning, wind, leaves, fireflies and dust
	float night = 0, cover = .3f, rain = 0, flash = 0, wind = .3f, leaves = 0, flies = 0, dust = 0;
	xr_vector<float> ground; // heights of the scenery, a metre between them, from -Ground to Ground
	enum { Ground = 100 };
	float reach = 60; // half of the side of the square that casts shadows
	float aspect = 0; // of the window, 0 - as the screen
	bool hold = false; // no new models now, the renderer is in the middle of something
	bool slow = false; // one new model for a picture
	bool on = false, still = false; // still: the last picture of the game, without colours, instead of the stage
};

extern ENGINE_API GammaStage gamma_stage;
// The same for a window of the interface: drawn into the texture $user$clair_doll, that any picture of a window may show
extern ENGINE_API GammaStage gamma_doll;

// The picture while a world is read: things of the game to turn around, a sign that breathes and per cent.
struct ENGINE_API GammaLoading
{
	struct Item
	{
		shared_str visual, motions, hide, name, text;
		float yaw = 0, pitch = 0, size = 1;
	};
	xr_vector<Item> items;
	u32 now = 0;
	bool on = false;
	void (*fill)() = nullptr; // xrGame writes the things here

	void begin();
	void passed(int stage); // -1 is the end
	void update(); // turns what is shown, before every picture
	void end();
	float share(); // 0 to 1
	const Item* item() { return on && now < items.size() ? &items[now] : nullptr; }

private:
	void show(u32 i);
	float expected[32], spent[32], yaw = 0, pitch = 0, speed = 0, close = 1, best = 0;
	int stage = 0;
	u32 pictures = 0, pause = 0;
	u32 started = 0, stageStarted = 0, touched = 0, last = 0;
	POINT mouse;
	bool held = false, key = false;
};
extern ENGINE_API GammaLoading gamma_loading;
