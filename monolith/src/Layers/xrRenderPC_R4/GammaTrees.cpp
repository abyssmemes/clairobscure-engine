#include "stdafx.h"
#pragma hdrstop
#include "GammaTrees.h"
#include "GammaGeometry.h"
#include "GammaFrameLog.h"
#include "GammaAir.h"
#include "../xrRender/FTreeVisual.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../../xrEngine/fmesh.h"
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

extern float ps_r__Tree_SBC;
extern float r_ssaGLOD_start, r_ssaGLOD_end;
static float calcLOD(float ssa, float R) { return _sqrt(clampr((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.f, 1.f)); }

namespace GammaTrees
{
int enabled = 1;

namespace
{
constexpr u32 TreeSlot = 100, IdSlot = 101, GrassSlot = 102, IdCount = 128 * 1024, GrassCount = 256 * 1024;

struct Tree
{
	Fvector4 x, y, z, scale, bias, sun;
};

struct Pass
{
	ref_vs vs;
	ref_ctable constants;
	ref_constant base;
};

struct Batch
{
	FTreeVisual* tree;
	SGeometry* geom;
	FTreeVisual::Piece piece;
	float lod;
	u32 count, first;
};

std::vector<Tree> trees;
ID3DBuffer* treeBuffer = nullptr;
ID3DShaderResourceView* treeView = nullptr;
u32 uploaded = 0;
float brightness = 0;
ID3DBuffer* idBuffer = nullptr;
ID3DShaderResourceView* idView = nullptr;
u32 idNext = 0;
ID3DBuffer* grassBuffer = nullptr;
ID3DShaderResourceView* grassView = nullptr;
u32 grassNext = 0, grassTimes = 1;

std::map<std::pair<SVS*, R_constant_table*>, Pass> passes;
Pass* current = nullptr;
SVS* plainVS = nullptr;
R_constant_table* plainConstants = nullptr;

std::vector<Batch> batches;
std::vector<u32> owner; // batch of every item
std::unordered_map<u64, u32> seen;
u32 drawnTrees = 0, drawnCalls = 0, plainTrees = 0, reported = 0;

ID3DBuffer* create(u32 count, u32 stride, const void* data, ID3DShaderResourceView*& view)
{
	D3D11_BUFFER_DESC desc = {};
	desc.ByteWidth = count * stride;
	desc.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = data ? 0 : D3D11_CPU_ACCESS_WRITE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	desc.StructureByteStride = stride;
	D3D11_SUBRESOURCE_DATA source = {data};
	ID3DBuffer* buffer = nullptr;
	CHK_DX(HW.pDevice->CreateBuffer(&desc, data ? &source : nullptr, &buffer));
	if (buffer) CHK_DX(HW.pDevice->CreateShaderResourceView(buffer, nullptr, &view));
	return buffer;
}

bool upload()
{
	if (uploaded == trees.size() && brightness == ps_r__Tree_SBC) return treeView != nullptr;
	_RELEASE(treeView);
	_RELEASE(treeBuffer);
	uploaded = u32(trees.size());
	brightness = ps_r__Tree_SBC;
	const float s = brightness * 1.3333f; // as in FTreeVisual::Render
	std::vector<Tree> scaled(trees);
	for (Tree& t : scaled)
	{
		t.scale.mul(s);
		t.bias.mul(s);
		t.sun.mul(s);
	}
	treeBuffer = create(uploaded, sizeof(Tree), scaled.data(), treeView);
	return treeView != nullptr;
}

bool word(char c) { return isalnum(u8(c)) || c == '_'; }

size_t token(const std::string& s, const char* name, size_t from = 0)
{
	const size_t n = strlen(name);
	for (size_t i = s.find(name, from); i != std::string::npos; i = s.find(name, i + 1))
		if ((!i || !word(s[i - 1])) && (i + n >= s.size() || !word(s[i + n]))) return i;
	return std::string::npos;
}

// Takes the values of one tree out of the constants of the shader.
bool own(std::string& s, const char* name)
{
	for (size_t at = s.find("uniform"); at != std::string::npos; at = s.find("uniform", at + 7))
	{
		const size_t end = s.find(';', at);
		if (end == std::string::npos) return false;
		std::string line = s.substr(at, end - at);
		const size_t found = token(line, name);
		if (found == std::string::npos) continue;
		size_t type = line.find_first_not_of(" \t", 7), typeEnd = line.find_first_of(" \t", type);
		const std::string kind = line.substr(type, typeEnd - type);
		size_t from = found, to = found + strlen(name);
		while (to < line.size() && isspace(u8(line[to]))) ++to;
		bool alone = false;
		if (to < line.size() && line[to] == ',') ++to;
		else
		{
			while (from && isspace(u8(line[from - 1]))) --from;
			if (from && line[from - 1] == ',') --from;
			else alone = true;
		}
		line.erase(from, to - from);
		s.replace(at, end - at, (alone ? std::string() : line + "; ") + "static " + kind + " " + name);
		return true;
	}
	return false;
}

bool convert(std::string& s)
{
	if (token(s, "GammaTree") != std::string::npos) return false;
	if (!own(s, "m_xform")) return false;
	const bool view = own(s, "m_xform_v"), scale = own(s, "c_scale"), bias = own(s, "c_bias"), sun = own(s, "c_sun");
	bool found = false;
	for (size_t at = token(s, "main"); at != std::string::npos; at = token(s, "main", at + 12))
	{
		size_t open = s.find_first_not_of(" \t\r\n", at + 4);
		if (open == std::string::npos || s[open] != '(') continue;
		size_t end = at;
		while (end && isspace(u8(s[end - 1]))) --end;
		size_t begin = end;
		while (begin && word(s[begin - 1])) --begin;
		size_t arg = s.find_first_not_of(" \t\r\n", open + 1), argEnd = arg;
		while (word(s[argEnd])) ++argEnd;
		const size_t close = s.find(')', open);
		if (begin == end || arg == argEnd || s.substr(open, close - open).find(',') != std::string::npos) return false;
		const std::string head = "typedef " + s.substr(begin, end - begin) + " GammaOut; typedef " +
			s.substr(arg, argEnd - arg) + " GammaIn; ";
		s.replace(at, 4, "gamma_main");
		s.insert(begin, head);
		at += head.size();
		found = true;
	}
	if (!found) return false;
	for (size_t at = token(s, "FXVS"); at != std::string::npos; at = token(s, "FXVS")) s.replace(at, 4, "");
	s += "\nstruct GammaTree { float4 x, y, z, scale, bias, sun; };\n"
		"StructuredBuffer<GammaTree> gamma_trees : register(t100);\n"
		"StructuredBuffer<uint> gamma_ids : register(t101);\n"
		"uniform float4 gamma_base;\n"
		"GammaOut main(GammaIn I, uint id : SV_InstanceID)\n{\n"
		"	GammaTree t = gamma_trees[gamma_ids[uint(gamma_base.x + 0.5f) + id]];\n"
		"	m_xform = float3x4(t.x, t.y, t.z);\n";
	if (view) s += "	m_xform_v = (float3x4)mul(m_V, float4x4(t.x, t.y, t.z, float4(0, 0, 0, 1)));\n";
	if (scale) s += "	c_scale = t.scale;\n";
	if (bias) s += "	c_bias = t.bias;\n";
	if (sun) s += "	c_sun = t.sun.xy;\n";
	s += "	return gamma_main(I);\n}\n";
	return true;
}

// The same for grass, whose values come from arrays.
bool convertGrass(std::string& s)
{
	if (token(s, "GammaGrass") != std::string::npos) return false;
	for (size_t at = s.find("//"); at != std::string::npos; at = s.find("//", at)) s.erase(at, s.find('\n', at) - at);
	auto array = [&](const char* name, const char* text)
	{
		const size_t at = token(s, name);
		if (at == std::string::npos) return false;
		const size_t end = s.find(';', at), line = s.rfind('\n', at);
		if (end == std::string::npos || line == std::string::npos || s.find('[', at) > end) return false;
		s.replace(line + 1, end - line, text);
		return true;
	};
	if (!array("array", "static float4 array[4];")) return false;
	const bool ground = array("exdata", "static float4 exdata[1];");
	const size_t at = token(s, "main");
	if (at == std::string::npos) return false;
	const size_t open = s.find('(', at);
	size_t end = at;
	while (end && isspace(u8(s[end - 1]))) --end;
	size_t begin = end;
	while (begin && word(s[begin - 1])) --begin;
	if (begin == end || open == std::string::npos) return false;
	const std::string out = s.substr(begin, end - begin);
	s.replace(at, 4, "gamma_main");
	// Only the plants beside someone go through the list of those who bend the grass.
	bool bending = false;
	for (size_t i = s.find("SSFX_INT_GRASS + 1"); i != std::string::npos; i = s.find("SSFX_INT_GRASS + 1", i + 1))
	{
		s.replace(i, 18, "gamma_bending");
		bending = true;
	}
	if (bending)
	{
		const size_t line = s.rfind('\n', token(s, "gamma_main"));
		s.insert(line == std::string::npos ? 0 : line + 1, "static int gamma_bending;\n");
	}
	for (size_t i = token(s, "FXVS"); i != std::string::npos; i = token(s, "FXVS")) s.replace(i, 4, "");
	s += "\nstruct GammaGrass { float4 x, y, z, light, ground; };\n"
		"StructuredBuffer<GammaGrass> gamma_grass : register(t102);\n"
		"uniform float4 gamma_base;\n" + out + " main(v_detail I, uint id : SV_InstanceID)\n{\n"
		"	GammaGrass g = gamma_grass[uint(gamma_base.x + 0.5f) + id];\n"
		"	array[0] = g.x; array[1] = g.y; array[2] = g.z; array[3] = g.light;\n";
	if (bending) s += "	gamma_bending = g.ground.w > 1.5f ? SSFX_INT_GRASS + 1 : 0;\n";
	if (ground) s += "	exdata[0] = float4(g.ground.xyz, g.ground.w > 1.5f ? g.ground.w - 2 : g.ground.w);\n";
	s += "	I.misc.w = 0;\n	return gamma_main(I);\n}\n";
	return true;
}

std::map<std::string, ref_vs> shaders; // by the name of the plain one, may be empty

SVS* shader(LPCSTR name)
{
	auto known = shaders.find(name);
	if (known != shaders.end()) return &*known->second;
	ref_vs& result = shaders[name];
	string_path file;
	strconcat(sizeof(file), file, ::Render->getShaderPath(), name, ".vs");
	if (char* arguments = strchr(file, '(')) xr_strcpy(arguments, sizeof(file) - (arguments - file), ".vs");
	FS.update_path(file, "$game_shaders$", file);
	IReader* reader = FS.r_open(file);
	if (!reader) return nullptr;
	std::string source((const char*)reader->pointer(), reader->length());
	FS.r_close(reader);
	const bool grass = strstr(name, "grass") || strstr(name, "detail");
	if (!(grass ? convertGrass(source) : convert(source)))
	{
		if (strstr(source.c_str(), "m_xform")) Msg("~ GRE trees: %s stays one by one", name);
		return nullptr;
	}
	string_path key;
	strconcat(sizeof(key), key, grass ? "gamma_grass2_" : "gamma_trees1_", name);
	SVS* vs = xr_new<SVS>();
	ref_vs keep = vs;
	vs->set_name(key);
	void* target = vs;
	if (FAILED(::Render->shader_compile(key, (DWORD const*)source.c_str(), UINT(source.size()), "main", "vs_2_0",
		D3D10_SHADER_PACK_MATRIX_ROW_MAJOR, target)) || !vs->vs)
	{
		Msg("~ GRE trees: no version of %s for many trees", name);
		return nullptr;
	}
	result = keep;
	return vs;
}
}

void add(FTreeVisual& tree)
{
	Tree t;
	const Fmatrix& m = tree.xform;
	t.x.set(m._11, m._21, m._31, m._41);
	t.y.set(m._12, m._22, m._32, m._42);
	t.z.set(m._13, m._23, m._33, m._43);
	t.scale.set(tree.c_scale.rgb.x, tree.c_scale.rgb.y, tree.c_scale.rgb.z, tree.c_scale.hemi);
	t.bias.set(tree.c_bias.rgb.x, tree.c_bias.rgb.y, tree.c_bias.rgb.z, tree.c_bias.hemi);
	t.sun.set(tree.c_scale.sun, tree.c_bias.sun, 0, 0);
	tree.number = u32(trees.size());
	trees.push_back(t);
	GammaAir::tree(tree);
}

void clear()
{
	trees.clear();
	GammaAir::clear();
	uploaded = 0;
	_RELEASE(treeView);
	_RELEASE(treeBuffer);
}

void destroy()
{
	clear();
	_RELEASE(idView);
	_RELEASE(idBuffer);
	_RELEASE(grassView);
	_RELEASE(grassBuffer);
	grassNext = 0;
	passes.clear();
	shaders.clear();
	current = nullptr;
}

bool adopt(LPCSTR name, R_constant_table& table, R_constant_table* constants)
{
	for (auto& c : table.table)
	{
		ref_constant old = constants->get(c->name);
		if (old)
		{
			c->handler = old->handler;
			// Textures are bound by place, so the places have to be the same.
			if (old->samp.index == c->samp.index) continue;
		}
		else if (!strncmp(*c->name, "gamma_", 6)) continue;
		Msg("~ GRE trees: %s stays as it is because of %s", name, *c->name);
		return false;
	}
	return true;
}

void prepare(LPCSTR name, SVS* vs, SPS* ps, R_constant_table* constants)
{
	if (!constants || !vs || !ps || !(strstr(name, "tree") || strstr(name, "grass") || strstr(name, "deffer_detail"))) return;
	const auto key = std::make_pair(vs, constants);
	if (passes.count(key)) return;
	SVS* many = shader(name);
	if (!many) return;

	R_constant_table table;
	table.merge(&ps->constants);
	table.merge(&many->constants);
	if (!adopt(name, table, constants)) return;
	Pass p;
	p.vs = many;
	p.constants = DEV->_CreateConstantTable(table);
	p.base = p.constants->get("gamma_base");
	if (p.base) passes[key] = p;
}

void pass(SVS* vs, R_constant_table* constants)
{
	current = nullptr;
	if (!enabled || passes.empty()) return;
	auto found = passes.find(std::make_pair(vs, constants));
	if (found == passes.end()) return;
	current = &found->second;
	plainVS = vs;
	plainConstants = constants;
}

bool draw(R_dsgraph::mapNormalItems& items)
{
	if (!current) return false;
	const u32 count = u32(items.size());
	if (count < 2 || count > IdCount || RCache.is_TessEnabled())
	{
		plainTrees += count;
		return false;
	}
	for (auto& item : items)
		if (item.pVisual->Type != MT_TREE_ST && item.pVisual->Type != MT_TREE_PM) return false;
	if (!upload()) return false;
	if (!idBuffer) idBuffer = create(IdCount, sizeof(u32), nullptr, idView);
	if (!idView) return false;

	batches.clear();
	seen.clear();
	owner.resize(count);
	for (u32 i = 0; i < count; ++i)
	{
		FTreeVisual* tree = static_cast<FTreeVisual*>(items[i].pVisual);
		const float lod = calcLOD(items[i].ssa, tree->vis.sphere.R);
		const FTreeVisual::Piece piece = tree->piece(lod);
		SGeometry* geom = GammaGeometry::get(*tree);
		if (!geom)
		{
			owner[i] = u32(-1);
			continue;
		}
		u64 key = u64(size_t(geom)) * 0x9E3779B97F4A7C15ull;
		key = (key ^ tree->vBase) * 0x9E3779B97F4A7C15ull;
		key = (key ^ piece.first) * 0x9E3779B97F4A7C15ull ^ (key >> 29);
		const auto place = seen.emplace(key, u32(batches.size()));
		if (place.second) batches.push_back({tree, geom, piece, lod, 0, 0});
		owner[i] = place.first->second;
		++batches[owner[i]].count;
	}
	if (batches.empty()) return true;

	const bool fresh = idNext + count > IdCount;
	if (fresh) idNext = 0;
	u32 next = idNext;
	for (Batch& b : batches)
	{
		b.first = next;
		next += b.count;
		b.count = 0;
	}
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(idBuffer, 0, fresh || !idNext ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &map)))
		return false;
	u32* ids = (u32*)map.pData;
	for (u32 i = 0; i < count; ++i)
	{
		if (owner[i] == u32(-1)) continue;
		Batch& b = batches[owner[i]];
		ids[b.first + b.count++] = static_cast<FTreeVisual*>(items[i].pVisual)->number;
	}
	HW.pContext->Unmap(idBuffer, 0);
	idNext = next;

	RCache.set_VS(&*current->vs);
	RCache.set_Constants(&*current->constants);
	ID3DShaderResourceView* views[] = {treeView, idView};
	HW.pContext->VSSetShaderResources(TreeSlot, 2, views);
	bool first = true;
	for (const Batch& b : batches)
	{
		if (first)
		{
			RCache.LOD.set_LOD(b.lod);
			b.tree->FTreeVisual::Render(b.lod); // wind and bending are common for all
			first = false;
		}
		RCache.set_c(&*current->base, float(b.first), 0.f, 0.f, 0.f);
		RCache.set_Geometry(b.geom);
		RCache.RenderInstanced(b.tree->vBase, b.piece.vertices, b.piece.first, b.piece.triangles, b.count);
		RCache.stat.r.s_flora.add(b.piece.vertices * b.count);
		drawnTrees += b.count;
	}
	drawnCalls += u32(batches.size());
	RCache.set_VS(plainVS);
	RCache.set_Constants(plainConstants);
	return true;
}

