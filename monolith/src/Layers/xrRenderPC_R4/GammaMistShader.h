#pragma once
static const char GammaMistCommon[] = R"(
#define SIZE uint3(160, 90, 64)
#define NEAR .6
#define FAR 180.
cbuffer Mist : register(b0)
{
	row_major float4x4 shadow; // from the place relative to the eye
	float4 right, up, front; // w of the first two: tangent of half the view
	float4 right0, up0, front0; // the frame before
	float4 eye; // world, time
	float4 moved; // the eye since the frame before, w: trust in the history
	float4 low; // mist by the ground: density, height, noise, water boost
	float4 haze; // thin air: density, height, density indoors, exposure
	float4 sunDir, sunColor; // w: strength of the sun, of the light around
	float4 skyColor; // w: how many lamps
	float4 wind, landGrid, coverGrid; // coverGrid: xy corner, z height of its zero, w is it there
	float4 jitter;
	float4 glow; // own light of the mist by the ground
	float4 smoke; // corner of its window in the world, w: is there any
	float4 clouds; // drift, height of their base, strength of the shadow
	int4 cascade;
	float4 lampPos[16], lampDir[16], lampColor[16];
}
SamplerState smoothly : register(s0);
SamplerState repeat : register(s1);

float depthOf(float w) { return NEAR * pow(FAR / NEAR, w); }
float sliceOf(float z) { return log(max(z, NEAR) / NEAR) / log(FAR / NEAR); }
float3 place(float3 uvw)
{
	float2 n = uvw.xy * float2(2, -2) + float2(-1, 1);
	return (front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w)) * depthOf(uvw.z);
}
)";

static const char GammaMistCells[] = R"(
Texture2D<float> sunMap : register(t0);
Texture2D<float4> coverA : register(t1);
Texture2D<float4> coverB : register(t2);
Texture2D<float4> land : register(t3); // ground, water
Texture3D<float> noise : register(t4);
Texture3D<float4> history : register(t5);
Texture3D<float> sunSeen : register(t6);
Texture3D<float4> lit : register(t7);
Texture2D<float> cloudShade : register(t9);
Texture3D<float2> smokes : register(t8); // smoke, share of air in the cell
SamplerComparisonState compare : register(s2);
RWTexture3D<float> seen : register(u0);
RWTexture3D<float4> result : register(u1);

float hash(float3 p) { p = frac(p * float3(.1031, .1030, .0973)); p += dot(p, p.yxz + 33.33); return frac((p.x + p.y) * p.z); }

// Is the sun seen from the cell. The nearest cascade speaks first.
[numthreads(8, 8, 8)]
void sunCS(uint3 id : SV_DispatchThreadID)
{
	if (id.y >= SIZE.y) return;
	if (cascade.x > 0 && seen[id] >= 0) return;
	float sum = 0, count = 0;
	float r = hash(id + jitter.w * 7.3);
	for (int i = 0; i < 4; i++)
	{
		float3 o = frac(float3(r + i * .5, r * 7.1 + (i >> 1) * .5, r * 3.7 + i * .25) + jitter.xyz);
		float4 q = mul(float4(place((id + o) / SIZE), 1), shadow);
		q.xyz /= q.w;
		if (any(abs(q.xy) > .97) || q.z > 1) continue;
		sum += sunMap.SampleCmpLevelZero(compare, q.xy * float2(.5, -.5) + .5, q.z - .0006);
		count++;
	}
	seen[id] = count > 2 ? sum / count : -1;
}

float lobe(float c, float g) { float t = (1 - g) * (1 - g) / (1 + g * g - 2 * g * c); return t * sqrt(t); } // 1 towards the light

float3 lamps(float3 p, float3 ray)
{
	float3 sum = 0;
	for (int i = 0; i < int(skyColor.w); i++)
	{
		float3 d = p - lampPos[i].xyz;
		float r = length(d);
		if (r > lampPos[i].w) continue;
		float fall = 1 - r / lampPos[i].w;
		float3 to = d / max(r, .01);
		float cone = lampDir[i].w < -1 ? 1 : smoothstep(lampDir[i].w, lerp(lampDir[i].w, 1, .5), dot(to, lampDir[i].xyz));
		sum += lampColor[i].rgb * (fall * fall * cone / (1 + r * r * .06) * (.35 + .65 * lobe(dot(to, -ray), .5)));
	}
	return sum;
}

