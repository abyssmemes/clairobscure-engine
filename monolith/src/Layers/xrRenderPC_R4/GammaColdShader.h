#pragma once
static const char GammaFrostDraw[] = R"(
cbuffer Frost : register(b0)
{
	float4 right, up, front, eye; // w: tangents of half the view, slush, hoarfrost
	float4 grid; // corner of the map of the sun, 1 / its width, how many bodies
	float4 size; // of a pixel a metre away, strength of the glints, how many pixels
	float4 bodies[32]; // place, radius + 100 * height in centimetres
}
Texture2D<float4> position : register(t0);
Texture2D<float2> sunny : register(t1); // where the morning sun has been
Texture2D<float4> colour : register(t2);
Texture2D<float4> sun : register(t3); // light that has come
SamplerState smooth : register(s0);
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
float light(float3 c) { return dot(c, float3(.3, .59, .11)); }
float4 frostPS(Pixel p) : SV_Target0
{
	float4 g = position.Load(int3(p.clip.xy, 0));
	if (g.z < .001) discard;
	uint bits = asuint(g.w);
	float hemi = float((bits >> 13) & 255) / 254.8;
	float mtl = float(((bits >> 21) & 15) + ((bits & 0x80000000) ? 16 : 0)) / 31. * 1.3333;
	float cover = smoothstep(.1, .17, hemi);
	float2 n = p.uv * float2(2, -2) + float2(-1, 1);
	float3 ray = front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w);
	float3 at = eye.xyz + ray * g.z;
	float far = length(ray) * g.z;
	cover *= smoothstep(1, 1.35, far);
	if (cover <= 0) discard;
	float2 turn;
	sincos(g.x * 3.14159, turn.x, turn.y);
	float side = sqrt(saturate(1 - g.y * g.y));
	float high = right.y * turn.y * side + up.y * turn.x * side + front.y * g.y;
	bool plant = abs(mtl - .15) < .04, land = abs(mtl - .95) < .04;
	for (int i = 0; i < int(grid.w); i++) // warm ones
	{
		float3 d = at - bodies[i].xyz;
		float height = floor(bodies[i].w) * .01, radius = frac(bodies[i].w) * 10;
		if (height == 0) cover *= smoothstep(radius * .5, radius, length(d));
		else if (!plant && dot(d.xz, d.xz) < radius * radius && d.y > .05 && d.y < height) discard;
	}
	float pixel = far * size.x; // metres
	// Needles of ice grow on edges, tips and ribs; hollows and the middle of a leaf keep their own colour.
	float grain = lerp(patches((at.xz + at.y * .7) * 90) * .5 + patches((at.xz - at.y * .6) * 31) * .5, .5, smoothstep(.004, .012, pixel));
	float spread = patches(at.xz * .13) * .5 + patches(at.xz * .55 + 3) * .35 + patches(at.xz * 2.3) * .15;
	spread = smoothstep(.3, .65, spread);
	float2 uv = (at.xz - grid.xy) * grid.z;
	float inside = saturate(min(min(uv.x, uv.y), min(1 - uv.x, 1 - uv.y)) * 8);
	float2 here = sunny.SampleLevel(smooth, uv, 0);
	float cold = eye.w * (1 - lerp(.3, here.x, inside)) * lerp(.45, 1, smoothstep(.12, .3, hemi)); // less under the trees
	int3 c = int3(p.clip.xy, 0);
	float blur = smoothstep(.005, .018, pixel); // far away only the average is left
	float edge = 0, rim = 0, rib = .5;
	[branch] if (blur < 1 && cold > .01)
	{
		static const int2 to[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
		int2 last = int2(size.zw) - 1;
		[branch] if (!land)
		{
			// the needles are of different length: thick at the edge, single ones further in
			float needle = hash(p.clip.xy);
			int reach = clamp(int(lerp(.0015, .011, needle * needle) * lerp(.4, 1.3, grain) / pixel + .5), 1, 12);
			float z[4];
			for (int k = 0; k < 4; k++)
			{
				z[k] = position.Load(int3(clamp(c.xy + to[k] * reach, 0, last), 0)).z;
				z[k] = z[k] < .001 ? 1000 : z[k];
			}
			float2 bend = smoothstep(.02, .08, float2(z[0] + z[1], z[2] + z[3]) - 2 * g.z - .01 * far);
			edge = max(bend.x * .85, bend.y * (z[2] > z[3] ? 1 : .35)) * lerp(1, .6, needle); // more on top than below
			rim = bend.y * (z[2] > z[3]);
		}
		[branch] if (!plant && high > .45)
		{
			int wide = clamp(int((land ? .022 : .008) / pixel + .5), 1, 24);
			float mean = 0;
			for (int m = 0; m < 4; m++) mean += light(colour.Load(int3(clamp(c.xy + (to[m] + to[(m + 2) & 3].yx * .5) * wide, 0, last), 0)).rgb) * .25;
			rib = saturate(.5 + (land ? 1.3 : 2) * (light(colour.Load(c).rgb) - mean) / (mean + .08));
		}
	}
	float needles, wet;
	if (plant)
	{
		float above = max(lerp(.3, at.y - here.y, inside), at.y - eye.y + 1 - far * .1);
		float tip = lerp(.55, 1.1, saturate(above / .35)) * (1 - .85 * smoothstep(1.2, 3.5, above)); // hardly the crowns
		needles = lerp(.1 + .9 * edge * lerp(.3, 1, smoothstep(.25, .75, grain)), .34, blur) * tip * lerp(.5, 1, spread);
		wet = .5 * saturate(high * .5 + .75);
	}
	else
	{
		float flat = smoothstep(.45, .9, high), grown = rib * .5 + grain * .5;
		float need = lerp(.66, .34, spread), most = land ? .5 : .62; // bare earth keeps its warmth longer than grass
		needles = lerp(smoothstep(need, need + .4, grown) * most, lerp(.05, .42, spread) * most, blur) * flat;
		if (!land) needles = max(needles, rim * smoothstep(-.1, .4, high) * lerp(.4, .85, grain) * (1 - blur));
		wet = .5 * smoothstep(.1, .8, high);
	}
	float slush = front.w * .6 * cover;
	[branch] if (slush > 0)
	{
		float lump = patches(at.xz * .4) * .35 + patches(at.xz * 2.1 + 3) * .3 + grain * .35;
		slush = smoothstep(lump * .7, lump * .7 + .5, slush) * wet;
	}
	needles = saturate(needles * cold * cover * 1.15);
	float white = max(needles, slush);
	return float4(needles > slush ? float3(.84, .855, .87) : float3(.60, .62, .635) * (.8 + .4 * grain), white);
}