Grass* grassMap(u32 count, u32& first)
{
	if (!enabled || !count || count > GrassCount) return nullptr;
	if (!grassBuffer) grassBuffer = create(GrassCount, sizeof(Grass), nullptr, grassView);
	if (!grassView) return nullptr;
	const bool fresh = !grassNext || grassNext + count > GrassCount;
	if (fresh)
	{
		grassNext = 0;
		++grassTimes;
	}
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(HW.pContext->Map(grassBuffer, 0, fresh ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &map)))
		return nullptr;
	first = grassNext;
	grassNext += count;
	return (Grass*)map.pData + first;
}

u32 grassRound() { return grassTimes; }
void grassUnmap() { HW.pContext->Unmap(grassBuffer, 0); }

bool grassPass(SVS* vs, R_constant_table* constants)
{
	current = nullptr;
	const auto found = passes.find(std::make_pair(vs, constants));
	if (found == passes.end()) return false;
	current = &found->second;
	RCache.set_VS(&*current->vs);
	RCache.set_Constants(&*current->constants);
	HW.pContext->VSSetShaderResources(GrassSlot, 1, &grassView);
	return true;
}

void grassDraw(const GrassDraw& draw, u32 vBase, u32 vertices, u32 iBase, u32 triangles)
{
	RCache.set_c(&*current->base, float(draw.first), 0.f, 0.f, 0.f);
	RCache.RenderInstanced(vBase, vertices, iBase, triangles, draw.count);
}

void report()
{
	static u32 frames = 0;
	++frames;
	const u32 now = Device.dwTimeContinual;
	if (GammaFrameLog::period <= 0 || now - reported < u32(GammaFrameLog::period) * 1000) return;
	reported = now;
	Msg("GRE trees: %u in the level, per frame %u trees in %u calls, %u one by one, passes %u", u32(trees.size()),
		drawnTrees / frames, drawnCalls / frames, plainTrees / frames, u32(passes.size()));
	drawnTrees = drawnCalls = plainTrees = frames = 0;
}
}
