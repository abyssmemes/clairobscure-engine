#pragma once
static const char GammaAirCommon[] = R"(
#define DUST 2048
#define POLLEN 3584
#define LEAVES 4608
#define MIDGES 5408
#define FLIES 5664
#define TOTAL 6048
struct Speck { float3 p; float light; float3 v; float a; };
cbuffer Air : register(b0)
{
	row_major float4x4 view;
	row_major float4x4 shadow;
	float4 right, up, eye, move, wind, anim, grid, rates, rates2, sunDir, sunColor, skyColor, body;
	int4 world;
	int4 options;
	float4 lampPos[8], lampDir[8], lampColor[8];
	float4 where[5], where2[5]; // open, water, grass, crown; indoors, dry, lamps, red leaves
	float4 moths; // how many, lamps that hang still, soft light around lamps, which of them are seen lamps (bits)
}
Texture2D<float4> coverA : register(t0); // floor, ceiling, crown from, crown to
Texture2D<float4> coverB : register(t1); // open sky, damp, grass, dry soil
Texture2D waves : register(t2);
SamplerState wrap : register(s0);

uint mixBits(uint h) { h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; return h ^ (h >> 16); }
float pick(uint id, uint k) { return (mixBits(id * 747796405u + k * 2891336453u + 77u) & 0xffffff) / 16777216.; }
uint place(int2 c) { return mixBits(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u); }
// How much this kind likes the place.
float likes(int kind, float open, float4 a, float4 b)
{
	float4 w = where[kind], m = where2[kind];
	return open * (w.x + max(max(w.y * b.y, w.z * b.z), max(m.y * b.w, a.w > a.x + 2 ? w.w : 0))) + (1 - open) * m.x;
}
int3 cell(float2 p) { return int3(clamp(int2(floor((p - grid.xy) / 2)), 0, 31), 0); }
float ground(float2 p)
{
	float2 g = (p - grid.xy) / 2 - .5;
	int2 c = clamp(int2(floor(g)), 0, 30);
	float2 f = saturate(g - c);
	float here = coverA.Load(cell(p)).x;
	float4 h = float4(coverA.Load(int3(c, 0)).x, coverA.Load(int3(c + int2(1, 0), 0)).x,
		coverA.Load(int3(c + int2(0, 1), 0)).x, coverA.Load(int3(c + 1, 0)).x);
	h = abs(h - here) < 1.2 ? h : here;
	return lerp(lerp(h.x, h.y, f.x), lerp(h.z, h.w, f.x), f.y);
}
// The same picture of gusts that bends the grass.
float3 windAt(float2 p, float open)
{
	float3 flow = waves.SampleLevel(wrap, p * .018 + anim.xy, 0).xyz;
	float2 w = wind.xy * wind.z * (.3 + 1.4 * flow.z) + (flow.xy * 2 - 1) * wind.z * .45;
	return float3(w * lerp(.05, 1, open), flow.z);
}
)";

static const char GammaAirMove[] = R"(
RWStructuredBuffer<Speck> specks : register(u0);
float3 box(float3 p, float3 extent) { return eye.xyz + (frac((p - eye.xyz) / (2 * extent) + .5) - .5) * 2 * extent; }

