// Rays through the world, DXR 1.1 from compute shaders. Built ahead by tools/rays.ps1 into GammaRays.bytecode.h.
// Everything here is relative to the units of the pack: light is linear, a surface gives back albedo * light.
#define GROUP(n) [numthreads(n, n, 1)]
struct Lamp { float3 at; float range; float3 colour; float cone; float3 dir; float pad; };
cbuffer Frame : register(b0)
{
	float3 right; float tanX;
	float3 up; float tanY;
	float3 front; uint frame;
	float3 eye; uint bounces; // 0 only shadows and corners
	float3 sunDir; float sunSize;
	float3 sunColour; float reach;
	uint2 size, small; // the picture and its half
	float3 moved; uint lampCount; // eye minus the eye of the last frame
	float2 pixel; float fresh; uint whole; // whole: the light of the sky is counted by rays too
	float3 frontWas; float pad0;
}
cbuffer Pass : register(b1) { uint A, B, C, D, E; float step; }

RaytracingAccelerationStructure world : register(t0);
StructuredBuffer<Lamp> lamps : register(t1);
Texture2D<float4> atlas : register(t2);
Texture2D<float4> sky : register(t3);
RWTexture2D<float4> img[32] : register(u0);
ByteAddressBuffer bones : register(t1);
RWByteAddressBuffer bent : register(u0, space1);
ByteAddressBuffer chunks[] : register(t0, space1); // of every chunk: a line for each part, indices, normals with places on the texture
SamplerState smoothly : register(s0);

#define DEPTH 0 // metres, negative on hands
#define SURFACE 1 // normal, gloss + material * 2
#define MOTION 2
#define SUN 3 // ready mask
#define LIGHT 4 // ready light and corners, half size
#define MIRROR 5 // ready reflections, half size
// Who a ray may meet
#define WORLD 1
#define ALL 3 // with people, beasts and things
#define WATER 4

static uint seed;
void start(uint2 p, uint salt) { seed = (p.x * 1973 + p.y * 9277 + (frame + salt * 101) * 26699) | 1; }
float rnd()
{
	seed = seed * 747796405u + 2891336453u;
	uint w = ((seed >> ((seed >> 28) + 4)) ^ seed) * 277803737u;
	return ((w >> 22) ^ w) * 2.3283064365387e-10;
}
void basis(float3 n, out float3 a, out float3 b)
{
	float s = n.z >= 0 ? 1 : -1, k = -1 / (s + n.z), m = n.x * n.y * k;
	a = float3(1 + s * n.x * n.x * k, s * m, -s * n.x);
	b = float3(m, s + n.y * n.y * k, -n.y);
}
float3 around(float3 n) // more often along the normal
{
	float u = rnd(), v = rnd() * 6.2831853, r = sqrt(u);
	float3 a, b;
	basis(n, a, b);
	return normalize(a * (r * cos(v)) + b * (r * sin(v)) + n * sqrt(max(0, 1 - u)));
}
float3 within(float3 d, float size)
{
	float r = sqrt(rnd()) * size, v = rnd() * 6.2831853;
	float3 a, b;
	basis(d, a, b);
	return normalize(d + a * (r * cos(v)) + b * (r * sin(v)));
}
float3 heaven(float3 d)
{
	float2 q = d.xz / (abs(d.x) + abs(d.y) + abs(d.z));
	if (d.y < 0) q = (1 - abs(q.yx)) * float2(q.x >= 0 ? 1 : -1, q.y >= 0 ? 1 : -1);
	return sky.SampleLevel(smoothly, q * .5 + .5, 0).rgb;
}

