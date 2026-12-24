#pragma once

static const char* const GammaScaleShader = R"(
cbuffer params : register(b0)
{
	float4 lo, hi; // size, 1 / size
	float2 jitter;
	float fresh, sharp;
};
SamplerState smp : register(s0);

Texture2D<float> depth : register(t0);
Texture2D<float4> motion : register(t1);
Texture2D<float4> colour : register(t2);
Texture2D<float4> before : register(t3);

RWTexture2D<float> outDepth : register(u0);
RWTexture2D<float> outMask : register(u1);

[numthreads(8, 8, 1)]
void prepare(uint3 id : SV_DispatchThreadID)
{
	outDepth[id.xy] = depth[id.xy];
	outMask[id.xy] = saturate(motion[id.xy].w);
}

RWTexture2D<float4> result : register(u0);

float3 pack(float3 c) { return float3(dot(c, float3(.25, .5, .25)), dot(c, float3(.5, 0, -.5)), dot(c, float3(-.25, .5, -.25))); }
float3 unpack(float3 c) { float t = c.x - c.z; return float3(t + c.y, c.x + c.z, t - c.y); }

// Catmull-Rom in five reads
float4 past(float2 uv)
{
	float2 p = uv * hi.xy, c = floor(p - .5) + .5, f = p - c;
	float2 w0 = f * (-.5 + f * (1 - .5 * f)), w1 = 1 + f * f * (-2.5 + 1.5 * f), w2 = f * (.5 + f * (2 - 1.5 * f)), w3 = f * f * (-.5 + .5 * f);
	float2 w = w1 + w2, m = (c + w2 / w) * hi.zw, a = (c - 1) * hi.zw, b = (c + 2) * hi.zw;
	float4 middle = before.SampleLevel(smp, m, 0);
	float3 sum = middle.rgb * w.x * w.y;
	sum += before.SampleLevel(smp, float2(m.x, a.y), 0).rgb * w.x * w0.y;
	sum += before.SampleLevel(smp, float2(a.x, m.y), 0).rgb * w0.x * w.y;
	sum += before.SampleLevel(smp, float2(b.x, m.y), 0).rgb * w3.x * w.y;
	sum += before.SampleLevel(smp, float2(m.x, b.y), 0).rgb * w.x * w3.y;
	float all = w.x * w.y + w.x * w0.y + w0.x * w.y + w3.x * w.y + w.x * w3.y;
	return float4(max(sum / all, 0), middle.a);
}

[numthreads(8, 8, 1)]
void grow(uint3 id : SV_DispatchThreadID)
{
	float2 uv = (id.xy + .5) * hi.zw, p = uv * lo.xy + jitter;
	int2 c = int2(floor(p)), last = int2(lo.xy) - 1;
	float ratio = hi.x * lo.z;

	float3 m1 = 0, m2 = 0, low = 1e9, high = -1e9, sharpest = 0, soft = 0;
	float weight = 0, softs = 0, near = 2;
	int2 nearest = c;
	for (int y = -1; y <= 1; ++y)
	for (int x = -1; x <= 1; ++x)
	{
		int2 t = clamp(c + int2(x, y), 0, last);
		float3 s = pack(colour[t].rgb);
		float2 d = c + int2(x, y) + .5 - p;
		float dd = dot(d, d), w = exp(-2.29 * dd * ratio * ratio), v = exp(-1.5 * dd);
		sharpest += s * w;
		weight += w;
		soft += s * v;
		softs += v;
		m1 += s;
		m2 += s * s;
		low = min(low, s);
		high = max(high, s);
		float z = depth[t];
		if (z < near)
		{
			near = z;
			nearest = t;
		}
	}
	soft /= softs;
	m1 /= 9;
	float3 spread = sqrt(max(m2 / 9 - m1 * m1, 0));

	float2 move = motion[nearest].xy, from = uv - move;
	float speed = length(move * hi.xy);
	float4 old = past(from);
	float count = any(from != saturate(from)) ? 0 : old.a * (1 - fresh);
	count *= 1 - saturate(motion.SampleLevel(smp, p * lo.zw, 0).w);

	float3 h = pack(old.rgb);
	float reach = lerp(1.6, 1.0, saturate(speed * .5));
	float3 a = max(low, m1 - spread * reach), b = min(high, m1 + spread * reach);
	float3 middle = (a + b) * .5, half_ = (b - a) * .5 + 1e-4, away = (h - middle) / half_;
	float far = max(abs(away.x), max(abs(away.y), abs(away.z)));
	float3 kept = far > 1 ? middle + (h - middle) / far : h;
	count *= far > 1 ? lerp(1, .5, saturate((far - 1) * .5)) : 1;

	float most = lerp(14, 6, saturate(speed / 12));
	float w1 = saturate(weight);
	float share = w1 / max(count + w1, 1e-3);
	float3 now = lerp(soft, sharpest / max(weight, 1e-3), saturate(weight * 2) * saturate(count));
	float3 sum = count < .01 ? soft : lerp(kept, now, max(share, .02 * w1));
	result[id.xy] = float4(saturate(unpack(sum)), min(count + max(w1, count < .01 ? .3 : 0), most));
}

[numthreads(8, 8, 1)]
void sharpen(uint3 id : SV_DispatchThreadID)
{
	int2 t = id.xy, last = int2(hi.xy) - 1;
	float3 e = saturate(colour[t].rgb);
	float3 b = saturate(colour[clamp(t + int2(0, -1), 0, last)].rgb), h = saturate(colour[clamp(t + int2(0, 1), 0, last)].rgb);
	float3 d = saturate(colour[clamp(t + int2(-1, 0), 0, last)].rgb), f = saturate(colour[clamp(t + int2(1, 0), 0, last)].rgb);
	float3 low = min(min(b, h), min(d, f)), high = max(max(b, h), max(d, f));
	float3 dark = min(low, e) / (4 * high + 1e-4), light = (1 - max(high, e)) / (4 * low - 4 - 1e-4);
	float3 l = max(-dark, light);
	float lobe = max(-.1875, min(max(l.r, max(l.g, l.b)), 0)) * sharp;
	result[id.xy] = float4(saturate((lobe * (b + d + f + h) + e) / (4 * lobe + 1)), 1);
}
)";
