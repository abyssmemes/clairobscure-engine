#pragma once
// Goes before main of the pack's ssfx_water.ps and ssfx_water_ssr.ps
static const char GammaWaterLines[] = R"(
Texture2D<float2> gammaTrail : register(t40);
Buffer<float4> gammaWater : register(t41);
Texture2D<float4> gammaDome : register(t42);
Texture2D<float> gammaShade : register(t43);
Texture2D<float4> gammaMirror : register(t44);

// What rays have met, over the sky
float3 gammaReal(float3 sky, float2 at)
{
	if (gammaWater[1].z <= 0) return sky;
	float4 c = gammaMirror.SampleLevel(smp_nofilter, at, 0);
	return lerp(sky, c.rgb, c.a);
}
// Slopes of the rings left by those who walk in the water
float2 gammaRings(float3 at)
{
	float4 place = gammaWater[0]; // middle, one over the size, strength
	if (place.w <= 0) return 0;
	float edge = max(abs(at.x - place.x), abs(at.z - place.y)) * place.z;
	if (edge > .49) return 0;
	float2 uv = at.xz * place.z;
	const float s = 1 / 512.;
	float2 slope = float2(gammaTrail.SampleLevel(smp_base, uv + float2(s, 0), 0).x - gammaTrail.SampleLevel(smp_base, uv - float2(s, 0), 0).x,
		gammaTrail.SampleLevel(smp_base, uv + float2(0, s), 0).x - gammaTrail.SampleLevel(smp_base, uv - float2(0, s), 0).x);
	return clamp(slope * place.w, -.6, .6) * saturate((.49 - edge) * 12);
}
// The clouds of the engine over the painted sky of the pack
float3 gammaSky(float3 sky, float3 ray)
{
	if (gammaWater[8].w <= 0) return sky;
	ray.y = max(abs(ray.y), .02);
	ray = normalize(ray);
	float4 c = gammaDome.SampleLevel(smp_linear, ray.xz / (1 + ray.y) * .5 + .5, 0);
	float part = c.z * exp(-c.w * 1000 / gammaWater[9].z) * smoothstep(.012, .09, ray.y) * gammaWater[8].w;
	float3 light = (gammaWater[7].rgb * c.x + gammaWater[8].rgb * c.y) / max(c.z, .01) * gammaWater[5].w;
	return lerp(sky, pow(saturate(light / (light + 1) * 1.0893), 1 / 2.2), part);
}
)";

static const char GammaWaterGlint[] = R"(
// The low sun and the moon light only those waves that are tilted the right way. Far away they are smaller than
// a pixel, so there the share of such waves is taken instead of the waves themselves.
float3 gammaGlint(float3 at, float3 view, float3 normal, float far)
{
	float4 sun = gammaWater[2]; // towards it, strength
	if (sun.w <= 0) return 0;
	float3 h = normalize(sun.xyz - view);
	float2 need = h.xz / max(h.y, .05);
	float wind = gammaWater[1].x;
	float cover = far * .0009 / max(-view.y, .04); // metres of water in a pixel
	float2 a = s_nmap.Sample(smp_base, at.xz * .23 + timers.x * float2(.021, .013)).xy + s_nmap.Sample(smp_base, at.xz * .31 - timers.x * float2(.017, .024)).xy - 1;
	float2 b = s_nmap.Sample(smp_base, at.xz * 1.1 + timers.x * float2(-.05, .06)).xy + s_nmap.Sample(smp_base, at.xz * 1.37 + timers.x * float2(.07, -.03)).xy - 1;
	float2 have = -(normal.xz / max(normal.y, .3)) * .25 + (a * .42 + b * .5) * (.55 + wind);
	float rough = lerp(.0009, .009 + .02 * wind, saturate(cover * 7));
	float2 off = need + have;
	float share = exp(-dot(off, off) / (2 * rough)) / (6.2832 * rough * h.y * h.y * h.y * h.y);
	float fresnel = .02 + .98 * pow(1 - saturate(dot(-view, h)), 5);
	float light = share * fresnel / (4 * max(-view.y, .08)) * sun.w;
	if (gammaWater[9].w > 0)
	{
		float2 hit = at.xz + sun.xz * (max(gammaWater[9].x - at.y, 0) / max(sun.y, .06)) - gammaWater[10].xy;
		light *= lerp(1, gammaShade.SampleLevel(smp_base, hit * gammaWater[10].z, 0), saturate(gammaWater[9].w * 1.3));
	}
	return gammaWater[3].rgb * (1 - exp(-light));
}
)";