float2 place(ByteAddressBuffer b, uint4 part, uint prim, float2 bary, out float3 n)
{
	uint at = part.x + prim * 6;
	uint2 raw = b.Load2(at & ~3u);
	uint3 i = (at & 2) ? uint3(raw.x >> 16, raw.y & 0xffff, raw.y >> 16) : uint3(raw.x & 0xffff, raw.x >> 16, raw.y & 0xffff);
	uint2 v0 = b.Load2(part.y + i.x * 8), v1 = b.Load2(part.y + i.y * 8), v2 = b.Load2(part.y + i.z * 8);
	float3 w = float3(1 - bary.x - bary.y, bary);
	#define TURN(v) (float3((v.x >> 16) & 255, (v.x >> 8) & 255, v.x & 255) / 127.5 - 1)
	n = TURN(v0) * w.x + TURN(v1) * w.y + TURN(v2) * w.z;
	#define SPOT(v) float2(int(v.y << 16) >> 16, int(v.y) >> 16)
	return (SPOT(v0) * w.x + SPOT(v1) * w.y + SPOT(v2) * w.z) * asfloat(part.w);
}
float4 skin(uint id, float2 uv)
{
	float2 tile = float2(id % 64, id / 64);
	return atlas.SampleLevel(smoothly, (tile + frac(uv) * (63. / 64) + .5 / 64) / float2(64, 32), 0);
}
bool solid(uint chunk, uint part, uint prim, float2 bary)
{
	ByteAddressBuffer b = chunks[NonUniformResourceIndex(chunk & 4095)];
	uint4 p = b.Load4(((chunk >> 12) + part) * 16);
	float3 n;
	float2 uv = place(b, p, prim, bary, n);
	return skin(p.z & 0xffff, uv).a > .4 + .45 * rnd(); // the game cuts at .78; in a small picture it is known only how much of the place is covered
}

// The wrong side of a solid surface is not there for a ray, as it is not there in the picture: levels are full of
// one-sided sheets that nobody was to see from behind. Trees are met from both sides.
#define SIDES RAY_FLAG_CULL_BACK_FACING_TRIANGLES
struct Hit { float3 at, normal, albedo, glow; float away; bool water; };
#define LOOK(q) while (q.Proceed()) if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && solid(q.CandidateInstanceID(), q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) q.CommitNonOpaqueTriangleHit();

float blocked(float3 from, float3 dir, float start1, float range, uint mask = ALL) // metres to what is in the way, 0 if nothing
{
	RayDesc r = {from, start1, dir, range};
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | SIDES> q;
	q.TraceRayInline(world, 0, mask, r);
	LOOK(q)
	return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? max(q.CommittedRayT(), .001) : 0;
}
bool meet(float3 from, float3 dir, float start1, float range, out Hit h, uint mask = ALL)
{
	h = (Hit)0;
	h.away = range;
	RayDesc r = {from, start1, dir, range};
	RayQuery<SIDES> q;
	q.TraceRayInline(world, 0, mask, r);
	LOOK(q)
	if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
	h.away = q.CommittedRayT();
	h.at = from + dir * h.away;
	uint who = q.CommittedInstanceID(); // the chunk and its first part
	ByteAddressBuffer b = chunks[NonUniformResourceIndex(who & 4095)];
	uint4 p = b.Load4(((who >> 12) + q.CommittedGeometryIndex()) * 16);
	float3 n;
	float2 uv = place(b, p, q.CommittedPrimitiveIndex(), q.CommittedTriangleBarycentrics(), n);
	n = normalize(mul((float3x3)q.CommittedObjectToWorld3x4(), n) + 1e-5);
	h.normal = dot(n, dir) > 0 ? -n : n;
	h.albedo = min(pow(max(skin(p.z & 0xffff, uv).rgb, 0), 2.2), .85);
	h.water = (p.z & 0x20000) != 0;
	h.glow = (p.z & 0x10000) ? h.albedo * 3 : 0;
	return true;
}
// Light that comes to a met place straight from the sun and from one of the lamps.
float3 direct(Hit h)
{
	float3 from = h.at + h.normal * .02, sum = 0;
	float facing = dot(h.normal, sunDir);
	if (facing > 0 && any(sunColour > 0) && !blocked(from, within(sunDir, sunSize), .01, reach)) sum = sunColour * facing;
	float total = 0, best = 0;
	uint chosen = 0;
	for (uint i = 0; i < lampCount; i++)
	{
		Lamp l = lamps[i];
		float3 to = l.at - h.at;
		float d2 = dot(to, to), near = saturate(1 - d2 / (l.range * l.range));
		if (near <= 0) continue;
		float3 t = to / sqrt(max(d2, .0001));
		if (dot(-t, l.dir) < l.cone) continue;
		float w = pow(near, 2.2) * saturate(dot(h.normal, t)) * max(l.colour.r, max(l.colour.g, l.colour.b));
		if (w <= 0) continue;
		total += w;
		if (rnd() * total < w) best = w, chosen = i;
	}
	if (total > 0)
	{
		Lamp l = lamps[chosen];
		float3 to = l.at - from;
		float d = length(to), near = saturate(1 - d * d / (l.range * l.range));
		if (!blocked(from, to / max(d, .001), .01, max(d - .3, .02)))
			sum += l.colour * (pow(near, 2.2) * saturate(dot(h.normal, to / max(d, .001))) * total / best);
	}
	return sum;
}

