#pragma once
// In a crowd every creature asks the scripts of the game about every other one many times a second,
// and hears every step and shot of all of them. The scripts stay as they are: the engine keeps an answer
// for a moment and does not repeat a sound that was just heard. The player is always asked about anew.
namespace GammaMemo
{
extern int rest; // milliseconds, console variable gre_ai_rest, 0 asks every time
struct Count { u32 enemy, enemyKept, see, seeKept, sound, soundKept, thoughts, gap, longest, nearThoughts, nearGap; };
extern Count count;
void report(); // to the log only
extern bool trust; // a crowd shares out enemies by what each one already knows, however old it is

class Answers
{
	struct Item { u16 id; u32 until; float value, mark; };
	xr_vector<Item> items;
public:
	// The mark is anything the answer depends on, a distance for one: with another one the answer is not good any more.
	bool find(u16 id, float& value, float mark = 0.f) const
	{
		for (const Item& i : items)
			if (i.id == id && i.until > Device.dwTimeGlobal && i.until <= Device.dwTimeGlobal + 13000 && (!i.mark || _abs(i.mark - mark) <= mark * 0.1f)) { value = i.value; return true; }
		return false;
	}
	bool last(u16 id, float& value) const
	{
		for (const Item& i : items)
			if (i.id == id && i.until) { value = i.value; return true; }
		return false;
	}
	void keep(u16 id, float value, int time = rest, float mark = 0.f)
	{
		// Answers end at different times, so that nobody asks about all at once.
		const Item fresh = {id, Device.dwTimeGlobal + u32(time) / 2 + ::Random.randI(time + 1), value, mark};
		Item* old = nullptr;
		for (Item& i : items)
		{
			if (i.id == id) { i = fresh; return; }
			if (i.until + 5000 <= Device.dwTimeGlobal) old = &i;
		}
		if (old) *old = fresh;
		else items.push_back(fresh);
	}
	void forget(u16 id) { for (Item& i : items) if (i.id == id) i.until = 0; }
	void clear() { items.clear(); }
};
}