static const char GammaWaterRings[] = R"(
cbuffer Rings : register(b0)
{
	int4 now;  // first cell of the window, count of sources
	int4 then; // the same a step before
	float4 sources[32]; // cell x and z, radius in cells, push
}
RWTexture2D<float2> next : register(u0); // height, height a step before
Texture2D<float2> last : register(t0);
#define SIDE 512
float2 at(int2 cell)
{
	if (any(cell < then.xy) || any(cell >= then.xy + SIDE)) return 0;
	return last[uint2(cell) % SIDE];
}
[numthreads(8, 8, 1)]
void ringCS(uint3 id : SV_DispatchThreadID)
{
	// Every texel keeps the same place in the world while the window moves with the player.
	int2 cell = now.xy + int2((id.xy - uint2(now.xy)) % SIDE);
	float2 me = at(cell);
	float round = (at(cell + int2(1, 0)).x + at(cell - int2(1, 0)).x + at(cell + int2(0, 1)).x + at(cell - int2(0, 1)).x) * .2
		+ (at(cell + int2(1, 1)).x + at(cell - int2(1, 1)).x + at(cell + int2(1, -1)).x + at(cell - int2(1, -1)).x) * .05;
	float height = 2 * me.x - me.y + (round - me.x) * .55;
	height = lerp(height, round, .012) * .988;
	int2 edge = min(cell - now.xy, now.xy + SIDE - 1 - cell);
	height *= saturate(min(edge.x, edge.y) / 24. + .2);
	for (int i = 0; i < now.z; ++i)
	{
		float2 d = (cell - sources[i].xy) / sources[i].z;
		float r = dot(d, d);
		if (r < 6) height += sources[i].w * (1 - r) * exp(-r); // what is pushed down here comes up around
	}
	next[id.xy] = abs(height) < 1e-5 ? float2(0, me.x) : float2(clamp(height, -1, 1), me.x);
}
)";

// The pack wets the world only while it rains. This keeps it dark and shiny afterwards, it dries in patches.
static const char GammaWetDraw[] = R"(
cbuffer Wet : register(b0) { float4 right, up, front, eye; } // w: tangents of half the view, nothing, wetness
Texture2D<float4> position : register(t0);
Texture2D<float4> colour : register(t1);
struct Pixel { float4 clip : SV_Position; float2 uv : TEXCOORD0; };
Pixel fullVS(uint v : SV_VertexID)
{
	Pixel o;
	o.uv = float2((v << 1) & 2, v & 2);
	o.clip = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
float hash(float2 p) { p = frac(p * float2(.1031, .1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }
float patches(float2 p)
{
	float2 i = floor(p), f = p - i;
	f = f * f * (3 - 2 * f);
	return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x), lerp(hash(i + float2(0, 1)), hash(i + 1), f.x), f.y);
}
float4 wetPS(Pixel p) : SV_Target0
{
	float4 g = position.Load(int3(p.clip.xy, 0));
	if (g.z < .001) discard;
	uint bits = asuint(g.w);
	float hemi = float((bits >> 13) & 255) / 254.8;
	float mtl = float(((bits >> 21) & 15) + ((bits & 0x80000000) ? 16 : 0)) / 31. * 1.3333;
	float cover = smoothstep(.1, .32, hemi); // how much sky is seen from here
	float2 n = p.uv * float2(2, -2) + float2(-1, 1);
	float3 ray = front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w);
	float3 at = eye.xyz + ray * g.z;
	cover *= smoothstep(1, 1.35, length(ray) * g.z); // the gun has its own drops
	if (cover <= 0) discard;
	float2 turn;
	sincos(g.x * 3.14159, turn.x, turn.y);
	float side = sqrt(saturate(1 - g.y * g.y));
	float high = right.y * turn.y * side + up.y * turn.x * side + front.y * g.y;
	float gloss = colour.Load(int3(p.clip.xy, 0)).w;
	bool plant = abs(mtl - .15) < .04, land = abs(mtl - .95) < .04;
	float dry = patches(at.xz * .35) * .5 + patches(at.xz * 1.3 + 7) * .3 + patches((at.xz + at.y) * 4.1) * .2;
	float top = saturate(high * 1.5 + .2);
	float wet = saturate(eye.w * 1.8 - dry * .8 - (1 - top) * .35) * cover * lerp(.5, 1, top);
	float dark = plant ? .82 : land ? .5 : lerp(.5, .88, saturate(gloss * 2.5));
	return float4(lerp(1, dark, wet).xxx, wet * top * (plant ? .16 : land ? .24 : .3));
}
)";
