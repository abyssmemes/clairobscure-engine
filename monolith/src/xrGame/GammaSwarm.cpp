#include "stdafx.h"
#include "pch_script.h"
#include "GammaSwarm.h"
#include "../xrCore/GammaSwarm.h"
#include "../xrEngine/GameMtlLib.h"
#include "Level.h"
#include "Actor.h"
#include "Hit.h"
#include "entity_alive.h"
#include "xrServer_Objects_ALife.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace GammaSwarmLife
{
using namespace GammaSwarm;
namespace
{
constexpr int Side = 384; // cells of the map, a metre each
constexpr float Near = 40, Corpse = 45, Climb = 1.15f;
constexpr int BiteAtOnce = 10; // around one victim, the others circle

float random(u32& s)
{
	s ^= s << 13; s ^= s >> 17; s ^= s << 5;
	return float(s & 0xffffff) / 16777216.f;
}

// Is there something solid on the way of a ray? Leaves and such do not count.
bool solid(CDB::COLLIDER& ray, const Fvector& from, const Fvector& dir, float range, float& where, Fvector* normal = nullptr, bool* wet = nullptr)
{
	const CDB::MODEL* world = Level().ObjectSpace.GetStaticModel();
	ray.ray_options(0);
	ray.r_clear();
	ray.ray_query(world, from, dir, range);
	bool found = false;
	where = range;
	for (int i = 0; i < ray.r_count(); ++i)
	{
		const CDB::RESULT& r = ray.r_begin()[i];
		if (r.range >= where) continue;
		const SGameMtl* m = GMLib.GetMaterialByIdx(r.material);
		if (!m || m->Flags.test(SGameMtl::flPassable) && !m->Flags.test(SGameMtl::flLiquid)) continue;
		found = true;
		where = r.range;
		if (wet) *wet = !!m->Flags.test(SGameMtl::flLiquid);
		if (normal)
		{
			normal->mknormal(r.verts[0], r.verts[1], r.verts[2]);
			if (normal->y < 0) normal->invert();
		}
	}
	return found;
}

// The ground around the way of a swarm and where to run from every metre of it.
struct Map
{
	float x, z;
	std::vector<float> high; // -1e6 where one can not be
	std::vector<u8> walls; // 1 to the next x, 2 to the next z
	std::vector<Fvector2> way;
	std::atomic<bool> ready{false}, stop{false};
	std::thread builder;

	~Map()
	{
		stop = true;
		if (builder.joinable()) builder.join();
	}
	static int at(int cx, int cz) { return cz * Side + cx; }
	bool cell(float px, float pz, int& cx, int& cz) const
	{
		cx = iFloor(px - x);
		cz = iFloor(pz - z);
		return cx > 0 && cz > 0 && cx < Side - 1 && cz < Side - 1;
	}
	bool open(int cx, int cz) const { return high[at(cx, cz)] > -1e5f; }
	bool pass(int ax, int az, int bx, int bz) const
	{
		const int a = at(ax, az), b = at(bx, bz);
		if (!open(bx, bz) || _abs(high[a] - high[b]) > Climb * (ax != bx && az != bz ? 1.41f : 1.f)) return false;
		if (az == bz) return !(walls[_min(a, b)] & 1);
		if (ax == bx) return !(walls[_min(a, b)] & 2);
		return pass(ax, az, bx, az) && pass(bx, az, bx, bz) && pass(ax, az, ax, bz) && pass(ax, bz, bx, bz);
	}

	void build(Fvector from, Fvector to, float wide)
	{
		x = floorf((from.x + to.x) / 2) - Side / 2;
		z = floorf((from.z + to.z) / 2) - Side / 2;
		high.assign(Side * Side, -1e6f);
		walls.assign(Side * Side, 0);
		way.assign(Side * Side, Fvector2().set(0, 0));
		const float top = _max(from.y, to.y) + 70;
		builder = std::thread([=]
		{
			const auto spread = [&](auto f)
			{
				std::atomic<int> row{0};
				const auto work = [&]
				{
					CDB::COLLIDER ray;
					for (int r; (r = row++) < Side && !stop;) f(ray, r);
				};
				std::thread others[3];
				for (auto& t : others) t = std::thread(work);
				work();
				for (auto& t : others) t.join();
			};
			const Fvector down = {0, -1, 0};
			spread([&](CDB::COLLIDER& ray, int r)
			{
				for (int c = 0; c < Side; ++c)
				{
					float away;
					bool wet = false;
					if (solid(ray, Fvector().set(x + c + .5f, top, z + r + .5f), down, 220, away, nullptr, &wet) && !wet) high[at(c, r)] = top - away;
				}
			});
			// thin walls and fences stand between the points
			spread([&](CDB::COLLIDER& ray, int r)
			{
				for (int c = 0; c < Side; ++c)
				{
					const int a = at(c, r);
					if (high[a] < -1e5f) continue;
					for (int k = 0; k < 2; ++k)
					{
						if (k ? r + 1 >= Side : c + 1 >= Side) continue;
						const float next = high[at(c + !k, r + k)];
						if (next < -1e5f || _abs(next - high[a]) > Climb) continue;
						Fvector p = {x + c + .5f, high[a] + .35f, z + r + .5f}, d = {float(!k), next - high[a], float(k)};
						const float range = d.magnitude();
						float where;
						if (solid(ray, p, d.div(range), range, where)) walls[a] |= 1 << k;
					}
				}
			});
			if (!stop) flow(from, to, wide);
			ready = !stop;
		});
	}

	void flow(const Fvector& from, const Fvector& to, float wide)
	{
		// room around: a stream does not lick the walls
		std::vector<float> cost(Side * Side, 1.f), gone(Side * Side, 1e9f);
		for (int z = 2; z < Side - 2; ++z)
			for (int x = 2; x < Side - 2; ++x)
			{
				int shut = 0;
				for (int k = -2; k <= 2; ++k) shut += !open(x + k, z) + !open(x, z + k);
				const float rise = _max(_abs(high[at(x + 1, z)] - high[at(x - 1, z)]), _abs(high[at(x, z + 1)] - high[at(x, z - 1)]));
				cost[at(x, z)] = 1.f + shut * .5f + _min(rise, 3.f) * .7f;
			}
		using Step = std::pair<float, int>;
		std::priority_queue<Step, std::vector<Step>, std::greater<Step>> queue;
		Fvector2 side = {to.z - from.z, from.x - to.x};
		side.norm();
		for (float s = -wide; s <= wide; s += .7f)
		{
			int cx, cz;
			if (!cell(to.x + side.x * s, to.z + side.y * s, cx, cz) || !open(cx, cz)) continue;
			gone[at(cx, cz)] = 0;
			queue.push({0.f, at(cx, cz)});
		}
		while (!queue.empty())
		{
			const Step s = queue.top();
			queue.pop();
			if (s.first > gone[s.second]) continue;
			const int cx = s.second % Side, cz = s.second / Side;
			for (int dz = -1; dz <= 1; ++dz)
				for (int dx = -1; dx <= 1; ++dx)
				{
					const int nx = cx + dx, nz = cz + dz;
					if (!dx && !dz || nx < 1 || nz < 1 || nx >= Side - 1 || nz >= Side - 1 || !pass(cx, cz, nx, nz)) continue;
					const int n = at(nx, nz);
					const float d = s.first + cost[n] * (dx && dz ? 1.414f : 1.f);
					if (d < gone[n]) queue.push({gone[n] = d, n});
				}
		}
		for (int z = 1; z < Side - 1; ++z)
			for (int x = 1; x < Side - 1; ++x)
			{
				const float here = gone[at(x, z)];
				if (here > 1e8f) continue;
				Fvector2 w = {0, 0};
				float best = 0;
				Fvector2 steep = {0, 0};
				for (int dz = -1; dz <= 1; ++dz)
					for (int dx = -1; dx <= 1; ++dx)
					{
						if (!dx && !dz || !pass(x, z, x + dx, z + dz)) continue;
						const float size = dx && dz ? 1.414f : 1.f, fall = (here - gone[at(x + dx, z + dz)]) / size;
						if (fall <= 0) continue;
						w.x += dx / size * fall;
						w.y += dz / size * fall;
						if (fall > best) best = fall, steep = {dx / size, dz / size};
					}
				w.add(steep);
				if (w.magnitude() > .01f) way[at(x, z)] = w.norm();
			}
	}
};

struct One
{
	Fvector p, up;
	float turn, speed, time, pace, size, shade, age, sway;
	u32 seed;
	u16 victim;
	u8 move, kind, life;
	float angry, wait, feast; // seconds left
	Fvector prey; // where the victim was seen last
	float lift; // out of the ground at birth, into it at the end
	float sky; // how much of it is open above
	Body body;
	bool fresh, leaving;
};

struct Swarm
{
	u32 id = 0;
	int more[Kinds] = {}; // still to come
	Fvector from, to;
	float wide = 0, rate = 0, debt = 0, pulse = 0;
	int waiting = 0;
	bool failed = false;
	std::unique_ptr<Map> map;
	std::vector<One> all;
	std::vector<int> first, next; // cells of the crowd
};
std::vector<std::unique_ptr<Swarm>> swarms;
u32 lastId = 0, turn = 0;

struct Person
{
	Fvector p, v;
	u16 id;
	float radius;
	int around;
	bool quick;
};
std::vector<Person> people;
struct Shot { Fvector from, dir; float range; u16 who; };
struct Boom { Fvector at; float radius; u16 who; };
std::vector<Shot> shots, shotsNow;
std::vector<Boom> booms, boomsNow;
struct Wound { u16 victim; Fvector dir; int kind; };
std::vector<Wound> bites;
std::mutex guard;
std::atomic<int> alive{0};
float step = 0;
Fvector eye;
Crowd ready[Kinds];
bool working = false;

const int Furious = 90, Hunters = 32; // so many leave the stream at once: of the whole swarm, after one person

// Makes one of them angry. A leader calls the rats around.
void enrage(Swarm& s, One& o, u16 who)
{
	o.angry = 8 + random(o.seed) * 9;
	o.victim = who;
	o.feast = 0;
	if (o.kind != Wolf) return;
	int called = 12;
	for (One& r : s.all)
	{
		if (!called) return;
		if (r.kind != Rat || r.move == Die || r.angry > 0 || r.p.distance_to_sqr(o.p) > 25) continue;
		r.angry = 8 + random(r.seed) * 9;
		r.victim = who;
		--called;
	}
}
int hunters(const Swarm& s, u16 who)
{
	int n = 0;
	for (const One& o : s.all) n += o.angry > 0 && o.victim == who;
	return n;
}

void provoke(Swarm& s, const Fvector& at, float radius, u16 who, int most)
{
	if (who == u16(-1)) return;
	for (One& o : s.all)
	{
		if (!most) return;
		if (o.move == Die || o.angry > 0 || o.p.distance_to_sqr(at) > radius * radius) continue;
		enrage(s, o, who);
		--most;
	}
}

void kill(One& o)
{
	o.move = Die;
	o.time = 0;
	o.age = 0;
	o.angry = 0;
	o.feast = 0;
}

void born(Swarm& s)
{
	s.debt += s.rate * step;
	Fvector2 side = {s.to.z - s.from.z, s.from.x - s.to.x};
	const float turned = atan2f(s.to.x - s.from.x, s.to.z - s.from.z);
	side.norm();
	for (; s.debt >= 1 && s.waiting > 0; s.debt -= 1)
	{
		One o;
		ZeroMemory(&o, sizeof(o));
		o.seed = 0x9e3779b9u * (++turn + 77);
		for (int i = 0; i < 4; ++i) random(o.seed);
		int pick = int(random(o.seed) * s.waiting);
		for (o.kind = 0; o.kind < Kinds - 1 && pick >= s.more[o.kind]; ++o.kind) pick -= s.more[o.kind];
		if (s.more[o.kind] > 0) --s.more[o.kind];
		const Kind& kind = kinds[o.kind];
		for (int tries = 0; tries < 8; ++tries)
		{
			// thicker in the middle
			const float a = (random(o.seed) + random(o.seed) - 1) * s.wide, b = (random(o.seed) - .5f) * 6;
			o.p.set(s.from.x + side.x * a - side.y * b, 0, s.from.z + side.y * a + side.x * b);
			int cx, cz;
			if (!s.map->cell(o.p.x, o.p.z, cx, cz) || !s.map->open(cx, cz)) continue;
			const Fvector2& w = s.map->way[Map::at(cx, cz)];
			if (!w.x && !w.y) continue;
			o.p.y = s.map->high[Map::at(cx, cz)];
			o.up.set(0, 1, 0);
			o.turn = turned;
			o.size = (o.kind == Boar || o.kind == Flesh ? .9f + random(o.seed) * .2f : .85f + random(o.seed) * .4f) * kind.size;
			o.life = u8(kind.tough);
			o.shade = .8f + random(o.seed) * .3f;
			o.sky = 1;
			o.pace = .82f + random(o.seed) * .36f;
			o.sway = random(o.seed) * PI_MUL_2;
			o.time = random(o.seed);
			o.move = Run;
			o.speed = kind.run * .7f;
			o.lift = -kind.height * 1.6f;
			o.fresh = true;
			s.all.push_back(o);
			break;
		}
		--s.waiting;
	}
}

void live(Swarm& s, CDB::COLLIDER& ray)
{
	const Map& map = *s.map;
	s.pulse += step;
	born(s);

	// shots and blasts
	int furious = 0;
	for (const One& o : s.all) furious += o.angry > 0;
	for (const Shot& b : shotsNow)
	{
		// a bullet stops in one dog or goes through two rats
		One* hit[2] = {};
		float where[2] = {1e9f, 1e9f};
		int after = -1; // hunters of the one who shoots
		for (One& o : s.all)
		{
			if (o.move == Die) continue;
			const Kind& kind = kinds[o.kind];
			Fvector d = Fvector().sub(o.p, b.from);
			d.y += kind.height * .5f * o.size;
			const float along = d.dotproduct(b.dir);
			if (along < -4 || along > b.range + 4) continue;
			const float off = Fvector().mad(d, b.dir, -clampr(along, 0.f, b.range)).square_magnitude(), body = kind.radius * o.size;
			if (off < body * body)
			{
				if (along < where[0]) hit[1] = hit[0], where[1] = where[0], hit[0] = &o, where[0] = along;
				else if (along < where[1]) hit[1] = &o, where[1] = along;
			}
			else if (off < 9 && b.who != u16(-1) && o.angry <= 0 && random(o.seed) < .12f && furious < Furious)
			{
				if (after < 0) after = hunters(s, b.who);
				if (after >= Hunters) continue;
				enrage(s, o, b.who);
				++furious;
				++after;
			}
		}
		const auto wound = [&](One& o)
		{
			if (o.life > 1)
			{
				--o.life;
				if (b.who != u16(-1)) enrage(s, o, b.who);
			}
			else kill(o);
		};
		if (hit[0]) wound(*hit[0]);
		if (hit[1] && hit[0]->kind == Rat) wound(*hit[1]);
	}
	for (const Boom& b : boomsNow)
	{
		for (One& o : s.all) if (o.move != Die && o.p.distance_to(b.at) < b.radius * (.45f + .3f * random(o.seed))) kill(o);
		provoke(s, b.at, b.radius * 2.5f, b.who, 40);
	}

	// who is beside whom
	s.first.assign(Side * Side, -1);
	s.next.resize(s.all.size());
	for (int i = 0; i < int(s.all.size()); ++i)
	{
		int cx, cz;
		if (s.all[i].move == Die || !map.cell(s.all[i].p.x, s.all[i].p.z, cx, cz)) continue;
		int& head = s.first[Map::at(cx, cz)];
		s.next[i] = head;
		head = i;
	}

	for (int i = 0; i < int(s.all.size()); ++i)
	{
		One& o = s.all[i];
		const Kind& kind = kinds[o.kind];
		o.age += step;
		o.lift = o.leaving || o.move == Die && o.age > Corpse ? o.lift - step * kind.height * .8f : _min(0.f, o.lift + step * kind.height * 3);
		int cx = 1, cz = 1;
		const bool inside = map.cell(o.p.x, o.p.z, cx, cz);
		if (!inside) o.leaving = true;
		if (o.move != Die)
		{
			Fvector2 want = map.way[Map::at(cx, cz)];
			float fast = kind.run * o.pace * (.88f + .2f * _sin(s.pulse * 1.3f + o.p.x * .11f + o.p.z * .07f));
			// a little to the side, everyone in an own way
			const float sway = _sin(s.pulse * (.7f + o.pace * .6f) + o.sway) * .45f;
			want.set(want.x + want.y * sway, want.y - want.x * sway);
			const float there = _sqrt(_sqr(o.p.x - s.to.x) + _sqr(o.p.z - s.to.z));
			if (there < 7 || !want.x && !want.y && o.angry <= 0) o.leaving = true;

			const Person* victim = nullptr;
			o.wait -= step;
			if (o.angry > 0)
			{
				o.angry -= step;
				for (Person& p : people)
					if (p.id == o.victim)
					{
						victim = &p;
						o.prey = p.p;
						const float away = _sqrt(_sqr(p.p.x - o.p.x) + _sqr(p.p.z - o.p.z));
						if (away > 45 || _abs(p.p.y - o.p.y) > 4) { o.angry = 0; victim = nullptr; break; }
						Fvector2 to = {(p.p.x - o.p.x) / _max(away, .01f), (p.p.z - o.p.z) / _max(away, .01f)};
						const float reach = p.radius + kind.radius * o.size + .35f;
						if (away < reach && p.around < BiteAtOnce)
						{
							++p.around;
							fast = 0;
							want = to;
							if (o.wait <= 0)
							{
								o.move = Bite;
								o.time = 0;
								o.wait = .8f + random(o.seed) * .7f;
								std::lock_guard<std::mutex> lock(guard);
								bites.push_back({p.id, Fvector().set(to.x, 0, to.y), o.kind});
							}
						}
						else if (away < reach + 1.5f) want.set(to.y * (o.seed & 1 ? 1 : -1) + to.x * .1f, to.x * (o.seed & 1 ? -1 : 1) + to.y * .1f);
						else want = to, fast *= 1.12f;
						break;
					}
				if (!victim)
				{
					// it is dead: those who are beside eat, the others run on
					if (o.angry > 0 && o.prey.distance_to_sqr(o.p) < 36) o.feast = 6 + random(o.seed) * 14;
					o.angry = 0;
				}
			}
			else if (o.feast > 0)
			{
				o.feast -= step;
				o.leaving = false;
				const float away = _sqrt(_sqr(o.prey.x - o.p.x) + _sqr(o.prey.z - o.p.z)), reach = .55f + kind.radius * o.size;
				want.set((o.prey.x - o.p.x) / _max(away, .01f), (o.prey.z - o.p.z) / _max(away, .01f));
				if (away < reach * 1.6f)
				{
					fast = 0;
					if (o.wait <= 0)
					{
						o.move = Bite;
						o.time = 0;
						o.wait = .7f + random(o.seed) * 1.3f;
					}
				}
			}
			// room for the neighbours
			Fvector2 push = {0, 0};
			for (int dz = -1; dz <= 1; ++dz)
				for (int dx = -1; dx <= 1; ++dx)
				{
					if (!inside) continue;
					int left = 10;
					for (int n = s.first[Map::at(cx + dx, cz + dz)]; n >= 0 && left; n = s.next[n], --left)
					{
						if (n == i) continue;
						const float ax = o.p.x - s.all[n].p.x, az = o.p.z - s.all[n].p.z, away = ax * ax + az * az, room = (kind.radius * o.size + kinds[s.all[n].kind].radius * s.all[n].size) * 1.7f;
						if (away > room * room || away < 1e-6f) continue;
						const float d = _sqrt(away), k = (room - d) / room;
						push.x += ax / d * k;
						push.y += az / d * k;
					}
				}
			// a stream parts before people and closes behind them
			for (const Person& p : people)
			{
				if (&p == victim) continue;
				const float ax = o.p.x - p.p.x, az = o.p.z - p.p.z, room = p.radius + 1.6f + kind.radius * o.size, away = ax * ax + az * az;
				if (away > room * room || away < 1e-4f || _abs(o.p.y - p.p.y) > 2.5f) continue;
				const float d = _sqrt(away), k = (room - d) / room * 2.2f, turnTo = ax * want.y - az * want.x > 0 ? 1.f : -1.f;
				push.x += ax / d * k + want.y * turnTo * k * .6f;
				push.y += az / d * k - want.x * turnTo * k * .6f;
			}
			want.set(want.x + push.x * 1.15f, want.y + push.y * 1.15f);
			const float size = want.magnitude();
			if (size > .01f)
			{
				float d = angle_normalize_signed(atan2f(want.x, want.y) - o.turn);
				o.turn += clampr(d, -step * 9, step * 9);
				if (_abs(d) > 1.2f) fast *= .45f;
			}
			o.speed += (fast - o.speed) * _min(1.f, step * 5);

			float nx = o.p.x + (_sin(o.turn) * o.speed + push.x * .8f) * step, nz = o.p.z + (_cos(o.turn) * o.speed + push.y * .8f) * step;
			int tx, tz;
			if (inside && map.cell(nx, nz, tx, tz) && (tx != cx || tz != cz) && !map.pass(cx, cz, tx, tz))
			{
				// along the wall
				if (tx != cx && map.pass(cx, cz, cx, tz == cz ? cz : tz) && tz != cz) nx = o.p.x;
				else if (tz != cz && tx != cx && map.pass(cx, cz, tx, cz)) nz = o.p.z;
				else
				{
					if (tx != cx) nx = o.p.x;
					if (tz != cz) nz = o.p.z;
				}
			}
			o.p.x = nx;
			o.p.z = nz;
			if (o.move == Bite)
			{
				const float whole = lengths[o.kind][Bite];
				if (o.time > (whole > 0 ? whole : .6f)) o.move = Run;
			}
			else o.move = u8(o.speed < .25f ? Stand : o.speed < kind.stride[Walk] * 1.6f ? Walk : Run);
		}

		// feet on the ground: exact for those who are seen close
		const bool close = o.p.distance_to_sqr(eye) < Near * Near;
		if (o.move != Die || o.age < 1)
			if (close || o.fresh || (u32(i) + Device.dwFrame) % 8 == 0)
			{
				float where;
				Fvector up;
				if (solid(ray, Fvector().set(o.p.x, o.p.y + .9f, o.p.z), Fvector().set(0, -1, 0), 2.4f, where, &up))
				{
					const float y = o.p.y + .9f - where, k = o.fresh ? 1.f : _min(1.f, step * 16);
					o.p.y += (y - o.p.y) * k;
					if (up.y > .5f) o.up.lerp(o.up, up, o.fresh ? 1.f : _min(1.f, step * 7)).normalize();
				}
				else if (inside && map.open(cx, cz)) o.p.y += (map.high[Map::at(cx, cz)] - o.p.y) * _min(1.f, step * 6);
			}

		if (o.fresh || (u32(i) + Device.dwFrame) % 8 == 0)
			for (int n = o.fresh ? 6 : 1; n > 0; --n)
			{
				const float a = random(o.seed) * PI_MUL_2, y = .35f + random(o.seed) * .65f, flat = _sqrt(1 - y * y);
				// leaves count here, as they do for every creature
				ray.ray_options(CDB::OPT_ONLYFIRST);
				ray.r_clear();
				ray.ray_query(Level().ObjectSpace.GetStaticModel(), Fvector().set(o.p.x, o.p.y + kinds[o.kind].height, o.p.z), Fvector().set(_cos(a) * flat, y, _sin(a) * flat), 50);
				const float open = ray.r_count() ? 0.f : 1.f;
				o.sky += (open - o.sky) * (o.fresh ? .3f : .12f);
			}

		// the picture
		Body& b = o.body;
		CopyMemory(b.before, b.now, sizeof(b.now));
		b.timeBefore = b.time;
		const u32 was = b.move;
		o.time += step * (kind.stride[o.move] > 0 ? _max(o.speed / (kind.stride[o.move] * o.size), .35f) : 1.f);
		Fvector ahead = {_sin(o.turn), 0, _cos(o.turn)}, right;
		right.crossproduct(o.up, ahead).normalize();
		ahead.crossproduct(right, o.up);
		b.now[0].set(right.x * o.size, o.up.x * o.size, ahead.x * o.size, o.p.x + o.up.x * o.lift);
		b.now[1].set(right.y * o.size, o.up.y * o.size, ahead.y * o.size, o.p.y + o.up.y * o.lift);
		b.now[2].set(right.z * o.size, o.up.z * o.size, ahead.z * o.size, o.p.z + o.up.z * o.lift);
		b.time = o.time;
		b.move = o.move;
		b.shade = o.shade * _max(o.sky, .04f);
		if (o.fresh) CopyMemory(b.before, b.now, sizeof(b.now));
		if (o.fresh || was != b.move) b.timeBefore = b.time;
		o.fresh = false;
	}
	s.all.erase(std::remove_if(s.all.begin(), s.all.end(), [&](const One& o) { return o.lift < -kinds[o.kind].height * 2; }), s.all.end());
}

struct Work
{
	void run()
	{
		static thread_local CDB::COLLIDER ray;
		int count = 0;
		for (auto& c : ready) c.bodies.clear_not_free(), c.box.invalidate();
		for (auto& s : swarms)
		{
			if (!s->map->ready) continue;
			live(*s, ray);
			for (const One& o : s->all)
			{
				Crowd& c = ready[o.kind];
				c.bodies.push_back(o.body);
				c.box.modify(o.p);
			}
			count += int(s->all.size());
		}
		for (auto& c : ready) if (!c.bodies.empty()) c.box.grow(1.5f);
		alive = count;
	}
} work;

void hurt()
{
	std::vector<Wound> now;
	{
		std::lock_guard<std::mutex> lock(guard);
		now.swap(bites);
	}
	for (Wound& b : now)
	{
		CEntityAlive* who = smart_cast<CEntityAlive*>(Level().Objects.net_Find(b.victim));
		if (!who || !who->g_Alive()) continue;
		SHit hit(kinds[b.kind].bite, b.dir, who, 0, Fvector().set(0, .2f, 0), kinds[b.kind].push, ALife::eHitTypeWound, 0.f, false);
		hit.DestID = who->ID();
		hit.GenHeader(GE_HIT, who->ID());
		NET_Packet p;
		hit.Write_Packet(p);
		who->u_EventSend(p);
	}
}

void gather()
{
	static u32 when = 0;
	static std::vector<u16> known;
	if (Device.dwTimeGlobal > when || when > Device.dwTimeGlobal + 1000)
	{
		when = Device.dwTimeGlobal + 300;
		known.clear();
		for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
			if (CEntityAlive* who = smart_cast<CEntityAlive*>(Level().Objects.o_get_by_iterator(i))) if (who->g_Alive()) known.push_back(who->ID());
	}
	people.clear();
	for (u16 id : known)
	{
		CObject* who = Level().Objects.net_Find(id);
		CEntityAlive* body = who ? smart_cast<CEntityAlive*>(who) : nullptr;
		if (!body || !body->g_Alive()) continue;
		bool within = false;
		for (auto& s : swarms) within |= who->Position().x > s->map->x - 5 && who->Position().z > s->map->z - 5 && who->Position().x < s->map->x + Side + 5 && who->Position().z < s->map->z + Side + 5;
		if (within) people.push_back({who->Position(), Fvector().set(0, 0, 0), id, clampr(who->Radius() * .35f, .3f, 1.2f), 0, false});
	}
}
}

void frame()
{
	if (swarms.empty())
	{
		for (int k = 0; k < Kinds; ++k) crowds[k].bodies.clear();
		return;
	}
	if (working) for (int k = 0; k < Kinds; ++k)
	{
		crowds[k].bodies.swap(ready[k].bodies);
		crowds[k].box = ready[k].box;
	}
	working = false;
	hurt();
	swarms.erase(std::remove_if(swarms.begin(), swarms.end(), [](const std::unique_ptr<Swarm>& s) { return s->map->ready && s->waiting <= 0 && s->all.empty(); }), swarms.end());
	if (Device.Paused()) return;
	gather();
	{
		std::lock_guard<std::mutex> lock(guard);
		shotsNow.swap(shots);
		boomsNow.swap(booms);
		shots.clear();
		booms.clear();
	}
	step = _min(Device.fTimeDelta, .05f);
	eye = Device.vCameraPosition;
	working = true;
	Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(&work, &Work::run));
}