void drift(uint id, inout Speck s)
{
	bool dust = id < DUST;
	float dt = move.w;
	float3 extent = dust ? float3(5, 2.6, 5) : float3(10, 4, 10);
	if (options.x) { s.p = eye.xyz + (float3(pick(id, 1), pick(id, 2), pick(id, 3)) * 2 - 1) * extent; s.v = 0; s.light = 0; }
	float4 b = coverB.Load(cell(s.p.xz));
	float4 a = coverA.Load(cell(s.p.xz));
	float open = s.p.y > a.y ? 1 : b.x;
	float3 w = windAt(s.p.xz, open);
	float t = eye.w * (.5 + pick(id, 4)) + pick(id, 5) * 60;
	float3 target = float3(w.x, 0, w.y) * (dust ? .35 : .55);
	target += float3(cos(t * .46), sin(t * .53), cos(t * .75)) * (dust ? .045 : .11);
	target.y += dust ? -.012 : -.03 + .25 * w.z * wind.w;
	// The player stirs up what hangs around.
	float3 d = s.p - eye.xyz; d.y = max(0, abs(d.y + .7) - .8);
	float near = saturate(1 - length(d) / 1.1);
	s.v += body.xyz * near * near * dt * 5;
	s.v = lerp(target, s.v, exp(-1.6 * dt));
	s.p = box(s.p + s.v * dt, extent);
	float density = likes(dust ? 0 : 1, open, a, b) * (dust ? lerp(where2[0].x > 0 ? anim.z : rates.x, rates.x, open) : rates.y);
	d = abs(s.p - eye.xyz) / extent;
	float edge = 1 - smoothstep(.75, 1, max(d.x, max(d.y, d.z)));
	s.a = saturate((density - pick(id, 6)) * 4) * edge * (s.p.y > a.x - .05);
}

void leaf(uint id, inout Speck s)
{
	float dt = move.w, seed = pick(id, 7);
	// One place at a time, so that many leaves fall only where many crowns are.
	uint turn = uint(eye.w * .3 + seed * 9) + id * 3001;
	float3 d = s.p - eye.xyz;
	if (options.x || s.a <= 0 || dot(d.xz, d.xz) > 23 * 23 || abs(d.y) > 18)
	{
		s.a = 0; s.v = 0; s.light = 0; s.p = eye.xyz;
		if (seed >= rates.z) return;
		for (uint i = 0; i < 4; i++)
		{
			float r = 18 * pow(pick(turn, 20 + i), .7), angle = 6.2832 * pick(turn, 40 + i);
			float2 q = eye.xz + r * float2(cos(angle), sin(angle));
			float4 c = coverA.Load(cell(q));
			bool crown = c.w > c.x + 2 && coverB.Load(cell(q)).x > .4; // not through a roof
			bool storm = i == 3 && (wind.w > .55 || pick(id, 12) < where2[2].w * .6) && coverB.Load(cell(q)).x > .8;
			if (!crown && !storm) continue;
			float from = crown ? max(c.z, c.x + 1.5) : c.x + .5, to = crown ? c.w : c.x + 7;
			s.p = float3(q.x, lerp(id & 1 ? c.x + .6 : from, to, pick(turn, 61)), q.y);
			s.a = .02;
			break;
		}
		return;
	}
	float open = coverB.Load(cell(s.p.xz)).x;
	// Blown under a roof, or through a wall next to it.
	for (int n = 0; n < 4; n++)
	{
		int3 near4 = cell(s.p.xz + float2(n & 1 ? 1 : -1, n & 2 ? 1 : -1));
		if (coverB.Load(near4).x < .3 && s.p.y < coverA.Load(near4).y) { s.a = 0; return; }
	}
	float3 w = windAt(s.p.xz, max(open, .4));
	float bottom = ground(s.p.xz) + .025;
	if (s.p.y <= bottom)
	{
		// Lies for a while, a gust drags it along.
		float drag = saturate((length(w.xy) - 2.2) * .4);
		s.p.xz += w.xy * drag * .45 * dt;
		s.p.y = ground(s.p.xz) + .025 + .12 * drag * abs(sin(eye.w * 7 + seed * 50));
		s.v = float3(w.x, 0, w.y) * drag * .45;
		s.a -= dt * (.12 + .1 * seed);
		return;
	}
	float t = eye.w * (2 + seed * 3) + seed * 74;
	float3 target = float3(w.x * .74, .5 * smoothstep(2.5, 7, length(w.xy)), w.y * .74);
	target += float3(sin(t), -1.31 + .59 * cos(t * .63), cos(t)) * (.7 + seed * .56);
	s.v = lerp(target, s.v, exp(-2.6 * dt));
	s.p += s.v * dt;
	s.p.y = max(s.p.y, bottom);
	s.a = min(1, s.a + dt * 1.5);
}