// The faces of the needles catch the sun: a few of them, each from its own side.
float4 glintPS(Pixel p) : SV_Target0
{
	int3 c = int3(p.clip.xy, 0);
	float3 was = colour.Load(c).rgb;
	float low = min(was.r, min(was.g, was.b)), top = max(was.r, max(was.g, was.b));
	float ice = smoothstep(.42, .7, low) * (1 - smoothstep(.12, .25, top - low));
	if (ice <= 0) discard;
	float3 lit = sun.Load(c).rgb;
	lit /= 1 + 2 * light(lit); // grass against the sun is bright enough by itself
	float4 g = position.Load(c);
	float2 n = p.uv * float2(2, -2) + float2(-1, 1);
	float3 ray = front.xyz + right.xyz * (n.x * right.w) + up.xyz * (n.y * up.w);
	float3 at = eye.xyz + ray * g.z;
	float far = length(ray) * g.z;
	if (g.z < .001 || far > 30) discard;
	float cell = .004 * exp2(ceil(max(0, log2(far * size.x * 1.6 / .004))));
	float3 q = floor(at / cell);
	float one = hash(q.xz + q.y * 7.13), two = hash(q.zx + q.y * 3.71 + 17), three = hash(q.xz + q.y * 1.37 + 41);
	float turn = dot(normalize(ray), float3(one, two, three) * 2 - 1) * 60 + one * 6.28;
	float flash = smoothstep(.93, 1, cos(turn)) * step(.86, two);
	return float4(lit * flash * ice * size.y * (1 - smoothstep(15, 30, far)), 0);
}
)";

// Goes after GammaAirCommon and shares its constants.
static const char GammaColdDraw[] = R"(
cbuffer Cold : register(b1)
{
	float4 shift[4], farShift[4]; // where the four layers have fallen to, in shares of the box
	float4 box, farBox; // metres
	float4 flow; // wind x and z, how fast it falls, seconds of blur
	float4 what; // how much, is it drizzle, how many in the near box, nothing
	float4 front;
}
struct Puff { float3 p; float size; float alpha, seed; float2 pad; };
StructuredBuffer<Puff> puffs : register(t4);
Texture2D<float4> position : register(t3);
struct Pixel
{
	float4 clip : SV_Position;
	float4 uv : TEXCOORD0; // quad, seed, distance
	nointerpolation float4 colour : TEXCOORD1;
	nointerpolation float size : TEXCOORD2;
};
float3 lamps(float3 p, float3 ray, float front)
{
	float3 sum = 0;
	for (int i = 0; i < world.z; i++)
	{
		float3 d = p - lampPos[i].xyz;
		float r = length(d);
		float fall = saturate(1 - r / max(.01, lampPos[i].w));
		float3 to = d / max(r, .01);
		float cone = lampDir[i].w < -1 ? 1 : smoothstep(lampDir[i].w, lerp(lampDir[i].w, 1, .6), dot(to, lampDir[i].xyz));
		float back = saturate(dot(to, -ray));
		sum += lampColor[i].rgb * fall * fall * cone * (.5 + front * back * back * back);
	}
	return sum;
}
float2 quad(uint corner) { return float2(corner == 1 || corner == 4 || corner == 5 ? 1 : -1, corner == 2 || corner == 3 || corner == 5 ? 1 : -1); }

