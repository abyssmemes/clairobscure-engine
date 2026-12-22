#pragma once
static const char GammaSmokeCells[] = R"(
#define SIZE int3(64, 32, 64)
#define CELL .5
#define SOURCES 32
cbuffer Smoke : register(b0)
{
	int4 corner; // of the window, in cells of the world
	float4 step; // share to a neighbour, share upwards, share left indoors, share left under the sky
	float4 wind; // share moved along x and z, count of sources, is the cover known
	float4 cover; // corner of the map of roofs from the corner of the window, height of its zero
	float4 source[SOURCES]; // metres from the corner of the window, spread
	float4 rate[SOURCES];
}
Texture3D<float2> before : register(t0); // smoke, is it air
Texture3D<uint> walls : register(t1); // 0 air, 1 wall, 2 not known yet
Texture2D<float4> roofs : register(t2);
RWTexture3D<float2> after : register(u0);

float2 at(int3 c) // in the window
{
	if (any(c < 0) || any(c >= SIZE)) return float2(0, 1);
	int3 t = (c + corner.xyz) & (SIZE - 1);
	return float2(before[t].x, walls[t] == 0);
}

[numthreads(8, 8, 8)]
void smokeCS(uint3 id : SV_DispatchThreadID)
{
	int3 c = (int3(id) - corner.xyz) & (SIZE - 1);
	if (walls[id] != 0) { after[id] = 0; return; }
	float d = before[id].x, sum = 0;
	float2 w = at(c + int3(-1, 0, 0)), e = at(c + int3(1, 0, 0)), s = at(c + int3(0, 0, -1)), n = at(c + int3(0, 0, 1));
	float2 b = at(c + int3(0, -1, 0)), a = at(c + int3(0, 1, 0));
	sum += (w.x - d) * w.y + (e.x - d) * e.y + (s.x - d) * s.y + (n.x - d) * n.y + (b.x - d) * b.y + (a.x - d) * a.y;
	float now = d + sum * step.x + step.y * (b.x * b.y - d * a.y);

	float3 p = (c + .5) * CELL;
	bool open = true;
	int2 r = int2((p.xz - cover.xy) / 2);
	if (wind.w > 0 && all(r >= 0) && all(r < 32)) open = p.y - cover.z > roofs[r].y;
	if (open)
	{
		float2 x = wind.x > 0 ? w : e, z = wind.y > 0 ? s : n;
		now += abs(wind.x) * (x.x - d) * x.y + abs(wind.y) * (z.x - d) * z.y;
	}
	now *= open ? step.w : step.z;
	for (int i = 0; i < int(wind.z); i++)
	{
		float3 q = (p - source[i].xyz) / source[i].w;
		now += rate[i].x * exp(-dot(q, q) * .5);
	}
	after[id] = float2(clamp(now, 0, 4), 1);
}
)";