void midge(uint id, inout Speck s)
{
	uint slot = id - LEAVES, group = slot / 32, i = slot % 32;
	int2 lattice = int2(floor(eye.xz / 8)) - 2 + int2(group % 5, group / 5);
	uint h = place(lattice + world.xy / 8);
	float3 centre = float3(0, 0, 0);
	centre.xz = (lattice + .15 + .7 * float2(pick(h, 1), pick(h, 2))) * 8;
	float4 a = coverA.Load(cell(centre.xz)), b = coverB.Load(cell(centre.xz));
	centre.y = a.x + 1.1 + pick(h, 3) * 1.1;
	float amount = likes(3, b.x, a, b) * rates.w;
	bool lamp = int(group) >= 25 - world.w;
	if (lamp)
	{
		// At night they gather around the lamps.
		uint n = 24 - group;
		h = 9000 + n;
		centre = lampPos[n].xyz;
		amount = lampPos[n].w > 0 ? where2[3].z * rates.w : 0;
	}
	float seed = pick(h + i * 7, 4), phase = pick(h + i * 7, 5) * 64;
	float t = eye.w * (2.9 + seed * 5) + phase;
	float3 flight = float3(sin(t * .53) + .26 * cos(t * 2.2), .6 * sin(t * .71) + .2 * cos(t * 1.9), cos(t * .81) + .23 * sin(t * 2.76));
	float3 w = windAt(centre.xz, b.x);
	s.v = 0;
	s.p = centre + flight * (lamp ? .22 : .42) + float3(w.x, 0, w.y) * .06 * sin(eye.w * .7 + phase);
	s.a = (pick(h, 6) < amount) * (.7 + .3 * sin(eye.w * 39 + seed * 91)) * (1 - smoothstep(13, 18, distance(s.p, eye.xyz)));
}

// What circles around a lamp at night: 48 gnats and 16 moths for each of the nearest six.
void moth(uint id, inout Speck s)
{
	uint slot = id - FLIES, n = slot / 64, i = slot % 64;
	s.v = 0; s.a = 0; s.p = eye.xyz;
	if (n >= uint(moths.y)) return;
	float3 lamp = lampPos[n].xyz;
	// The first of them is the soft light around the lamp itself, by day as well.
	if (i == 0) { s.p = lamp; s.a = (uint(moths.w) >> n & 1) * lampColor[n].w * moths.z * (1 - smoothstep(20, 28, distance(lamp, eye.xyz))); return; }
	uint h = place(int2(floor((lamp.xz + world.xy) * 2))) + i * 131;
	if (pick(h, 1) * lerp(.6, 1.4, pick(place(int2(floor(lamp.xz + world.xy))), 2)) >= moths.x) return;
	bool moth = i >= 48;
	float seed = pick(h, 3), t = eye.w * (moth ? .8 + 1.1 * seed : 1.4 + 2.4 * seed) + pick(h, 4) * 90;
	// Circles that lean, now wide, now right at the glass.
	float reach = moth ? .3 + .9 * seed : .14 + .6 * seed * seed;
	reach *= .35 + .65 * abs(sin(t * .37 + seed * 20));
	float side = pick(h, 5) < .5 ? -1 : 1, turn = side * t * (moth ? 1.9 : 1.5);
	float3 way = float3(cos(turn), (pick(h, 6) * 1.4 - .7) * sin(turn + seed * 9) + .3 * sin(t * 1.7), sin(turn)) * reach;
	way += float3(sin(t * 4.3), sin(t * 5.1 + 2), cos(t * 3.7)) * (moth ? .075 : .05);
	way += float3(sin(t * 11.7), cos(t * 9.9), sin(t * 13.1)) * .018;
	float3 w = windAt(lamp.xz, 1);
	s.p = lamp + way + float3(w.x, 0, w.y) * .03 * reach;
	s.p.y -= reach * .25; // the hood is above
	s.v = float3(-sin(turn) * side, .2, cos(turn) * side);
	s.a = lampColor[n].w * saturate((moths.x - pick(h, 1) + .1) * 6) * (1 - smoothstep(moth ? 24 : 17, moth ? 32 : 23, distance(s.p, eye.xyz)));
}

