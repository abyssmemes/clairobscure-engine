#pragma once
static const char GammaBounceDraw[] = R"(
#define NX 24
#define NY 10
#define NZ 24
#define CELL 1.5
cbuffer Bounce : register(b0)
{
	row_major float4x4 shadow[3]; // from the place relative to the eye
	float4 right, up, front; // w: tangent of half the view, the same, which cascade
	float4 eye; // w: strength
	float4 sunDir, sunColor; // w: frame, is there a picture of corners
	int4 corner; // the first cell of the window
}
Texture2D<float4> position : register(t0);
Texture2D<float4> colour : register(t1);
Texture3D<float4> points : register(t2); // five layers: red, green, blue, room to the plus and to the minus
Texture2D<float4> corners : register(t3);
Texture2D<float> sunMap : register(t2);
SamplerState smoothly : register(s0);

struct Pixel { float4 clip : SV_Position; float2 uv : TEXCOORD0; };
Pixel fullVS(uint v : SV_VertexID)
{
	Pixel o;
	o.uv = float2((v << 1) & 2, v & 2);
	o.clip = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
float3 linear3(float3 c) { return pow(saturate(c), 2.2); }

struct Surface { float3 at, normal, albedo; float z, mtl; }; // at is relative to the eye
Surface surface(Pixel p)
{
	Surface s = (Surface)0;
	float4 g = position.Load(int3(p.clip.xy, 0));
	s.z = g.z;
	if (g.z < .001) return s;
	uint bits = asuint(g.w);
	s.mtl = float(((bits >> 21) & 15) + ((bits & 0x80000000) ? 16 : 0)) / 31. * 1.3333;
	float2 n = p.uv * float2(2, -2) + float2(-1, 1);
	s.at = (front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w)) * g.z;
	float2 turn;
	sincos(g.x * 3.14159, turn.x, turn.y);
	float side = sqrt(saturate(1 - g.y * g.y));
	s.normal = right.xyz * (turn.y * side) + up.xyz * (turn.x * side) + front.xyz * g.y;
	s.albedo = linear3(colour.Load(int3(p.clip.xy, 0)).rgb);
	return s;
}

float4 bouncePS(Pixel p) : SV_Target0
{
	Surface s = surface(p);
	if (s.z < .001) discard;
	bool plant = abs(s.mtl - .15) < .04;
	float3 n = plant ? float3(0, 1, 0) : s.normal;
	float3 world = s.at + eye.xyz + n * .25;
	float3 inside = world / CELL - corner.xyz - .5; // in cells, from the middle of the first
	float3 size = float3(NX, NY, NZ);
	float3 rim = min(inside, size - 1 - inside);
	float edge = saturate(min(rim.x, min(rim.y * 1.5, rim.z)) * .4);
	if (edge <= 0) discard;
	int3 low = floor(inside);
	float3 part = inside - low;
	float3 sum = 0;
	float total = 0;
	[loop] for (int i = 0; i < 8; i++)
	{
		int3 o = int3(i & 1, (i >> 1) & 1, i >> 2);
		int3 cell = corner.xyz + low + o;
		int3 slot = ((cell % int3(NX, NY, NZ)) + int3(NX, NY, NZ)) % int3(NX, NY, NZ);
		float4 plus = points.Load(int4(slot + int3(0, 0, NZ * 3), 0));
		if (plus.w < .5) continue;
		float4 minus = points.Load(int4(slot + int3(0, 0, NZ * 4), 0));
		float3 d = world - (cell + .5) * CELL;
		float r = length(d);
		float3 to = d / max(r, .01), share = to * to;
		float room = dot(share, to > 0 ? plus.xyz : minus.xyz);
		float facing = dot(-to, n) * .5 + .5;
		float3 near = lerp(1 - part, part, o);
		float w = near.x * near.y * near.z * (facing * facing + .05) * (saturate((room * 1.1 + .1 - r) / .3) + .0001);
		float4 q = float4(n * 2, 1);
		float3 e = float3(dot(points.Load(int4(slot, 0)), q), dot(points.Load(int4(slot + int3(0, 0, NZ), 0)), q), dot(points.Load(int4(slot + int3(0, 0, NZ * 2), 0)), q));
		sum += max(e, 0) * w;
		total += w;
	}
	if (total < 1e-6) discard;
	float corner1 = sunColor.w > .5 ? corners.SampleLevel(smoothly, p.uv, 0).w : 1;
	return float4(sum / total * s.albedo * sunColor.rgb * (eye.w * edge * corner1), 0);
}

bool inside(float4x4 m, float3 at, out float3 q)
{
	q = 0;
	float4 t = mul(float4(at, 1), m);
	q = t.xyz / t.w;
	return all(abs(q.xy) < .97) && q.z < 1;
}
float4 leavesPS(Pixel p) : SV_Target0
{
	Surface s = surface(p);
	if (s.z < .001 || abs(s.mtl - .15) > .04) discard;
	int k = int(front.w);
	float3 q = 0;
	float3 finer;
	if (k > 0 && inside(shadow[0], s.at, finer)) discard; // a finer map has already spoken
	if (k > 1 && inside(shadow[1], s.at, finer)) discard;
	float4x4 map = k == 0 ? shadow[0] : k == 1 ? shadow[1] : shadow[2];
	if (!inside(map, s.at, q)) discard;
	// How many metres before this leaf the sun has met the crown.
	float metre = length(float3(map._13, map._23, map._33));
	float a = frac(52.9829 * frac(dot(floor(p.clip.xy) + sunDir.w * 5.588, float2(.06711, .00584)))) * 6.2832;
	float2 step = float2(cos(a), sin(a)) * .25 * length(float3(map._11, map._21, map._31));
	float light = 0;
	for (int j = 0; j < 4; j++)
	{
		float2 o = j == 0 ? step : j == 1 ? -step : j == 2 ? float2(step.y, -step.x) * .5 : float2(-step.y, step.x) * .5;
		float thick = (q.z - sunMap.SampleLevel(smoothly, (q.xy + o) * float2(.5, -.5) + .5, 0)) / metre;
		light += exp(-max(thick, 0) * .9) * smoothstep(.02, .2, thick) * .25; // in full sun the pack lights them itself
	}
	float behind = saturate(dot(normalize(s.at), sunDir.xyz)); // 1 looking at the sun
	float3 leaf = s.albedo * float3(1.15, 1.6, .6); // light comes out of a leaf greener than it was
	return float4(leaf * sunColor.rgb * (light * eye.w * (.12 + .9 * behind * behind * behind)), 0);
}
)";
