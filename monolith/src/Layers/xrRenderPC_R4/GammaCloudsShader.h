#pragma once
static const char GammaCloudsCommon[] = R"(
#define PERIOD 16384.
#define DOME 2048
#define SHADE 512
cbuffer Clouds : register(b0)
{
	float4 right, up, front; // w of the first two: tangent of half the view
	float4 eye; // world, exposure
	float4 sun; // towards it, cover
	float4 sunColor; // density
	float4 skyColor; // opacity
	float4 layer; // base, thickness, far, strength of the shadow
	float4 drift; // xy, one over the period, turn
}
SamplerState smoothly : register(s0);
SamplerState repeat : register(s1);
)";

static const char GammaCloudsCells[] = R"(
RWTexture3D<float4> noiseOut : register(u0);
RWTexture2D<float4> domeOut : register(u1);
RWTexture2D<float> shadeOut : register(u2);
Texture3D<float4> shapes : register(t0);
Texture3D<float4> details : register(t1);

float3 hash3(int3 p, int n)
{
	uint3 q = uint3((p % n + n) % n) * uint3(1597334673u, 3812015801u, 2798796415u);
	uint h = q.x ^ q.y ^ q.z;
	uint3 r = h * uint3(1597334673u, 3812015801u, 2798796415u);
	r ^= r >> 15; r *= 2246822519u; r ^= r >> 13;
	return float3(r) / 4294967295.;
}
float worley(float3 p, int n)
{
	p *= n;
	int3 cell = int3(floor(p));
	float3 f = p - cell;
	float d = 1;
	for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++)
	{
		float3 o = float3(x, y, z) + hash3(cell + int3(x, y, z), n) - f;
		d = min(d, dot(o, o));
	}
	return 1 - sqrt(d);
}
float perlin(float3 p, int n)
{
	p *= n;
	int3 cell = int3(floor(p));
	float3 f = p - cell, t = f * f * f * (f * (f * 6 - 15) + 10);
	float v[8];
	for (int i = 0; i < 8; i++)
	{
		int3 o = int3(i & 1, (i >> 1) & 1, i >> 2);
		v[i] = dot(hash3(cell + o, n) * 2 - 1, f - o);
	}
	return lerp(lerp(lerp(v[0], v[1], t.x), lerp(v[2], v[3], t.x), t.y), lerp(lerp(v[4], v[5], t.x), lerp(v[6], v[7], t.x), t.y), t.z);
}
float perlins(float3 p, int n)
{
	return saturate(.5 + (perlin(p, n) + .5 * perlin(p, n * 2) + .25 * perlin(p, n * 4) + .125 * perlin(p, n * 8)) * .85);
}
float remap(float v, float a, float b) { return (v - a) / (b - a); }

[numthreads(4, 4, 4)]
void shapeCS(uint3 id : SV_DispatchThreadID)
{
	float3 p = (id + .5) / 128;
	float w = worley(p, 4) * .625 + worley(p, 8) * .25 + worley(p, 16) * .125;
	noiseOut[id] = float4(saturate(remap(perlins(p, 4), w - 1, 1)), perlins(p + .31, 3), w, 1);
}
[numthreads(4, 4, 4)]
void detailCS(uint3 id : SV_DispatchThreadID)
{
	float3 p = (id + .5) / 32;
	noiseOut[id] = worley(p, 2) * .625 + worley(p, 4) * .25 + worley(p, 8) * .125;
}

// The place moves with the wind, h: 0 at the base, 1 at the top. Everything repeats after PERIOD.
float mass(float3 p, float h, bool fine)
{
	if (h <= 0 || h >= 1) return 0;
	float2 far = shapes.SampleLevel(repeat, float3(p.x, 0, p.z).xzy / PERIOD, 0).yz;
	// Clear gaps and full banks lie side by side, high tops stand where the bank is thick.
	float cover = saturate(sun.w + (far.x - .5) * 1.7);
	float top = lerp(.35, 1, saturate(cover * 1.3 - .1));
	float slope = smoothstep(0, .1, h) * smoothstep(top, top * .35, h);
	float shape = shapes.SampleLevel(repeat, p / (PERIOD / 6), 0).x;
	float d = saturate(remap(shape * slope, 1 - cover, 1)) * cover;
	if (d <= 0 || !fine) return d;
	float grain = details.SampleLevel(repeat, p / (PERIOD / 28), 0).x * .6 + details.SampleLevel(repeat, p / (PERIOD / 96), 0).x * .4;
	grain = lerp(grain, 1 - grain, saturate(h * 5)); // wisps below, curls above
	return saturate(remap(d, grain * .55 * (1 - d * .5), 1)) * 1.5;
}
float lobe(float c, float g) { float t = 1 + g * g - 2 * g * c; return (1 - g * g) / (12.566 * t * sqrt(t)); }

float reach(float y, float height)
{
	const float R = 6371000;
	return sqrt(R * R * y * y + height * (2 * R + height)) - R * y;
}

