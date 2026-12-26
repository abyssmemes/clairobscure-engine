#pragma once
static const char GammaRaysDraw[] = R"(
cbuffer Rays : register(b0)
{
	float4 right, up, front; // w: tangent of half the view; whole
	float4 kind; // which part, strength, turn of the sky, share of the second sky
	float4 colour, ambient;
	float4 size; // of the picture and of its half
}
Texture2D<float4> position : register(t0);
Texture2D<float4> paint : register(t1);
Texture2D<float4> moves : register(t2);
Texture2D<float4> ready : register(t3);
Texture2D<float4> mirror : register(t4);
Texture2D<float> depths : register(t5);
TextureCube<float4> sky0 : register(t0);
TextureCube<float4> sky1 : register(t1);
Texture2D<float4> skin : register(t0);
SamplerState smoothly : register(s0);
struct Pixel { float4 clip : SV_Position; float2 uv : TEXCOORD0; };
Pixel fullVS(uint v : SV_VertexID)
{
	Pixel o;
	o.uv = float2((v << 1) & 2, v & 2);
	o.clip = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
float3 normalOf(float4 g)
{
	float2 turn;
	sincos(g.x * 3.14159, turn.x, turn.y);
	float side = sqrt(saturate(1 - g.y * g.y));
	return right.xyz * (turn.y * side) + up.xyz * (turn.x * side) + front.xyz * g.y;
}
struct Packed { float depth : SV_Target0; float4 surface : SV_Target1; float4 motion : SV_Target2; };
Packed packPS(Pixel p)
{
	Packed o = (Packed)0;
	int3 at = int3(p.clip.xy, 0);
	float4 g = position.Load(at), m = moves.Load(at);
	uint bits = asuint(g.w);
	float mtl = float(((bits >> 21) & 15) + ((bits & 0x80000000) ? 16 : 0)) / 31. * 1.3333;
	o.depth = g.z < .001 ? 0 : m.b > .5 ? -g.z : g.z;
	o.surface = float4(normalOf(g), min(paint.Load(at).a, .99) + (abs(mtl - .15) < .04 ? 2 : 0));
	o.motion = float4(m.xy, 0, 0);
	return o;
}
float4 sunPS(Pixel p) : SV_Target0
{
	return float4(1, 1, lerp(1, ready.Load(int3(p.clip.xy, 0)).r, kind.y), 1);
}
// The half picture is spread by neighbours of the same surface.
void gather(Pixel p, out float4 light, out float4 shine, out float3 albedo)
{
	int3 at = int3(p.clip.xy, 0);
	float4 g = position.Load(at);
	light = shine = 0;
	albedo = 0;
	if (g.z < .001) discard;
	float3 n = normalOf(g);
	albedo = saturate(paint.Load(at).rgb); // made lighter as the pack does it: calc_albedo of pbr_brdf.h
	float more = lerp(0, 1 - 2 * dot(albedo, float3(.2126, .7152, .0722)), .45);
	albedo += more > 0 ? more * (sqrt(albedo) - albedo) : more * albedo * (1 - albedo);
	albedo = saturate(pow(albedo, 2.2) * 1.25);
	float2 f = p.uv * size.zw - .5;
	int2 low = floor(f);
	float2 part = f - low;
	float sum = 0;
	for (int i = 0; i < 4; i++)
	{
		int2 o = int2(i & 1, i >> 1), q = clamp(low + o, 0, int2(size.zw) - 1);
		float4 there = position.Load(int3(min(q * 2 + 1, int2(size.xy) - 1), 0));
		float w = (o.x ? part.x : 1 - part.x) * (o.y ? part.y : 1 - part.y) + .01;
		w *= exp(-abs(there.z - g.z) * 20 / g.z) * pow(saturate(dot(normalOf(there), n)), 8) + 1e-5;
		light += ready.Load(int3(q, 0)) * w;
		shine += mirror.Load(int3(q, 0)) * w;
		sum += w;
	}
	light /= sum, shine /= sum;
}
float4 lightPS(Pixel p) : SV_Target0
{
	float4 light, shine;
	float3 albedo;
	gather(p, light, shine, albedo);
	return float4(light.rgb * albedo * kind.y + shine.rgb * kind.z, 0);
}
float4 cornerPS(Pixel p) : SV_Target0
{
	if (kind.x > 1.5) return 0; // no light of the pack from nowhere
	float4 light, shine;
	float3 albedo;
	gather(p, light, shine, albedo);
	return float4(0, 0, 0, lerp(1, light.a, saturate(kind.y)));
}
// The sky as the pack lights surfaces with it, all directions on one square.
float4 skyPS(Pixel p) : SV_Target0
{
	float2 q = p.uv * 2 - 1;
	float3 d = float3(q.x, 1 - abs(q.x) - abs(q.y), q.y);
	if (d.y < 0) d.xz = (1 - abs(q.yx)) * float2(q.x >= 0 ? 1 : -1, q.y >= 0 ? 1 : -1);
	d = normalize(d);
	float3 a = abs(d);
	d /= max(a.x, max(a.y, a.z));
	if (d.y < .999) d.y = d.y * 2 - 1;
	float3 c = lerp(sky0.SampleLevel(smoothly, d, 2).rgb, sky1.SampleLevel(smoothly, d, 2).rgb, kind.w) * colour.rgb + ambient.rgb;
	return float4(pow(max(c, 0), 2.2), 1);
}
float4 skinPS(Pixel p) : SV_Target0
{
	uint w, h, n;
	skin.GetDimensions(0, w, h, n);
	float level = clamp(log2(max(w, h) / 64.), 0, n - 1);
	return skin.SampleLevel(smoothly, (p.uv * 64 - .5) / 63, level);
}
)";