struct Point { float3 at, normal; float z, gloss; int mtl; bool plant; };
Point look(uint2 p)
{
	Point o = (Point)0;
	o.z = img[DEPTH][p].x;
	float4 s = img[SURFACE][p];
	o.normal = normalize(s.xyz + 1e-6);
	o.mtl = int(s.w * .5);
	o.gloss = s.w - o.mtl * 2;
	o.plant = o.mtl == 1;
	float2 n = (float2(p) + .5) / size * float2(2, -2) + float2(-1, 1) + pixel;
	float z = abs(o.z);
	o.at = eye + (front + right * (n.x * tanX) + up * (n.y * tanY)) * z;
	return o;
}

// The relief of materials draws a place a little deeper than the surface is, and a ray from there would start under it.
void raise(inout Point s)
{
	if (s.z < .3 || s.z > 10) return;
	float3 d = s.at - eye;
	float far1 = length(d);
	float met = blocked(eye, d / far1, max(far1 - .25, .05), far1, WORLD);
	if (met) s.at = eye + d * (met / far1);
}

// Black squares in one frame, white ones in the next, the rest is remembered
GROUP(8) void sunCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= size) || ((p.x + p.y + frame) & 1)) return;
	Point s = look(p);
	float seen = 1, away = 0;
	if (s.z > .05 && s.z < reach * 1.5 && any(sunColour > 0))
	{
		float facing = dot(s.normal, sunDir);
		if (facing > 0 || s.plant)
		{
			start(p, 1);
			raise(s);
			float skip = .006 + s.z * .0012;
			away = blocked(s.at + s.normal * skip * 2, within(sunDir, sunSize), s.plant ? .25 + s.z * .004 : skip, reach);
			if (away) seen = 0;
		}
	}
	img[A][p] = float4(seen, away / reach, 0, 0);
}

uint2 whole1(uint2 p) { return min(p * 2 + uint2(frame & 1, (frame >> 1) & 1), size - 1); }

GROUP(8) void lightCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= small)) return;
	Point s = look(whole1(p));
	img[C][p] = float4(s.normal, abs(s.z)); // what the half picture was made of
	if (abs(s.z) < .01 || abs(s.z) > reach * 2)
	{
		img[A][p] = float4(whole ? heaven(s.normal) : 0, 1);
		return;
	}
	start(p, 2);
	raise(s);
	float3 sum = 0, part = 1, n = s.plant ? normalize(s.normal + float3(0, .7, 0)) : s.normal;
	float3 from = s.at + n * (.01 + abs(s.z) * .002), dir = around(n);
	float corner = 1;
	for (uint i = 0; i <= max(bounces, 1); i++)
	{
		Hit h;
		if (!meet(from, dir, .005, i ? 60 : reach, h))
		{
			if (i || whole) sum += part * heaven(dir);
			break;
		}
		if (!i) corner = saturate(h.away / 2.5);
		sum += part * h.glow;
		if (i == max(bounces, 1)) break;
		part *= h.albedo;
		sum += part * direct(h);
		if (i + 1 >= bounces) { sum += part * heaven(h.normal) * .3; break; } // the rest of the way is guessed
		from = h.at + h.normal * .02;
		dir = around(h.normal);
	}
	float most = max(sum.r, max(sum.g, sum.b));
	if (most > 8) sum *= 8 / most; // rare bright finds would twinkle
	img[A][p] = float4(any(isnan(sum)) || any(isinf(sum)) ? 0 : sum, sqrt(corner));
}

float3 seen(Hit h, float3 dir) // how a met place looks from where the ray came
{
	float3 light = h.albedo * (direct(h) + heaven(h.normal) * .5) + h.glow;
	if (h.water) light = lerp(light * .25, heaven(reflect(dir, h.normal)), .02 + .98 * pow(1 - saturate(-dot(dir, h.normal)), 5));
	return light;
}

GROUP(8) void mirrorCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= small)) return;
	Point s = look(whole1(p));
	float4 result = 0;
	if (s.z > .05 && s.z < reach && !s.plant && s.gloss > .12)
	{
		start(p, 3);
		raise(s);
		float3 v = normalize(s.at - eye);
		float rough = saturate(1 - s.gloss);
		float3 dir = within(reflect(v, s.normal), rough * rough * .6);
		if (dot(dir, s.normal) > .01)
		{
			Hit h;
			float3 light;
			if (meet(s.at + s.normal * (.01 + s.z * .002), dir, .01, reach, h, ALL | WATER)) light = seen(h, dir);
			else h.away = reach, light = heaven(dir);
			if (!whole) light -= heaven(dir); // the pack has already laid the sky there
			float edge = 1 - saturate(-dot(v, s.normal));
			result = float4(light * (.04 + .96 * pow(edge, 5)) * smoothstep(.12, .5, s.gloss), h.away);
		}
	}
	img[A][p] = result;
}