void firefly(uint id, inout Speck s)
{
	uint slot = id - MIDGES;
	int2 lattice = int2(floor(eye.xz / 3.5)) - 8 + int2(slot % 16, slot / 16);
	uint h = place(lattice * 7 + int2(round(float2(world.xy) / 3.5)) * 7);
	float2 base = (lattice + float2(pick(h, 1), pick(h, 2))) * 3.5;
	float4 a = coverA.Load(cell(base)), b = coverB.Load(cell(base));
	float t = eye.w * (.35 + .3 * pick(h, 3)) + pick(h, 4) * 90;
	float3 way = float3(sin(t) + .4 * sin(t * 2.3), .35 * sin(t * 1.7) + .25 * sin(t * .6), cos(t * .8) + .4 * cos(t * 1.9));
	s.v = 0;
	s.p = float3(base.x, ground(base) + .9 + pick(h, 5) * .8, base.y) + way;
	float glow = pow(saturate(.5 + .5 * sin(eye.w * (1.1 + pick(h, 6)) + pick(h, 7) * 60)), 5);
	s.a = (pick(h, 8) < likes(4, b.x, a, b) * rates2.x) * glow * (1 - smoothstep(20, 27, distance(s.p, eye.xyz)));
}

[numthreads(64, 1, 1)]
void moveCS(uint3 thread : SV_DispatchThreadID)
{
	uint id = thread.x;
	if (id >= TOTAL) return;
	Speck s = specks[id];
	s.p += move.xyz;
	if (id < POLLEN) drift(id, s);
	else if (id < LEAVES) leaf(id, s);
	else if (id < MIDGES) midge(id, s);
	else if (id < FLIES) firefly(id, s);
	else moth(id, s);
	specks[id] = s;
}

Texture2D<float> sunMap : register(t3);
SamplerComparisonState compare : register(s1);
[numthreads(64, 1, 1)]
void shadeCS(uint3 thread : SV_DispatchThreadID)
{
	uint id = thread.x;
	if (id >= TOTAL) return;
	Speck s = specks[id];
	if (s.a <= 0) return;
	if (!options.y && s.light >= 0) return;
	float4 q = mul(float4(s.p, 1), shadow);
	q.xyz /= q.w;
	float2 uv = q.xy * float2(.5, -.5) + .5;
	float light = options.y ? -1 : 1;
	if (all(abs(q.xy) < .98)) light = sunMap.SampleCmpLevelZero(compare, uv, q.z - .0004);
	specks[id].light = light;
}
)";

static const char GammaAirDraw[] = R"(
StructuredBuffer<Speck> specks : register(t4);
Texture2D leaves : register(t5);
SamplerState smooth : register(s2);
struct Pixel
{
	float4 clip : SV_Position;
	float4 uv : TEXCOORD0; // quad, atlas
	nointerpolation float4 colour : TEXCOORD1;
	nointerpolation float2 kind : TEXCOORD2;
};

float3 lamps(float3 p, float3 ray)
{
	float3 sum = 0;
	for (int i = 0; i < world.z; i++)
	{
		float3 d = p - lampPos[i].xyz;
		float r = length(d);
		float fall = saturate(1 - r / max(.01, lampPos[i].w));
		float3 to = d / max(r, .01);
		float cone = lampDir[i].w < -1 ? 1 : smoothstep(lampDir[i].w, lerp(lampDir[i].w, 1, .6), dot(to, lampDir[i].xyz));
		// Light that goes on towards the eye is much stronger.
		float back = saturate(dot(to, -ray));
		sum += lampColor[i].rgb * fall * fall * cone * (.45 + 1.6 * back * back * back);
	}
	return sum;
}

