#pragma once
static const char* GammaStageShader = R"HLSL(
cbuffer Stage : register(b0)
{
	row_major float4x4 full, shadow, view;
	float4 eye, right, up, front; // front.w: metres of the far side
	float4 sun, light, fog, look; // light: power, around, rim, sky; fog: thickness, height, time, colour; look: shade, grain, width, height
	float4 frame; // shift, rise of the middle; tangents of the half angles
	float4 air, bits; // night, clouds, rain, lightning; wind, leaves, fireflies, dust
};
Texture2D texP : register(t0);
Texture2D texC : register(t1);
Texture2D<float> texS : register(t2);
SamplerState pick : register(s0);
SamplerState wide : register(s1);
SamplerComparisonState cmp : register(s2);

// --- scenery, into the same targets as the materials of the game
struct V { float3 p : POSITION; float4 n : NORMAL; float2 t : TEXCOORD; int4 r : ROOT; };
struct I { float4 h : SV_Position; float2 t : T; float3 n : N; float3 v : P; float3 w : W; };
I sceneVS(V v)
{
	#ifdef SWAY
	// A plant bends from its root as one body: all of it moves in one time, the foot stands, the top goes farthest. Tall ones are slow. Only leaves tremble by themselves.
	float3 root = v.r.xyz / 200.; float tall = max(abs(v.r.w) / 200., .1), up = max(v.p.y - root.y, 0), part = saturate(up / tall), own = dot(root.xz, float2(.9, 1.7));
	float t = fog.z * clamp(3.4 / sqrt(tall), .8, 3), gust = .55 + .45 * sin(fog.z * .41 - dot(root.xz, float2(-.05, .02)));
	float2 go = float2(-1, .35) * (.55 + .45 * sin(t + own)) + float2(.35, 1) * .22 * sin(t * .73 + own * 2);
	go *= bits.x * gust * min(tall * .045, .55) * part * sqrt(part);
	v.p.xz += go; v.p.y -= dot(go, go) / max(up, .2) * .6;
	if (v.r.w < 0) v.p += bits.x * gust * part * min(tall * .008, .022) * sin(fog.z * float3(7.1, 8.3, 6.4) + v.p.yzx * 2.3 + own);
	#endif
	I o; o.h = mul(float4(v.p, 1), full); o.t = v.t; o.w = v.p;
	o.n = mul(v.n.xyz, (float3x3)view); o.v = mul(float4(v.p, 1), view).xyz; return o;
}
struct G { float4 p : SV_Target0; float4 c : SV_Target1; };
Texture2D leaf : register(t0);
// Dark places of a picture lie lower: it gives relief to surfaces seen from near by.
float3 rough(float3 n, float3 v, float height)
{
	float3 x = ddx(v), y = ddy(v), a = cross(y, n), b = cross(n, x); float d = dot(x, a);
	float2 g = clamp(float2(ddx(height), ddy(height)), -.02, .02); g *= saturate(1.2 - length(v) * .06);
	return normalize(abs(d) * n - sign(d) * (g.x * a + g.y * b) + n * 1e-7);
}
G scenePS(I i, bool face : SV_IsFrontFace)
{
	float4 c = leaf.Sample(wide, i.t);
	#ifdef CUT
	clip(c.a - .4);
	#endif
	float3 n = normalize(i.n);
	if (dot(n, i.v) > 0) n = -n;
	#ifndef CUT
	n = rough(n, i.v, dot(c.rgb, .33) * .03);
	#endif
	G o; o.p = float4(atan2(n.y, n.x) / 3.14159, n.z, i.v.z, 1); o.c = float4(c.rgb, .12); return o;
}
void sceneShadowPS(I i)
{
	#ifdef CUT
	clip(leaf.Sample(wide, i.t).a - .4);
	#endif
}