[numthreads(8, 8, 8)]
void lightCS(uint3 id : SV_DispatchThreadID)
{
	if (id.y >= SIZE.y) return;
	float shift = hash(float3(id.xy, 3) + jitter.w * 5.1);
	float3 uvw = (id + float3(jitter.xy, frac(jitter.z + shift))) / SIZE;
	float3 p = place(uvw), ray = normalize(p), world = p + eye.xyz;

	float2 g = (world.xz - landGrid.xy) / (landGrid.z * 64);
	float4 l = land.SampleLevel(smoothly, saturate(g), 0);
	float over = world.y - l.x;
	// Under the sky or under a roof.
	float open = 1;
	float2 c = (world.xz - coverGrid.xy) / 64;
	float2 rim = abs(c - .5) * 2;
	float here = coverGrid.w * (1 - smoothstep(.8, .97, max(rim.x, rim.y)));
	if (here > 0)
	{
		int3 cell = int3(clamp(int2(c * 32), 0, 31), 0);
		float roof = coverA.Load(cell).y;
		open = lerp(1, world.y - coverGrid.z > roof ? 1 : coverB.SampleLevel(smoothly, c, 0).x, here);
	}
	float3 flow = float3(wind.x, 0, wind.y) * eye.w;
	float n = noise.SampleLevel(repeat, (world - flow) * float3(.021, .05, .021), 0) * .65 +
		noise.SampleLevel(repeat, (world - flow * 1.6) * float3(.067, .12, .067) + .37, 0) * .35;
	n = lerp(1, saturate((n - .28) * 2.3) * 2, low.z);
	float ground = low.x * (1 + low.w * l.y) * exp(-max(over, 0) / low.y) * n;
	float thin = haze.x * exp(-max(over, 0) / haze.y);
	float density = lerp(haze.z, ground + thin, open);
	float smoked = 0;
	float3 in3 = (world - smoke.xyz) / float3(32, 16, 32);
	if (smoke.w > 0 && all(abs(in3 - .5) < .5))
	{
		float2 s = smokes.SampleLevel(repeat, frac(world / float3(32, 16, 32)), 0);
		float3 edge = abs(in3 - .5) * 2;
		float curl = noise.SampleLevel(repeat, world * .11 + float3(0, -eye.w * .012, eye.w * .006), 0) * .6 +
			noise.SampleLevel(repeat, world * .31 + float3(eye.w * .01, -eye.w * .03, 0), 0) * .4;
		smoked = s.x / max(s.y, .15) * saturate((1 - max(edge.x, max(edge.y, edge.z))) * 6) * (.35 + 1.3 * curl);
	}

	float sun = sunSeen[id];
	if (sun < 0)
	{
		// Past the shadows of the sun: half a guess, half what is seen at their edge.
		sun = sunSeen[uint3(id.xy, uint(sliceOf(110) * SIZE.z))];
		sun = sun < 0 ? .7 : lerp(sun, .7, .5);
	}
	if (clouds.w > 0)
	{
		float2 at = world.xz - sunDir.xz * (max(clouds.z - world.y, 0) / max(-sunDir.y, .06)) - clouds.xy;
		sun *= lerp(1, cloudShade.SampleLevel(repeat, at / 16384, 0), clouds.w);
	}
	float towards = dot(ray, -sunDir.xyz);
	float3 light = skyColor.rgb * (sunColor.w * lerp(.12, 1, open));
	light += sunColor.rgb * (sun * sunDir.w * (.05 + .2 * lobe(towards, .4) + .75 * lobe(towards, .78)));
	light += lamps(p, ray);
	light += glow.rgb * (ground * open / max(density, 1e-6));
	float4 now = float4(light * (density + smoked * .8), density + smoked);

	// The same place a frame ago.
	float3 q = place((id + .5) / SIZE) + moved.xyz;
	float z = dot(q, front0.xyz);
	float3 old = float3(float2(dot(q, right0.xyz) / (right0.w * z), -dot(q, up0.xyz) / (up0.w * z)) * .5 + .5, sliceOf(z));
	float keep = moved.w * (z > NEAR && all(abs(old - .5) < .5));
	result[id] = lerp(now, history.SampleLevel(smoothly, old, 0), keep);
}

[numthreads(8, 8, 1)]
void sumCS(uint3 id : SV_DispatchThreadID)
{
	if (id.y >= SIZE.y) return;
	float3 n = place(float3((id.xy + .5) / SIZE.xy, 0)) / NEAR;
	float slope = length(n), from = 0, through = 1;
	float3 sum = 0;
	for (uint i = 0; i < SIZE.z; i++)
	{
		float to = depthOf((i + 1.) / SIZE.z);
		float4 s = lit[uint3(id.xy, i)];
		float t = exp(-s.a * (to - from) * slope);
		sum += through * (1 - t) * s.rgb / max(s.a, 1e-6);
		through *= t;
		from = to;
		result[uint3(id.xy, i)] = float4(sum, through);
	}
}
)";

static const char GammaMistDraw[] = R"(
Texture3D<float4> air : register(t0);
Texture2D<float4> position : register(t1);
struct Pixel { float4 clip : SV_Position; float2 uv : TEXCOORD0; };
Pixel mistVS(uint v : SV_VertexID)
{
	Pixel o;
	o.uv = float2((v << 1) & 2, v & 2);
	o.clip = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
float4 mistPS(Pixel p) : SV_Target0
{
	float z = position.Load(int3(p.clip.xy, 0)).z;
	float w = z < .001 ? 1 : sliceOf(z);
	float r = frac(52.9829189 * frac(dot(p.clip.xy + jitter.w * 5.588, float2(.06711056, .00583715))));
	float2 spread = (float2(r, frac(r * 7.77)) - .5) / SIZE.xy;
	// A cell holds the sum up to its far side.
	float4 a = air.SampleLevel(smoothly, float3(p.uv + spread * .8, w - .5 / SIZE.z), 0);
	a = lerp(float4(0, 0, 0, 1), a, saturate(z < .001 ? 1 : (z - NEAR) / 1.2));
	float part = 1 - a.a;
	if (part < .0005) discard;
	float3 c = a.rgb / part * haze.w;
	// The tone curve of GAMMA, so that the mist meets its far haze.
	c = pow(saturate(c / (c + 1) * 1.0893), 1 / 2.2);
	return float4(c * part + (r - .5) / 255, a.a);
}
)";