Pixel airVS(uint v : SV_VertexID)
{
	uint id = v / 6, corner = v % 6;
	Pixel o = (Pixel)0;
	o.clip = float4(-3, -3, 0, 1);
	Speck s = specks[id];
	float3 d = s.p - eye.xyz;
	float z = dot(d, cross(right.xyz, up.xyz));
	if (s.a <= .003 || z < .22) return o;
	float2 q = float2(corner == 1 || corner == 4 || corner == 5 ? 1 : -1, corner == 2 || corner == 3 || corner == 5 ? 1 : -1);
	float r = length(d), seed = pick(id, 9);
	float3 ray = d / r;
	float light = s.light < 0 ? 1 : s.light * options.w;
	float open = coverB.Load(cell(s.p.xz)).x;
	float back = pow(saturate(dot(ray, -sunDir.xyz)), 6);
	float3 sky = skyColor.rgb * lerp(.18, 1, open), sun = sunColor.rgb * light, lamp = lamps(s.p, ray);
	float pixel = skyColor.w * z, exposure = sunDir.w;
	float2 size, axis = float2(0, 1);
	float alpha = s.a * rates2.w, solid = 1, kind = 0;
	float3 lit;
	if (id < POLLEN)
	{
		bool dust = id < DUST;
		// Close specks are out of focus: wider and weaker.
		float real = dust ? .0013 + .0022 * seed * seed : .0045 + .0065 * seed * seed;
		float shown = max(real, pixel * (dust ? 1.5 : 2.2)) + (dust ? .005 : .009) * saturate(1 - z / 1.7);
		size = shown;
		lit = sky * (dust ? .3 : .6) + sun * (1 + 9 * back) + lamp * 1.5;
		lit *= dust ? float3(1, .9, .74) : float3(1, .88, .5);
		alpha *= saturate(real / shown * 3) * smoothstep(.22, .6, z);
		solid = .15;
	}
	else if (id < LEAVES)
	{
		float angle = seed * 77 + eye.w * (1.8 + seed * 3) * saturate(length(s.v) * 2);
		axis = float2(cos(angle), sin(angle));
		float turn = .3 + .7 * abs(cos(angle * 1.7 + seed * 9));
		size = float2((.05 + .035 * seed) * turn, .05 + .035 * seed);
		alpha = saturate(s.a * 3) * smoothstep(.35, 1.1, z) * saturate(rates2.w);
		lit = lerp(float3(.62, .34, .11), float3(.72, .6, .2), pick(id, 10));
		lit = lerp(lit, lerp(float3(.6, .17, .05), float3(.7, .33, .08), pick(id, 10)), where2[2].w);
		lit *= .75 + .5 * pick(id, 11);
		lit = lerp(dot(lit, .3333), lit, .75);
		lit *= sky * .42 + sun * (.45 + .9 * back) + lamp;
		kind = 1;
		uint frame = id & 3;
		o.uv.zw = (q * float2(.5, -.5) + .5 + float2(frame & 1, frame >> 1)) * .5;
	}
	else if (id < MIDGES)
	{
		float shown = max(.0045 + .002 * seed, pixel * 1.3);
		size = float2(shown, shown * .75);
		alpha *= saturate((.005 + .002 * seed) / shown * 1.6) * smoothstep(.4, 1.1, z) * .85;
		lit = .05 * sky + sun * (.08 + 2.2 * back) + lamp;
	}
	else if (id >= FLIES && (id - FLIES) % 64 == 0)
	{
		uint n = (id - FLIES) / 64;
		float3 to = -ray;
		float cone = lampDir[n].w < -1 ? 1 : lerp(.35, 1, smoothstep(-.3, .6, dot(to, lampDir[n].xyz)));
		size = .5 + .03 * r;
		d -= ray * min(.2, r * .3); // before the wall the lamp hangs on
		lit = lampColor[n].rgb * .4 * cone;
		alpha = s.a * smoothstep(.3, 1.2, z);
		kind = 4;
		solid = 0; // laid over softly in the pixel shader
	}
	else if (id >= FLIES)
	{
		bool moth = (id - FLIES) % 64 >= 48;
		float real = moth ? .007 + .007 * seed * seed : .0022 + .0016 * seed, shown = max(real, pixel * (moth ? 1.6 : 1.1));
		size = shown;
		alpha *= saturate(real / shown * 1.5) * smoothstep(.3, .8, z);
		// Wings let the light of the lamp through.
		lamp /= 1 + dot(lamp, .3333) * exposure * 1.15; // never as bright as the lamp itself
		lit = sky * .15 + lamp * (moth ? .75 : 1) * lerp(float3(1, .86, .66), float3(.9, .92, .9), pick(id, 10));
		if (moth && shown < real * 2.5)
		{
			float flap = eye.w * (52 + 20 * seed) + seed * 80, lean = seed * 40 + eye.w * (1 + seed);
			axis = normalize(float2(.45 * sin(lean), 1));
			size.x *= .3 + .7 * abs(sin(flap));
			kind = 3;
		}
		solid = .6;
	}
	else
	{
		size = max(.085, pixel * 7);
		alpha = s.a * saturate(rates2.w);
		lit = 0;
		kind = 2;
	}
	if (alpha < .004) return o;
	float3 shown = 1 - exp(-lit * exposure);
	o.colour = float4(shown, alpha);
	o.kind = float2(kind, solid);
	float2 e = axis * q.y * size.y + float2(axis.y, -axis.x) * q.x * size.x;
	o.clip = mul(float4(d + right.xyz * e.x + up.xyz * e.y, 1), view);
	o.uv.xy = q;
	return o;
}