float4 trace(float3 ray)
{
	float from = reach(ray.y, max(layer.x - eye.y, 1)), to = reach(ray.y, max(layer.x + layer.y - eye.y, 2));
	if (from > layer.z * 3) return 0;
	to = min(to, from + 9000);
	int steps = int(lerp(88, 44, saturate(ray.y * 1.6)));
	float size = (to - from) / steps, thick = .045 * sunColor.w;
	float c = dot(ray, sun.xyz), through = 1, direct = 0, ambient = 0, away = 0;
	// Light that was scattered once, twice and many times.
	float3 phase = float3(lerp(lobe(c, .75), lobe(c, -.2), .4), lerp(lobe(c, .38), lobe(c, -.1), .4), lobe(c, .15)) * 12.566;
	float start = frac(52.9829189 * frac(dot(ray.xz * 4099, float2(.06711056, .00583715))));
	for (int i = 0; i < steps && through > .015; i++)
	{
		float t = from + (i + start) * size;
		float3 p = ray * t;
		float h = (p.y + dot(p.xz, p.xz) / 12742000 + eye.y - layer.x) / layer.y;
		p.xz += eye.xz - drift.xy;
		p.y = h * layer.y;
		float d = mass(p, h, true);
		if (d <= .001) continue;
		float depth = 0, step = 35, at = 0;
		for (int k = 0; k < 5; k++)
		{
			float3 q = p + sun.xyz * (at + step * .5);
			depth += mass(q, q.y / layer.y, k < 2) * step;
			at += step;
			step *= 1.9;
		}
		depth *= thick;
		// The light of the sky comes from above, so the belly of a thick bank is dark and a thin one lets it through.
		float roof = mass(p + float3(0, layer.y * (1 - h) * .4, 0), h + (1 - h) * .4, false);
		float lit = exp(-depth) * phase.x + .5 * exp(-depth * .4) * phase.y + .28 * exp(-depth * .13) * phase.z;
		lit *= lerp(1, 1 - exp(-d * 9), .55 * saturate(.5 - c * .5)); // dark edges with the sun behind the back
		float clear = exp(-d * thick * size), share = through * (1 - clear);
		direct += share * lit;
		ambient += share * (.45 + .55 * exp(-roof * (1 - h) * layer.y * thick * .12)) * lerp(.75, 1.15, h);
		away += share * t;
		through *= clear;
	}
	float part = 1 - through;
	if (part < .004) return 0;
	part = saturate(part * 1.016);
	return float4(direct, ambient, part, away / max(1 - through, .001) / 1000);
}

// The upper half of the world in one picture, a sixteenth of it every frame.
[numthreads(8, 8, 1)]
void domeCS(uint3 id : SV_DispatchThreadID)
{
	uint turn = uint(drift.w);
	uint2 at = id.xy * 4 + uint2(turn & 3, turn >> 2);
	float2 disk = (at + .5) / (DOME / 2) - 1;
	float r = dot(disk, disk);
	float3 ray = float3(2 * disk.x, 1 - r, 2 * disk.y) / (1 + r);
	domeOut[at] = ray.y < .012 ? 0 : trace(ray);
}

// How much of the sun reaches the base of the layer. It lies in the wind too, so it only follows the sun and the weather.
[numthreads(8, 8, 1)]
void shadeCS(uint3 id : SV_DispatchThreadID)
{
	uint turn = uint(drift.w);
	uint2 at = id.xy * 4 + uint2(turn & 3, turn >> 2);
	float3 p = float3(at.x + .5, 0, at.y + .5) * (PERIOD / SHADE), dir = sun.xyz / max(sun.y, .18);
	p.y = 0;
	float depth = 0;
	for (int i = 0; i < 20; i++)
	{
		float h = (i + .5) / 20;
		float3 q = p + dir * (h * layer.y);
		q.y = h * layer.y;
		depth += mass(q, h, false);
	}
	shadeOut[at] = exp(-depth * layer.y / 20 * .012 * sunColor.w * length(dir));
}
)";

static const char GammaCloudsDraw[] = R"(
Texture2D<float4> dome : register(t0);
Texture2D<float> shade : register(t1);
Texture2D<float4> position : register(t2);
struct Pixel { float4 clip : SV_Position; float2 uv : TEXCOORD0; };
Pixel fullVS(uint v : SV_VertexID)
{
	Pixel o;
	o.uv = float2((v << 1) & 2, v & 2);
	o.clip = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
float3 rayOf(float2 uv)
{
	float2 n = uv * float2(2, -2) + float2(-1, 1);
	return front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w);
}
struct Both { float4 low : SV_Target0, high : SV_Target1; };
Both skyPS(Pixel p)
{
	float3 ray = normalize(rayOf(p.uv));
	if (ray.y < .012) discard;
	float4 c = dome.SampleLevel(smoothly, ray.xz / (1 + ray.y) * .5 + .5, 0);
	float haze = exp(-c.w * 1000 / layer.z) * smoothstep(.012, .09, ray.y);
	float part = c.z * haze * skyColor.w;
	if (part < .002) discard;
	float3 light = (sunColor.rgb * c.x + skyColor.rgb * c.y) / max(c.z, .01) * eye.w;
	light = pow(saturate(light / (light + 1) * 1.0893), 1 / 2.2);
	Both o;
	o.low = float4(light * part, part);
	o.high = float4(light * part / 9, part);
	return o;
}
float4 darkPS(Pixel p) : SV_Target0
{
	float z = position.Load(int3(p.clip.xy, 0)).z;
	if (z < .001) discard;
	float3 at = eye.xyz + rayOf(p.uv) * z;
	float2 hit = at.xz + sun.xz * (max(layer.x - at.y, 0) / max(sun.y, .06)) - drift.xy;
	return lerp(1, shade.SampleLevel(repeat, hit * drift.z, 0), layer.w);
}
)";
