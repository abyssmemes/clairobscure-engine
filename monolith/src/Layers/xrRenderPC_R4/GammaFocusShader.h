#pragma once

static const char* const GammaFocusShader = R"(
cbuffer params : register(b0)
{
	float4 size; // size, 1 / size
	float4 small; // the same of the half
	float speed, power, widest, unused;
};
SamplerState smp : register(s0);

Texture2D<float4> position : register(t0);
Texture2D<float4> motion : register(t1);
Texture2D<float4> colour : register(t2);
Texture2D<float> focus : register(t3); // 1 / metres
Texture2D<float4> soft : register(t4);

static const float Near = .9, Far = 2.4; // metres: all of the blur, none of it

float inverse(int2 p) // hands and weapon do not count
{
	float z = position[p].z;
	return motion[p].z > .5 ? -1 : z < .01 ? 0 : 1 / max(z, .2);
}

// What is in the middle of the screen. In 1 / metres a close thing outweighs the distance around it.
RWTexture2D<float> outFocus : register(u0);
[numthreads(1, 1, 1)]
void look()
{
	float sum = 0, all = 0;
	for (int y = -4; y <= 4; ++y)
	for (int x = -4; x <= 4; ++x)
	{
		float2 o = float2(x, y) / 4;
		float v = inverse(int2(size.xy * .5 + o * size.y * .07));
		if (v < 0) continue;
		float w = exp(-2 * dot(o, o));
		sum += v * w;
		all += w;
	}
	float was = focus[int2(0, 0)];
	outFocus[int2(0, 0)] = all > .5 ? lerp(was, sum / all, speed) : was;
}

float closeness(float f) { return smoothstep(1 / Far, 1 / Near, f); }

// Radius of the blur in pixels of the half picture
float radius(int2 p, float f)
{
	float v = inverse(p);
	if (v < 0) return 0;
	float r = f - v; // more than nothing behind the focus
	r = r > 0 ? saturate(r / f * 1.35 - .3) : -.35 * saturate(-r / f - .5);
	return r * widest * power * closeness(f);
}

RWTexture2D<float4> result : register(u0);
[numthreads(8, 8, 1)]
void half_(uint3 id : SV_DispatchThreadID)
{
	float f = focus[int2(0, 0)];
	int2 p = id.xy * 2, last = int2(size.xy) - 1;
	float3 sum = 0;
	float all = 0, r = 0;
	for (int i = 0; i < 4; ++i)
	{
		int2 q = min(p + int2(i & 1, i >> 1), last);
		float s = radius(q, f), w = abs(s) + .001; // sharp things stay out of the soft picture
		sum += colour[q].rgb * w;
		r += s * w;
		all += w;
	}
	result[id.xy] = float4(sum / all, r / all);
}

[numthreads(8, 8, 1)]
void blur(uint3 id : SV_DispatchThreadID)
{
	float2 uv = (id.xy + .5) * small.zw;
	float4 middle = soft[id.xy];
	float reach = abs(middle.a);
	if (reach < .25) { result[id.xy] = middle; return; }
	float3 sum = middle.rgb;
	float all = 1, turn = frac(52.9829189 * frac(dot(float2(id.xy), float2(.06711056, .00583715)))) * 6.2832;
	for (int i = 0; i < 28; ++i)
	{
		float d = sqrt((i + .5) / 28), a = i * 2.39996 + turn * .12, s, c;
		sincos(a, s, c);
		float4 t = soft.SampleLevel(smp, uv + float2(c, s) * d * reach * small.zw, 0);
		float w = saturate(abs(t.a) - d * reach * .75 + .5); // what is sharp does not run over the soft
		sum += t.rgb * w;
		all += w;
	}
	result[id.xy] = float4(sum / all, middle.a);
}

[numthreads(8, 8, 1)]
void join(uint3 id : SV_DispatchThreadID)
{
	float2 uv = (id.xy + .5) * size.zw;
	float r = abs(radius(id.xy, focus[int2(0, 0)]));
	float4 sharp = colour[id.xy];
	// four reads round off the grid of the half picture
	float3 s = 0;
	float all = 0;
	for (int i = 0; i < 4; ++i)
	{
		float4 t = soft.SampleLevel(smp, uv + (float2(i & 1, i >> 1) - .5) * small.zw, 0);
		float w = saturate(abs(t.a)) + .001;
		s += t.rgb * w;
		all += w;
	}
	result[id.xy] = float4(lerp(sharp.rgb, s / all, smoothstep(.2, 1.4, r)), sharp.a);
}
)";