// What water mirrors, in the colours of the ready picture: the shader of the pack takes it where the screen does not know
GROUP(8) void waterCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= small)) return;
	float4 result = 0;
	uint2 w = whole1(p);
	float2 n = (float2(w) + .5) / size * float2(2, -2) + float2(-1, 1) + pixel;
	float3 dir = front + right * (n.x * tanX) + up * (n.y * tanY);
	float z = img[DEPTH][w].x, more = length(dir);
	dir /= more;
	RayDesc r = {eye, .05, dir, z > .05 ? min(z * more + .1, reach) : reach};
	RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
	q.TraceRayInline(world, 0, WATER, r);
	q.Proceed();
	if (z >= 0 && q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
	{
		uint who = q.CommittedInstanceID();
		ByteAddressBuffer b = chunks[NonUniformResourceIndex(who & 4095)];
		float3 up1;
		place(b, b.Load4(((who >> 12) + q.CommittedGeometryIndex()) * 16), q.CommittedPrimitiveIndex(), q.CommittedTriangleBarycentrics(), up1);
		up1 = normalize(up1 + float3(0, 1e-4, 0));
		if (dot(up1, dir) > 0) up1 = -up1;
		start(p, 4);
		dir = reflect(dir, up1);
		Hit h;
		if (meet(eye + r.Direction * q.CommittedRayT() + up1 * .02, dir, .01, reach, h))
		{
			float3 light = seen(h, dir);
			light = any(isnan(light)) ? 0 : max(light, 0);
			result = float4(pow(saturate(light / (light + 1) * 1.0893), 1 / 2.2), 1 - smoothstep(.45, 1, h.away / reach));
		}
	}
	img[A][p] = result;
}

// A mesh as its bones hold it: A the mesh among the chunks, B its bones, C how many points, D where normals go, E where points go
[numthreads(64, 1, 1)] void bendCS(uint id : SV_DispatchThreadID)
{
	if (id >= C) return;
	ByteAddressBuffer b = chunks[A];
	float3 at = asfloat(b.Load3(id * 32));
	uint4 v = b.Load4(id * 32 + 12); // normal, place on the texture, weights, bones
	float3 n = float3((v.x >> 16) & 255, (v.x >> 8) & 255, v.x & 255) / 127.5 - 1, to = 0, turned = 0;
	for (uint i = 0; i < 4; i++)
	{
		float w = ((v.z >> i * 8) & 255) / 255.;
		if (w <= 0) continue;
		uint k = B + ((v.w >> i * 8) & 255) * 48;
		float3x4 m = float3x4(asfloat(bones.Load4(k)), asfloat(bones.Load4(k + 16)), asfloat(bones.Load4(k + 32)));
		to += mul(m, float4(at, 1)) * w;
		turned += mul((float3x3)m, n) * w;
	}
	uint3 c = uint3(saturate(normalize(turned + 1e-6) * .5 + .5) * 255 + .5);
	bent.Store2(D + id * 8, uint2(c.x << 16 | c.y << 8 | c.z, v.y));
	bent.Store3(E + id * 12, asuint(to));
}

// The same place in the last frame, by four neighbours that still are the same surface.
bool before(float2 at, uint2 all, uint kept, float z, float3 n, uint a, uint b, out float4 va, out float4 vb)
{
	va = vb = 0;
	float2 f = at * all - .5;
	int2 low = floor(f);
	float2 w = f - low;
	float sum = 0;
	for (int i = 0; i < 4; i++)
	{
		int2 q = low + int2(i & 1, i >> 1);
		if (any(q < 0) || any(q >= int2(all))) continue;
		float4 k = img[kept][q];
		if (abs(k.w - z) > .04 * z + .03 || dot(k.xyz, n) < .8) continue;
		float x = (i & 1 ? w.x : 1 - w.x) * (i >> 1 ? w.y : 1 - w.y) + .001;
		va += img[a][q] * x;
		vb += img[b][q] * x;
		sum += x;
	}
	if (sum < .01) return false;
	va /= sum, vb /= sum;
	return true;
}
// How far from the last eye the place was.
float oldDepth(Point s) { return dot(s.at - eye + moved, frontWas); }

