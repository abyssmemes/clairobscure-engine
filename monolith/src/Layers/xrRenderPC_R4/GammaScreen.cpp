#include "stdafx.h"
#pragma hdrstop
#include "GammaScreen.h"

namespace GammaScreen
{
float corners = .67f; // the blur brings back the edges by depth, a still picture is the same down to a half

namespace
{
struct Edit { LPCSTR shader, line, put; }; // put goes right before the line
const Edit edits[] =
{
	{"ssfx_ssr", "// Do the SSR\n", "[branch] if (GlossData.a < .003) return float4(0, 0, 0, 1);\n"},
	{"ssfx_ssr_blur", "float4 main(", "Texture2D s_gloss_data;\n"},
	{"ssfx_ssr_blur", "#ifndef USE_MSAA", "[branch] if (s_gloss_data.SampleLevel(smp_nofilter, I.tc0 * ssr_setup.x, 0).w < .003) return base_image;\n"},
	{"ssfx_ao_blur", "float4 main(", "uniform float4 ssfx_ao_setup2;\n"},
	{"ssfx_ao_blur", "float2 offset = ", "[branch] if (Depth <= SKY_EPS || Depth >= ssfx_ao_setup2.x) return float4(base_image.r, 0, base_image.b, 1);\n"},
};
}

bool ours(LPCSTR shader)
{
	for (const Edit& e : edits) if (!xr_strcmp(shader, e.shader)) return true;
	return false;
}

u32 version()
{
	static u32 crc = 0;
	if (!crc)
	{
		std::string all;
		for (const Edit& e : edits) all += e.put;
		crc = crc32(all.c_str(), u32(all.size()));
	}
	return crc;
}

void extend(LPCSTR shader, std::string& text)
{
	std::string made;
	for (char i : text) if (i != '\r') made += i;
	for (const Edit& e : edits)
	{
		if (xr_strcmp(e.shader, shader)) continue;
		const size_t at = made.find(e.line);
		if (at == std::string::npos)
		{
			Msg("! GRE screen: the pack has another %s, no line %s", shader, e.line);
			return;
		}
		made.insert(at, e.put);
	}
	text = made;
	Msg("* GRE screen: %s of the pack is extended", shader);
}
}