Texture2D gMask : register(t3);
Texture2D gGrass : register(t4);
Texture2D gAsphalt : register(t5);
Texture2D gEarth : register(t6);
Texture2D gPlates : register(t7);
Texture2D gCracks : register(t8);
Texture2D gStones : register(t9);
float noise(float3 x);
// The ground of the location by its own mask: grass, asphalt, earth and slabs. The asphalt is old: cracks and holes with stones in them.
)HLSL" R"HLSL(// How high the ground stands, in metres: taken from softened pictures and never from neighbouring points of the screen, or it trembles.
float height(float2 u, float4 m, float hole)
{
	float crack = min(smoothstep(.15, .55, gCracks.SampleBias(wide, u / 5, 1).r), smoothstep(.1, .5, gCracks.SampleBias(wide, u / 13 + .3, .5).r));
	return m.g * (crack * (1 - hole) + hole * (dot(gStones.SampleBias(wide, u / 2.6, 1).rgb, .4) - .8)) * .018 + (m.b * dot(gEarth.SampleBias(wide, u / 4.5, 1.5).rgb, .33) + m.r * dot(gGrass.SampleBias(wide, u / 4, 1.5).rgb, .33)) * .03;
}
G groundPS(I i)
{
	float4 base = leaf.Sample(wide, i.t), m = gMask.Sample(wide, i.t); float2 u = i.w.xz; m.a = saturate(1 - m.r - m.g - m.b); m /= max(dot(m, 1), .01);
	float3 earth = gEarth.Sample(wide, u / 4.5).rgb, old = gAsphalt.SampleBias(wide, u / 9, 1).rgb; float away = length(i.v);
	float worn = noise(float3(u * .33, 1)) * .65 + noise(float3(u * 1.15, 5)) * .35, hole = smoothstep(.62, .67, worn + (dot(old, .33) - .45) * .1);
	float fine_ = gCracks.Sample(wide, u / 5).r, big = gCracks.Sample(wide, u / 13 + .3).r;
	float3 asphalt = lerp(dot(old, .33).xxx, .4, .6) * lerp(.3, 1, smoothstep(.15, .5, fine_)) * lerp(.12, 1, smoothstep(.12, .42, big)) * lerp(.72, 1.12, noise(float3(u * .12, 9)));
	asphalt = lerp(asphalt, gStones.Sample(wide, u / 2.6).rgb * .55 * saturate(.35 + 1.3 * smoothstep(.62, .76, worn)), hole);
	float3 col = m.r * gGrass.Sample(wide, u / 4).rgb + m.g * asphalt + m.b * earth + m.a * lerp(gPlates.Sample(wide, u / 5).rgb * .9, asphalt, .25);
	col *= lerp(.8, 1.2, saturate(dot(base.rgb, .33) * 2.4));
	float3 n = normalize(i.n); if (dot(n, i.v) > 0) n = -n;
	float e = .012 + away * .0015, h = height(u, m, hole); float2 g = float2(height(u + float2(e, 0), m, hole), height(u + float2(0, e), m, hole)) - h;
	n = normalize(n - float3(g.x, 0, g.y) / e * saturate(1.2 - away * .025));
	G o; o.p = float4(atan2(n.y, n.x) / 3.14159, n.z, i.v.z, 1); o.c = float4(col, .06 + .06 * m.g * (1 - hole)); return o;
}
// Blood is wet and keeps a little of its colour.
G bloodPS(I i)
{
	float4 c = leaf.Sample(wide, i.t); clip(c.a - .32); float3 n = normalize(i.n); if (dot(n, i.v) > 0) n = -n;
	n = rough(n, i.v, saturate(c.a * 1.2) * .012);
	G o; o.p = float4(atan2(n.y, n.x) / 3.14159, n.z, i.v.z, 1); o.c = float4(max(c.r, .16), 0, 0, .62); return o;
}

// --- light
struct Q { float4 h : SV_Position; float2 t : T; };
Q screenVS(uint i : SV_VertexID) { Q o; o.t = float2((i << 1) & 2, i & 2); o.h = float4(o.t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
float hash(float3 p) { p = frac(p * .3183099 + .1); p *= 17; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float noise(float3 x)
{
	float3 p = floor(x), f = frac(x); f = f * f * (3 - 2 * f);
	return lerp(lerp(lerp(hash(p), hash(p + float3(1,0,0)), f.x), lerp(hash(p + float3(0,1,0)), hash(p + float3(1,1,0)), f.x), f.y),
		lerp(lerp(hash(p + float3(0,0,1)), hash(p + float3(1,0,1)), f.x), lerp(hash(p + float3(0,1,1)), hash(p + 1), f.x), f.y), f.z);
}
float cloud(float3 p) { float s = 0, a = .5; [unroll] for (int i = 0; i < 5; ++i) { s += a * noise(p); p = p * 2.03 + 7; a *= .5; } return s; }
float lit(float3 w, float bias)
{
	float4 s = mul(float4(w, 1), shadow); float2 u = s.xy * float2(.5, -.5) + .5;
	if (any(abs(u - .5) > .5) || s.z > 1) return 1;
	return texS.SampleCmpLevelZero(cmp, u, s.z - bias);
}
float lit9(float3 w, float2 at)
{
	float4 s = mul(float4(w, 1), shadow); float2 u = s.xy * float2(.5, -.5) + .5;
	if (any(abs(u - .5) > .5) || s.z > 1) return 1;
	float sum = 0, spin = 6.2831 * frac(52.9829189 * frac(dot(at, float2(.06711056, .00583715))));
	[unroll] for (int i = 0; i < 12; ++i) { float a = spin + i * 2.3999632, r = sqrt((i + .5) / 12) * 2.2 / 2048; sum += texS.SampleCmpLevelZero(cmp, u + r * float2(cos(a), sin(a)), s.z - .0006); }
	return sum / 12;
}
// clouds let the sun through in places
float gaps(float3 w, float3 toSun)
{
	float2 u = w.xz + toSun.xz / max(toSun.y, .1) * (70 - w.y);
	return smoothstep(.36 + .2 * air.y, .60 + .24 * air.y, noise(float3(u * .075, fog.z * .03)) * .7 + noise(float3(u * .19 + 5, fog.z * .05)) * .3);
}
float3 unpack(float2 n) { float2 t; sincos(n.x * 3.14159, t.x, t.y); float s = sqrt(saturate(1 - n.y * n.y)); return float3(t.y * s, t.x * s, n.y); }
float3 ray(float2 t) { float2 q = float2(t.x * 2 - 1 - frame.x, 1 - t.y * 2 - frame.y); return float3(q * frame.zw, 1); } // in the view
float thick(float y) { return fog.x * exp(-max(y, 0) / fog.y); }
float phase(float c) { float g = .72; return .16 + .84 * (1 - g * g) / pow(abs(1 + g * g - 2 * g * c), 1.5) * .22; }

float4 lightPS(Q i) : SV_Target
{
	float4 p = texP.SampleLevel(pick, i.t, 0), c = texC.SampleLevel(pick, i.t, 0);
	float3 d = ray(i.t), dw = d.x * right.xyz + d.y * up.xyz + front.xyz; float len = length(dw); dw /= len;
	float jitter = frac(52.9829189 * frac(dot(i.h.xy, float2(.06711056, .00583715))));
	bool none = p.z <= .01; float dist = none ? front.w : p.z * len;
	float3 toSun = -sun.xyz; float3 col = 0; float facing = dot(dw, toSun);
	if (none)
	{
		if (light.w > 0)
		{
			float2 q = dw.xz / max(dw.y + .12, .05); float n = cloud(float3(q * 1.25 + fog.z * .004, fog.z * .006));
			float holes = smoothstep(.30 + .3 * air.y, .60 + .3 * air.y, n);
			col = light.w * (.035 + .16 * holes * holes + (.10 + 1.5 * holes) * pow(saturate(facing), 7) + 3 * (1 - .8 * air.y) * pow(saturate(facing), 70)) * lerp(.5, 1, saturate(dw.y * 3 + .3));
			col *= 1 - .9 * air.x;
			if (air.x > .01)
			{
				// stars where the clouds are open, and the moon
				float3 s = dw * 190, id = floor(s); float star = hash(id + 3.7);
				float open = (1 - saturate(holes * 1.4)) * (1 - air.y) * saturate(dw.y * 4) * air.x;
				col += open * step(.9965, star) * saturate(1 - length(frac(s) - .5) * 2.4) * (.7 + .5 * sin(fog.z * (2 + star * 900 % 3) + star * 99));
				float moon = smoothstep(.99972, .99980, facing) * (.75 + .5 * cloud(dw * 60));
				col += air.x * saturate(1.15 - 1.3 * air.y) * (moon * 2.2 + .10 * pow(saturate(facing), 220));
			}
			col += air.w * (.25 + 1.5 * n * n);
		}
		else
		{
			// a dark room with a breath of haze behind the thing
			float2 q = float2(i.t.x * 2 - 1 - frame.x, (i.t.y * 2 - 1) * look.w / look.z) * float2(1, 1.25);
			col = .055 * exp(-dot(q, q) * 2.6) * (.35 + 1.3 * cloud(float3(q * 2.2 + fog.z * float2(.03, .012), fog.z * .035)));
		}
	}
	else
	{
		float3 n = unpack(p.xy), v = -normalize(d), nw = n.x * right.xyz + n.y * up.xyz + n.z * front.xyz, w = eye.xyz + dw * dist, nw0 = nw;
		float3 a = pow(abs(c.rgb), 2.2); float gloss = saturate(c.a);
		a *= 1 - .4 * air.z; gloss = max(gloss, .6 * air.z * saturate(nw0.y * 1.3));
		// drops break the mirror of the wet ground
		if (air.z > 0 && nw.y > .5) { float3 rq = float3(w.xz * 5, fog.z * 3); nw = normalize(nw + air.z * .35 * float3(cloud(rq) - .5, 0, cloud(rq + 31) - .5)); }
		float s = look.x > 0 ? lerp(1, lit9(w + nw * .04, i.h.xy), look.x) : 1;
		float3 vw = -dw, h = normalize(toSun + vw);
		float nl = saturate(dot(nw, toSun)), e = exp2(3 + 7 * gloss), sp = pow(saturate(dot(nw, h)), e) * (e + 8) * .04 * (.04 + gloss * .5) * (1 - .8 * air.z);
		// what lies near closes the way for the light around
		float open = 0; float2 px = float2(.35, .35 * look.z / look.w) / max(p.z, .5) / frame.z * .5;
		[unroll] for (int k = 0; k < 14; ++k)
		{
			float g = jitter * 6.2831 + k * 2.3999632, r = sqrt((k + .5) / 14); float2 u = i.t + px * r * float2(cos(g), sin(g));
			float4 z = texP.SampleLevel(pick, u, 0); if (z.z <= .01) { open += 1; continue; }
			float3 to = ray(u) * z.z - d * p.z; float m = length(to);
			open += 1 - saturate(dot(n, to / max(m, .001)) - .12) * saturate(1.4 - m * 1.6);
		}
		open = open / 14; open *= open;
		float edge = pow(1 - saturate(dot(n, v)), 3) * saturate(dot(nw, float3(0, .5, 0) + toSun * .6) + .3);
		col = a * (light.x * nl * s + (light.y + air.w * 1.6) * open * (.6 + .4 * nw.y)) + light.x * sp * s * nl + light.z * edge * open * (.05 + a * .6);
	}
	// lit haze with the shadows in it: this is what makes the rays
	if (fog.x > 0)
	{
		const int N = 40; float far = min(dist, front.w), walk = 1, sum = 0, ph = phase(facing), last = 0;
		[loop] for (int k = 0; k < N; ++k)
		{
			float x = (k + jitter) / N, at = far * x * x, st = far * (2 * x) / N; float3 w = eye.xyz + dw * at;
			float drift = .55 + .9 * noise(float3(w.x * .045 - fog.z * .12, w.y * .09, w.z * .045 + fog.z * .05));
			float t = thick(w.y) * drift * st, k2 = exp(-t);
			sum += walk * (1 - k2) * (light.x * ph * lit(w, .001) * (light.w > 0 ? gaps(w, toSun) * 1.7 : 1) + (light.y + air.w * 1.5) * .16); walk *= k2;
		}
		float over = max(sum - .4, 0); sum = min(sum, .4) + over / (1 + over * 1.9); // a low sun in thick haze does not burn the picture out
		col = col * walk + sum;
	}
	// --- what flies in the air, by sheets one behind another
	if (light.w > 0)
	{
		float glow = light.y + air.w * 1.5; float3 o = eye.xyz;
		if (air.z > .01) [loop] for (int k = 0; k < 4; ++k)
		{
			float at = 2.2 * pow(2.1, k); if (p.z > .01 && p.z < at) break;
			float2 q = d.xy * at + float2(dot(o, right.xyz), dot(o, up.xyz)); q.x += q.y * (.05 + .10 * bits.x);
			q = q * float2(24 / (1 + k * .5), 1.1) + float2(k * 17.3, fog.z * (10 + k * .8)); float2 id = floor(q), f = frac(q); float h0 = hash(float3(id, k + 2));
			float line_ = smoothstep(.10, 0, abs(f.x - .2 - .6 * h0)) * smoothstep(0, .25, f.y) * smoothstep(1, .6, f.y) * step(h0 * 57 % 1, .55 * air.z);
			col += line_ * (.03 + .16 * glow + .012 * light.x * saturate(facing)) / (1 + k * .3);
		}
		if (bits.y > .01) [loop] for (int l = 0; l < 6; ++l)
		{
			float at = 3 * pow(1.55, l); if (p.z > .01 && p.z < at) break;
			float2 q = d.xy * at + float2(dot(o, right.xyz), dot(o, up.xyz)); float cell = 1.7;
			q += float2(-fog.z * (.5 + 2.1 * bits.x) , fog.z * (.55 + .1 * l)) + .35 * sin(fog.z * float2(.9, .7) + l * 2 + q.yx * .6); q /= cell; float2 id = floor(q), f = (frac(q) - .5) * cell; float h1 = hash(float3(id, l + 11));
			if (h1 > bits.y * .16) continue;
			float r1 = frac(h1 * 7919), r2 = frac(h1 * 3571), a1 = fog.z * (1.2 + 3 * r1) + r2 * 40; f -= (float2(r1, r2) - .5) * cell * .55;
			float2 g = float2(dot(f, float2(cos(a1), sin(a1))), dot(f, float2(-sin(a1), cos(a1)))); g.y /= .25 + .75 * abs(sin(a1 * 1.7)); float leaf_ = length(g * float2(1, 1.8)) - .055 * (.7 + .6 * r1) * (1 - .5 * abs(g.x) / .06);
			col = lerp(col, (.02 + .10 * glow + .05 * light.x * saturate(facing)).xxx * (.6 + r2), smoothstep(.012, -.004, leaf_));
		}
		if (bits.z + bits.w > .01) [loop] for (int m = 0; m < 5; ++m)
		{
			float at = 2 * pow(1.7, m); if (p.z > .01 && p.z < at) break;
			float2 q = d.xy * at + float2(dot(o, right.xyz), dot(o, up.xyz)); float y = o.y + (dw.y / max(dot(dw, front.xyz), .1)) * at, cell = .9;
			q += float2(-fog.z * .12 * (1 + 3 * bits.x), 0) + .3 * sin(fog.z * float2(.31, .43) + m * 3 + q.yx * .8); q /= cell; float2 id = floor(q), f = (frac(q) - .5) * cell; float h2 = hash(float3(id, m + 31)), r3 = frac(h2 * 6271), r4 = frac(h2 * 911);
			f -= .3 * cell * float2(sin(fog.z * (.4 + r3) + r4 * 9), cos(fog.z * (.5 + r4) + r3 * 9)); float e = dot(f, f); float2 rim2 = saturate((.5 - abs(frac(q) - .5)) * 7);
			if (h2 < bits.w * .5) col += .00001 / (e + .00002) * bits.w * light.x * .10 * phase(facing) * gaps(eye.xyz + dw * at, toSun);
			else if (h2 > 1 - bits.z * .10 && y < 3.5) col += bits.z * (.00016 / (e + .00005) + .0012 / (e + .006)) * rim2.x * rim2.y * .35 * pow(saturate(sin(fog.z * (.8 + r3) + r4 * 20)), 3);
		}
	}
	float grey = dot(col, float3(.3, .59, .11)), red = none ? 0 : saturate((c.r - max(c.g, c.b) * 5 - .1) * 20);
	col = lerp(grey.xxx, col, max(fog.w, red * .8)); if (red > 0) col = lerp(col, grey * float3(1.35, .16, .13), red * .75 * (1 - fog.w));
	col = col * (1 + col / 6) / (1 + col); col = pow(abs(col), 1 / 2.2);
	if (light.w > 0) col = lerp(col, col * col * (3 - 2 * col), .6);
	return float4(col, dot(col, float3(.3, .59, .11)));
}

// --- edges, grain
float4 lastPS(Q i) : SV_Target
{
	float2 px = 1 / look.zw; float4 m = texP.SampleLevel(wide, i.t, 0);
	float a = texP.SampleLevel(wide, i.t + px * float2(-1,-1), 0).a, b = texP.SampleLevel(wide, i.t + px * float2(1,-1), 0).a, c = texP.SampleLevel(wide, i.t + px * float2(-1,1), 0).a, d = texP.SampleLevel(wide, i.t + px * float2(1,1), 0).a;
	float lo = min(m.a, min(min(a, b), min(c, d))), hi = max(m.a, max(max(a, b), max(c, d))); float3 col = m.rgb;
	if (hi - lo > max(.03, hi * .1))
	{
		float2 dir = float2(-((a + b) - (c + d)), (a + c) - (b + d)); float r = max((a + b + c + d) * .03, 1 / 128.);
		dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + r), -8, 8) * px;
		float4 A = .5 * (texP.SampleLevel(wide, i.t + dir * (1. / 3 - .5), 0) + texP.SampleLevel(wide, i.t + dir * (2. / 3 - .5), 0));
		float4 B = A * .5 + .25 * (texP.SampleLevel(wide, i.t - dir * .5, 0) + texP.SampleLevel(wide, i.t + dir * .5, 0));
		col = B.a < lo || B.a > hi ? A.rgb : B.rgb;
	}
	float2 q = i.t * 2 - 1; col *= 1 - .32 * look.x * saturate(dot(q, q) * .6 - .15);
	col += (hash(float3(i.h.xy, frac(fog.z * 7.13) * 91)) - .5) * .035 * look.y;
	return float4(saturate(col), 1);
}

// --- a model in a window: no room around it, smooth edges
float4 dollPS(Q i) : SV_Target
{
	int2 at = int2(i.h.xy) * 2; float3 s = 0; float n = 0;
	[unroll] for (int y = 0; y < 2; ++y) [unroll] for (int x = 0; x < 2; ++x) { float on = texC.Load(int3(at + int2(x, y), 0)).z > .01; s += texP.Load(int3(at + int2(x, y), 0)).rgb * on; n += on; }
	return float4(saturate(s / max(n, 1)), n / 4);
}

// --- the last picture of the game under the menu
float4 stillPS(Q i) : SV_Target
{
	float3 s = 0; float2 px = 3 / look.zw; float n = 0;
	[unroll] for (int y = -2; y <= 2; ++y) [unroll] for (int x = -2; x <= 2; ++x) { float w = exp(-(x * x + y * y) * .22); s += w * texP.SampleLevel(wide, i.t + px * float2(x, y), 0).rgb; n += w; }
	float g = dot(s / n, float3(.3, .59, .11)); float2 q = i.t * 2 - 1;
	g = g * .42 * (1 - .35 * saturate(dot(q, q) * .6)) + (hash(float3(i.h.xy, 3)) - .5) * .02;
	return float4(g.xxx, 1);
}
)HLSL";