struct Result { float4 colour : SV_Target0; float4 heat : SV_Target1; float4 motion : SV_Target2; };
Result airPS(Pixel p)
{
	Result o = (Result)0;
	float r = dot(p.uv.xy, p.uv.xy), a = p.colour.a;
	float3 c = p.colour.rgb;
	if (p.kind.x == 1)
	{
		float4 t = leaves.Sample(smooth, p.uv.zw);
		a *= saturate((t.a - .2) * 5);
		c *= .45 + 1.3 * dot(t.rgb, .3333);
	}
	else if (p.kind.x == 2)
	{
		float core = exp(-r * 26), halo = exp(-r * 4.5) * saturate(1 - r);
		o.colour = float4((core * float3(.95, 1, .62) + halo * .3 * float3(.62, .9, .22)) * a, 0);
		o.motion = saturate(core * a);
		return o;
	}
	else if (p.kind.x == 4)
	{
		float glow = (exp(-r * 6) * .25 + exp(-r * 1.8) * .1) * saturate(1 - r) * a;
		// What is lit already takes less of it, so a wall behind the lamp never burns out.
		o.colour = float4(c * glow, saturate(glow * max(c.r, max(c.g, c.b))));
		return o;
	}
	else if (p.kind.x == 3)
	{
		// two pairs of wings and a body
		float2 q = float2(abs(p.uv.x), p.uv.y);
		float2 f = (q - float2(.5, .22)) / float2(.5, .6), b = (q - float2(.34, -.45)) / float2(.36, .42);
		float body = saturate(1.4 - 9 * q.x) * saturate(3 - 4 * abs(q.y + .05));
		a *= saturate(max(max(2.2 - 2.2 * dot(f, f), 2 - 2 * dot(b, b)), body));
		c *= lerp(.6 + .4 * q.x - .25 * saturate(1 - 9 * length(q - float2(.55, .3))), .3, body);
	}
	else a *= saturate(1 - r) * saturate(1.6 - r);
	clip(a - .002);
	o.colour = float4(c * a, a * p.kind.y);
	o.motion = saturate(a * 1.5);
	return o;
}
)";