void clear()
{
	swarms.clear();
	for (int k = 0; k < Kinds; ++k) crowds[k].bodies.clear();
	for (auto& c : ready) c.bodies.clear();
	shots.clear();
	booms.clear();
	bites.clear();
	working = false;
	alive = 0;
}

void bullet(const Fvector& from, const Fvector& dir, float range, u16 who)
{
	if (!alive) return;
	std::lock_guard<std::mutex> lock(guard);
	if (shots.size() < 2000) shots.push_back({from, dir, range, who});
}

void blast(const Fvector& at, float radius, u16 who)
{
	if (!alive) return;
	std::lock_guard<std::mutex> lock(guard);
	booms.push_back({at, radius, who});
}

namespace
{
// All kinds in one stream
int mix(Fvector from, Fvector to, float wide, float rate, int rats, int wolves, int dogs, int boars, int fleshes)
{
	const int counts[Kinds] = {_max(rats, 0), _max(dogs, 0), _max(wolves, 0), _max(boars, 0), _max(fleshes, 0)};
	int count = 0;
	for (int n : counts) count += n;
	if (count <= 0 || from.distance_to_xz(to) > Side * .9f) return 0;
	auto s = std::make_unique<Swarm>();
	std::copy_n(counts, int(Kinds), s->more);
	s->id = ++lastId;
	s->from = from;
	s->to = to;
	s->wide = wide;
	s->waiting = count;
	s->rate = rate;
	s->map = std::make_unique<Map>();
	s->map->build(from, to, wide);
	swarms.push_back(std::move(s));
	return int(lastId);
}
int start(int kind, Fvector from, Fvector to, float wide, int count, float rate)
{
	return mix(from, to, wide, rate, kind == Rat ? count : 0, kind == Wolf ? count : 0, kind == Dog ? count : 0, kind == Boar ? count : 0, kind == Flesh ? count : 0);
}
Swarm* find(int id)
{
	for (auto& s : swarms) if (int(s->id) == id) return s.get();
	return nullptr;
}
int left(int id) // how many are there and to come, 0 when it is over
{
	Swarm* s = find(id);
	return s ? int(s->all.size()) + s->waiting : 0;
}
Fvector middle(int id) // of those who are out
{
	Swarm* s = find(id);
	Fvector sum = {0, 0, 0};
	if (!s || s->all.empty()) return s ? s->from : sum;
	for (const One& o : s->all) sum.add(o.p);
	return sum.div(float(s->all.size()));
}
Fvector any(int id) // one of them, for a voice
{
	Swarm* s = find(id);
	if (!s || s->all.empty()) return s ? s->from : Fvector().set(0, 0, 0);
	return s->all[::Random.randI(int(s->all.size()))].p;
}
float nearest(int id, Fvector at) // metres from a place to the closest of them
{
	Swarm* s = find(id);
	float best = 1e9f;
	if (s) for (const One& o : s->all) if (o.move != Die) best = _min(best, o.p.distance_to_sqr(at));
	return _sqrt(best);
}
Fvector closest(int id, Fvector at) // where the closest of them is
{
	Swarm* s = find(id);
	float best = 1e9f;
	Fvector found = at;
	if (s)
		for (const One& o : s->all)
		{
			const float d = o.p.distance_to_sqr(at);
			if (o.move != Die && d < best) best = d, found = o.p;
		}
	return found;
}
int after(u16 who) // how many hunt a person
{
	int n = 0;
	for (auto& s : swarms) n += hunters(*s, who);
	return n;
}
int feasting(int id)
{
	int n = 0;
	if (Swarm* s = find(id)) for (const One& o : s->all) n += o.feast > 0;
	return n;
}
int fallen(int id)
{
	int n = 0;
	if (Swarm* s = find(id)) for (const One& o : s->all) n += o.move == Die;
	return n;
}
int angry(int id)
{
	int n = 0;
	if (Swarm* s = find(id)) for (const One& o : s->all) n += o.angry > 0;
	return n;
}
void anger(int id, Fvector at, float radius, u16 who, int most) { if (Swarm* s = find(id)) provoke(*s, at, radius, who, most); }
void stop(int id)
{
	if (Swarm* s = find(id))
	{
		s->waiting = 0;
		for (One& o : s->all) o.leaving = true;
	}
}
}

void register_script(lua_State* L)
{
	using namespace luabind;
	module(L, "gre_swarm")
	[
		def("start", &start),
		def("mix", &mix),
		def("closest", &closest),
		def("after", &after),
		def("feasting", &feasting),
		def("left", &left),
		def("middle", &middle),
		def("any", &any),
		def("nearest", &nearest),
		def("fallen", &fallen),
		def("angry", &angry),
		def("anger", &anger),
		def("stop", &stop)
	];
}
}