Pixel fallVS(uint v : SV_VertexID)
{
	uint id = v / 6, k = id & 3;
	Pixel o = (Pixel)0;
	o.clip = float4(-3, -3, 0, 1);
	if (pick(id, 6) >= what.x) return o;
	bool close = id < uint(what.z);
	float3 size3 = close ? box.xyz : farBox.xyz;
	float3 d = (frac(float3(pick(id, 1), pick(id, 2), pick(id, 3)) + (close ? shift[k] : farShift[k]).xyz) - .5) * size3;
	float seed = pick(id, 9), t = eye.w * (1.3 + seed) + pick(id, 4) * 60;
	float sway = what.y > 0 ? .03 : .16;
	d += float3(sin(t), .3 * sin(t * 1.7), cos(t * .83)) * sway;
	float z = dot(d, front.xyz);
	if (z < .3) return o;
	float3 p = d + eye.xyz;
	float4 a = coverA.Load(cell(p.xz));
	if (p.y < a.x || (a.y < 900 && p.y < a.y)) return o;
	float3 e = abs(d) / (size3 * .5);
	float alpha = (1 - smoothstep(.7, 1, max(e.x, max(e.y, e.z)))) * smoothstep(.3, 1, z);
	float pixel = skyColor.w * z, r = length(d);
	float3 ray = d / r;
	float real = what.y > 0 ? .0011 + .0009 * seed : .004 + .0075 * seed * seed;
	float shown = max(real, pixel * .75);
	alpha *= saturate(pow(real / shown, 1.2) * (what.y > 0 ? 1.6 : 1.5));
	float3 fly = float3(flow.x, -flow.z * (.75 + .17 * k), flow.y);
	float2 on = float2(dot(fly, right.xyz), dot(fly, up.xyz));
	float fast = length(on), stretch = fast * flow.w * .5;
	float2 axis = fast > .01 ? on / fast : float2(0, 1);
	alpha = min(alpha, 1) * (what.y > 0 ? .45 : shown / (shown + stretch * .5));
	if (alpha < .004) return o;
	float back = pow(saturate(dot(ray, -sunDir.xyz)), 6);
	float open = coverB.Load(cell(p.xz)).x;
	float3 lit = skyColor.rgb * (what.y > 0 ? 1.1 : 1.5) * lerp(.4, 1, open) + sunColor.rgb * open * (.35 + 2 * back) + lamps(p, ray, what.y > 0 ? 5 : 1.5);
	float2 q = quad(v % 6);
	float2 s = axis * q.y * (shown + stretch) + float2(axis.y, -axis.x) * q.x * shown;
	o.clip = mul(float4(d + right.xyz * s.x + up.xyz * s.y, 1), view);
	o.uv = float4(q, seed * 6.2832, z);
	o.colour = float4(1 - exp(-lit * sunDir.w), alpha);
	return o;
}
struct Result { float4 colour : SV_Target0; float4 heat : SV_Target1; float4 motion : SV_Target2; };
Result fallPS(Pixel p)
{
	Result o = (Result)0;
	float r = length(p.uv.xy);
	// a wet flake is a clump, not a ball
	if (what.y == 0) r *= 1 + .28 * sin(atan2(p.uv.y, p.uv.x) * 3 + p.uv.z) * saturate(1.4 - r);
	float a = p.colour.a * saturate((1 - r) * 2.2);
	clip(a - .003);
	o.colour = float4(p.colour.rgb * a, a);
	o.motion = saturate(a * 1.5);
	return o;
}

Pixel puffVS(uint v : SV_VertexID)
{
	Puff s = puffs[v / 6];
	Pixel o = (Pixel)0;
	o.clip = float4(-3, -3, 0, 1);
	float3 d = s.p - eye.xyz;
	float z = dot(d, front.xyz);
	if (z < .16) return o;
	float3 ray = normalize(d);
	float2 q = quad(v % 6);
	float back = pow(saturate(dot(ray, -sunDir.xyz)), 5);
	float open = coverB.Load(cell(s.p.xz)).x;
	float3 lit = skyColor.rgb * lerp(.2, .6, open) + sunColor.rgb * open * open * (.35 + 3 * back) + lamps(s.p, ray, 2.5) * 1.2;
	o.clip = mul(float4(d + (right.xyz * q.x + up.xyz * q.y) * s.size, 1), view);
	o.uv = float4(q, s.seed, z);
	o.colour = float4(1 - exp(-lit * sunDir.w), s.alpha * smoothstep(.16, .55, z));
	o.size = s.size;
	return o;
}
Result puffPS(Pixel p)
{
	Result o = (Result)0;
	float r = dot(p.uv.xy, p.uv.xy);
	clip(1 - r);
	float2 u = p.uv.xy * .2 + float2(p.uv.z, frac(p.uv.z * 7.31)) + eye.w * float2(.013, .021);
	float n = waves.Sample(wrap, u).z * .6 + waves.Sample(wrap, u * 2.7 + .31).z * .4;
	float g = position.Load(int3(p.clip.xy, 0)).z;
	float room = g < .001 ? 1 : saturate((g - p.uv.w) / (p.size * .7) + .3);
	float a = p.colour.a * (1 - r) * (1 - r) * saturate(2.6 * n - .35) * room;
	clip(a - .002);
	o.colour = float4(p.colour.rgb * a, a);
	o.motion = saturate(a);
	return o;
}
)";