// A new, B old result, C old count, D result, E count. step: 1 for the half picture
GROUP(8) void keepCS(uint2 p : SV_DispatchThreadID)
{
	uint2 all = step > .5 ? small : size;
	if (any(p >= all)) return;
	uint2 q = step > .5 ? whole1(p) : p;
	Point s = look(q);
	float4 now = img[A][p], old, count;
	bool guess = step < .5 && ((p.x + p.y + frame) & 1); // this one was not asked in this frame
	if (guess) now = (img[A][uint2(p.x ? p.x - 1 : 1, p.y)] + img[A][uint2(min(p.x + 1, all.x - 1), p.y)] + img[A][uint2(p.x, p.y ? p.y - 1 : 1)] + img[A][uint2(p.x, min(p.y + 1, all.y - 1))]) * .25;
	float2 was = (float2(p) + .5) / all - img[MOTION][q].xy;
	float n = 1;
	if (fresh < .5 && s.z != 0 && before(was, all, step > .5 ? 24 : 26, oldDepth(s), s.normal, B, C, old, count))
	{
		float4 mean = 0, square = 0;
		for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++)
		{
			float4 v = img[A][clamp(int2(p) + int2(x, y), 0, int2(all) - 1)];
			mean += v, square += v * v;
		}
		mean /= 25;
		float4 wide = sqrt(max(square / 25 - mean * mean, 0)) * (step > .5 ? 2.5 : .8) + .02;
		old = clamp(old, mean - wide, mean + wide);
		n = min(count.x * 255 + 1, step > .5 ? 28 : 10);
		now = lerp(old, now, (guess ? .4 : 1) / n);
	}
	img[D][p] = now;
	img[E][p] = float4(n / 255, 0, 0, 0);
}

static const float bell[3] = {.375, .25, .0625};
// A from, D to, C surface of the half picture, step between taps
GROUP(8) void smoothCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= small)) return;
	float4 me = img[C][p], sum = img[A][p] * .140625;
	float total = .140625, lit = dot(img[A][p].rgb, .333);
	int gap = int(step);
	for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++)
	{
		int2 q = int2(p) + int2(x, y) * gap;
		if (!(x | y) || any(q < 0) || any(q >= int2(small))) continue;
		float4 s = img[C][q], v = img[A][q];
		float w = bell[abs(x)] * bell[abs(y)] * exp(-abs(s.w - me.w) * 30 / (me.w * gap + .1)) * pow(saturate(dot(s.xyz, me.xyz)), 24);
		w *= exp(-abs(dot(v.rgb, .333) - lit) / (.35 * lit + .04) * .5);
		sum += v * w;
		total += w;
	}
	img[D][p] = sum / total;
}
// The mask of the sun: the farther what throws the shadow, the softer.
GROUP(8) void softCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= size)) return;
	Point me = look(p);
	float2 v0 = img[A][p].xy;
	float sum = v0.x, total = 1;
	if (me.z > .05)
	{
		float away = v0.y;
		[unroll] for (int k = 0; k < 4; k++) away = max(away, img[A][clamp(int2(p) + int2(k == 0 ? 2 : k == 1 ? -2 : 0, k == 2 ? 2 : k == 3 ? -2 : 0), 0, int2(size) - 1)].y);
		float wide = clamp(away * reach * sunSize * size.y / (2 * tanY * me.z), .6, 5);
		if (away > 0) for (int i = 0; i < 8; i++)
		{
			float a = i * 2.399963 + (p.x * 3 + p.y * 5 & 7) * .7854, r = sqrt((i + .5) / 8) * wide;
			int2 q = int2(p) + int2(round(float2(cos(a), sin(a)) * r));
			if (any(q < 0) || any(q >= int2(size))) continue;
			Point s = look(q);
			float w = exp(-abs(s.z - me.z) * 40 / me.z) * saturate(dot(s.normal, me.normal) * 4 - 3 + (me.plant ? 4 : 0));
			sum += img[A][q].x * w;
			total += w;
		}
	}
	img[D][p] = sum / total;
}
// The surface is kept for the next frame.
GROUP(8) void rememberCS(uint2 p : SV_DispatchThreadID)
{
	if (any(p >= size)) return;
	Point s = look(p);
	img[A][p] = float4(s.normal, abs(s.z));
	if (all(p < small)) img[B][p] = img[C][p];
}
