#include "stdafx.h"
#pragma hdrstop
#include "GammaSwarm.h"
#include "GammaTrees.h"
#include "GammaFrameLog.h"
#include "../../xrCore/GammaSwarm.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRender/SkeletonAnimated.h"
#include "../xrRender/FSkinned.h"
#include <string>
#include <vector>

namespace GammaSwarmR4
{
using namespace GammaSwarm;
int enabled = 1;

namespace
{
constexpr u32 FirstSlot = 107;
constexpr float Rate = 30; // poses in a second

struct Way
{
	ref_vs vs;
	ref_ps ps;
	ref_constant base, moves, before;
	ref_ctable constants;
	ShaderElement* element = nullptr;
};
struct Part
{
	ref_geom geometry;
	ref_shader shader;
	u32 vertices, first, triangles;
	Way picture, shade;
};
struct Beast
{
	bool tried = false;
	std::vector<Part> parts;
	Fvector4 moves[Moves]; // first row, poses, does it repeat, bones
	ID3DBuffer* poses = nullptr;
	ID3DShaderResourceView* posesView = nullptr;
} beasts[Kinds];

// Buffers that are written anew every frame.
struct Stream
{
	ID3DBuffer* buffer = nullptr;
	ID3DShaderResourceView* view = nullptr;
	u32 room = 0;

	bool put(const void* from, u32 count, u32 size)
	{
		if (count > room)
		{
			drop();
			room = count + count / 2 + 256;
			D3D11_BUFFER_DESC desc = {room * size, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, size};
			if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)) || FAILED(HW.pDevice->CreateShaderResourceView(buffer, nullptr, &view)))
			{
				drop();
				return false;
			}
		}
		D3D11_MAPPED_SUBRESOURCE to;
		if (FAILED(HW.pContext->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &to))) return false;
		CopyMemory(to.pData, from, size_t(count) * size);
		HW.pContext->Unmap(buffer, 0);
		return true;
	}
	void drop()
	{
		_RELEASE(view);
		_RELEASE(buffer);
		room = 0;
	}
};
Stream bodies[Kinds], lists[Kinds];
u32 uploaded[Kinds] = {};
std::vector<u32> seen;

const char* Lines = R"(
#undef main
struct GammaBody { float4 now[3]; float4 before[3]; float time; float timeBefore; uint move; float shade; };
StructuredBuffer<GammaBody> gamma_bodies : register(t107);
StructuredBuffer<float4> gamma_poses : register(t108);
StructuredBuffer<uint> gamma_list : register(t109);
uniform float4 gamma_moves[5]; // first row, poses, does it repeat, bones
struct GammaRows { float4 a, b, c; };
void gammaPose(uint move, float time, out uint one, out uint two, out float part)
{
	float4 m = gamma_moves[move];
	float at = max(time, 0) * 30.0f, last = m.y - 1;
	at = m.z > 0.5f ? fmod(at, last) : min(at, last - 0.001f);
	one = uint(m.x + 0.5f) + uint(at) * uint(m.w * 3 + 0.5f);
	two = one + uint(m.w * 3 + 0.5f);
	part = frac(at);
}
GammaRows gammaBone(uint one, uint two, float part, uint row)
{
	GammaRows r;
	r.a = lerp(gamma_poses[one + row], gamma_poses[two + row], part);
	r.b = lerp(gamma_poses[one + row + 1], gamma_poses[two + row + 1], part);
	r.c = lerp(gamma_poses[one + row + 2], gamma_poses[two + row + 2], part);
	return r;
}
GammaRows gammaMix(GammaRows x, GammaRows y, float k)
{
	x.a = lerp(x.a, y.a, k); x.b = lerp(x.b, y.b, k); x.c = lerp(x.c, y.c, k);
	return x;
}
float3 gammaMove(GammaRows r, float4 p) { return float3(dot(r.a, p), dot(r.b, p), dot(r.c, p)); }
v_model gammaBeast(GammaSkin v, uint id, out float shade)
{
	GammaBody b = gamma_bodies[gamma_list[id]];
	shade = b.shade;
	uint one, two, oneBefore, twoBefore;
	float part, partBefore;
	gammaPose(b.move, b.time, one, two, part);
	gammaPose(b.move, b.timeBefore, oneBefore, twoBefore, partBefore);
#if GAMMA_LINKS == 1
	uint bone = uint(v.N.w * 255 + 0.3f);
	GammaRows now = gammaBone(one, two, part, bone), before = gammaBone(oneBefore, twoBefore, partBefore, bone);
#else
	uint x = uint(v.tc.z + 0.1f), y = uint(v.tc.w + 0.1f);
	GammaRows now = gammaMix(gammaBone(one, two, part, x), gammaBone(one, two, part, y), v.N.w);
	GammaRows before = gammaMix(gammaBone(oneBefore, twoBefore, partBefore, x), gammaBone(oneBefore, twoBefore, partBefore, y), v.N.w);
#endif
	GammaRows place = { b.now[0], b.now[1], b.now[2] }, placeBefore = { b.before[0], b.before[1], b.before[2] };
	float4 p = float4(v.P.xyz, 1);
	v_model o = (v_model)0;
	o.P = float4(gammaMove(place, float4(gammaMove(now, p), 1)), 1);
	o.P_prev = float4(gammaMove(placeBefore, float4(gammaMove(before, p), 1)), 1);
	o.N = gammaMove(place, float4(gammaMove(now, float4(unpack_normal(v.N.zyx), 0)), 0));
	o.T = gammaMove(place, float4(gammaMove(now, float4(unpack_normal(v.T.zyx), 0)), 0));
	o.B = gammaMove(place, float4(gammaMove(now, float4(unpack_normal(v.B.zyx), 0)), 0));
	o.tc = v.tc.xy;
	return o;
}
)";

bool read(LPCSTR name, std::string& text)
{
	string_path file;
	strconcat(sizeof(file), file, ::Render->getShaderPath(), name, ".vs");
	FS.update_path(file, "$game_shaders$", file);
	IReader* reader = FS.r_open(file);
	if (!reader) return false;
	text.assign((const char*)reader->pointer(), reader->length());
	FS.r_close(reader);
	return true;
}

void swap(std::string& text, const char* from, const char* to)
{
	const size_t size = strlen(from);
	for (size_t i = text.find(from); i != std::string::npos; i = text.find(from, i + strlen(to))) text.replace(i, size, to);
}

bool compile(Way& way, ShaderElement& element, int links)
{
	SPass& pass = *element.passes[0];
	// "deffer_model_bump_1" is deffer_model_bump.vs for one bone
	std::string name = *pass.vs->cName, text;
	const size_t tail = name.rfind('_');
	if (tail == std::string::npos || name.find('(') != std::string::npos || !read(name.substr(0, tail).c_str(), text))
	{
		Msg("! GRE swarm: no text for the shader %s", name.c_str());
		return false;
	}
	// a "_d" or "-hq" shader is a few words and the plain file after them
	for (int deep = 0; deep < 3 && text.find("_main") == std::string::npos; ++deep)
	{
		const size_t stop = text.find(".vs\""), start = stop == std::string::npos ? stop : text.rfind("#include", stop);
		std::string inner;
		if (start == std::string::npos) break;
		const size_t quote = text.find('"', start) + 1;
		if (!read(text.substr(quote, stop - quote).c_str(), inner)) break;
		text.replace(start, stop + 4 - start, inner);
	}
	const size_t body = text.find("_main");
	size_t end = body;
	while (end && isspace(u8(text[end - 1]))) --end;
	size_t begin = end;
	while (begin && (isalnum(u8(text[begin - 1])) || text[begin - 1] == '_')) --begin;
	if (body == std::string::npos || begin == end)
	{
		Msg("! GRE swarm: the shader %s has no _main", name.c_str());
		return false;
	}
	const std::string out = text.substr(begin, end - begin);
	const bool shadow = out.find("shadow") != std::string::npos;
	swap(text, "FXVS", "");
	swap(text, "m_wvp_prev", "gamma_before");
	const size_t first = text.rfind('\n', begin);
	text.insert(first == std::string::npos ? 0 : first + 1, "uniform float4x4 gamma_before;\n");
	text = "#define main gamma_plain\n" + text + "\n#define GAMMA_LINKS " + char('0' + links) + "\n#define GammaSkin v_model_skinned_" + char('0' + links) + Lines +
		out + " main(GammaSkin v, uint id : SV_InstanceID)\n{\n	float shade;\n	" + out + " o = _main(gammaBeast(v, id, shade));\n" +
		(shadow ? "" : "	o.position.w *= shade;\n") + "	return o;\n}\n";
	SVS* vs = xr_new<SVS>();
	way.vs = vs;
	const std::string key = "gamma_swarm1_" + name;
	vs->set_name(key.c_str());
	void* target = vs;
	if (FAILED(::Render->shader_compile(key.c_str(), (DWORD const*)text.c_str(), UINT(text.size()), "main", "vs_2_0", D3D10_SHADER_PACK_MATRIX_ROW_MAJOR, target)) || !vs->vs)
	{
		Msg("! GRE swarm: the shader %s was not built", key.c_str());
		if (IWriter* file = FS.w_open("$logs$", "swarm_shader.txt"))
		{
			file->w(text.c_str(), u32(text.size()));
			FS.w_close(file);
		}
		return false;
	}
	way.ps = pass.ps;
	R_constant_table table;
	table.merge(&pass.ps->constants);
	table.merge(&vs->constants);
	if (!GammaTrees::adopt(key.c_str(), table, &*pass.constants))
	{
		Msg("! GRE swarm: the constants of %s are strange", key.c_str());
		return false;
	}
	way.constants = DEV->_CreateConstantTable(table);
	way.moves = way.constants->get("gamma_moves");
	way.before = way.constants->get("gamma_before");
	way.element = &element;
	if (!way.moves) Msg("! GRE swarm: %s does not know the moves", key.c_str());
	return !!way.moves;
}

// Writes down the bones of every pose of the cycles.
bool learn(int kind, Beast& beast)
{
	IRenderVisual* visual = ::Render->model_Create(kinds[kind].model);
	CKinematicsAnimated* model = visual ? PKinematicsAnimated(visual) : nullptr;
	if (!model)
	{
		Msg("! GRE swarm: no model %s", kinds[kind].model);
		return false;
	}
	std::vector<Fvector4> rows;
	const u16 bones = model->LL_BoneCount();
	for (int m = 0; m < Moves; ++m)
	{
		MotionID id = model->ID_Cycle_Safe(kinds[kind].moves[m]);
		if (!id.valid())
		{
			Msg("! GRE swarm: %s can not %s", kinds[kind].model, kinds[kind].moves[m]);
			return false;
		}
		const float whole = model->get_animation_length(id);
		const u32 poses = _max(2u, u32(whole * Rate + .5f) + 1);
		beast.moves[m].set(float(rows.size()), float(poses), m == Die || m == Bite ? 0.f : 1.f, float(bones));
		lengths[kind][m] = whole;
		model->PlayCycle(id, FALSE);
		for (u32 p = 0; p < poses; ++p)
		{
			for (u32 part = 0; part < MAX_PARTS; ++part)
				for (CBlend* b : model->blend_cycle(part))
				{
					b->speed = 0;
					b->blendAmount = 1;
					b->timeCurrent = _min(p / Rate, _max(0.f, whole - .002f));
				}
			model->CalculateBones_Invalidate();
			model->CalculateBones(TRUE);
			for (u16 n = 0; n < bones; ++n)
			{
				const Fmatrix& t = model->LL_GetTransform_R(n);
				rows.push_back(Fvector4().set(t._11, t._21, t._31, t._41));
				rows.push_back(Fvector4().set(t._12, t._22, t._32, t._42));
				rows.push_back(Fvector4().set(t._13, t._23, t._33, t._43));
			}
		}
	}
	D3D11_BUFFER_DESC desc = {UINT(rows.size() * 16), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
	D3D11_SUBRESOURCE_DATA data = {rows.data()};
	if (FAILED(HW.pDevice->CreateBuffer(&desc, &data, &beast.poses)) || FAILED(HW.pDevice->CreateShaderResourceView(beast.poses, nullptr, &beast.posesView))) return false;

	u32 triangles = 0;
	for (IRenderVisual* child : model->children)
	{
		Part part;
		CSkeletonX* skin = nullptr;
		dxRender_Visual* plain = (dxRender_Visual*)child;
		if (auto* st = dynamic_cast<CSkeletonX_ST*>(plain))
		{
			skin = st;
			part.geometry = st->rm_geom;
			part.vertices = st->vCount;
			part.first = 0;
			part.triangles = st->dwPrimitives;
		}
		else if (auto* pm = dynamic_cast<CSkeletonX_PM*>(plain))
		{
			skin = pm;
			const FSlideWindow& w = pm->window(0);
			part.geometry = pm->rm_geom;
			part.vertices = w.num_verts;
			part.first = w.offset;
			part.triangles = w.num_tris;
		}
		const int links = skin ? skin->links() : 0;
		if (links != 1 && links != 2) continue;
		part.shader = plain->shader;
		// the near picture may ask for tessellation, a swarm goes without it
		ShaderElement* picture = &*part.shader->E[SE_R2_NORMAL_HQ];
		if (!picture || strchr(*picture->passes[0]->vs->cName, '(')) picture = &*part.shader->E[SE_R2_NORMAL_LQ];
		ShaderElement* shade = &*part.shader->E[SE_R2_SHADOW];
		if (!picture || !compile(part.picture, *picture, links))
		{
			Msg("! GRE swarm: a part of %s stays unseen", kinds[kind].model);
			continue;
		}
		if (shade && !compile(part.shade, *shade, links)) part.shade.element = nullptr;
		triangles += part.triangles;
		beast.parts.push_back(part);
	}
	Msg("* GRE swarm: %s, %u triangles, %u bones, %u kb of poses", kinds[kind].model, triangles, u32(bones), u32(rows.size() / 64));
	::Render->model_Delete(visual, FALSE);
	return !beast.parts.empty();
}

Beast* beast(int kind)
{
	Beast& b = beasts[kind];
	if (!b.tried)
	{
		b.tried = true;
		if (!learn(kind, b)) b.parts.clear();
	}
	return b.parts.empty() ? nullptr : &b;
}

void show(int kind, Beast& b, const CFrustum& view, float range, bool shadow)
{
	const Crowd& crowd = crowds[kind];
	const Fvector& eye = Device.vCameraPosition;
	seen.clear();
	for (u32 i = 0; i < crowd.bodies.size(); ++i)
	{
		const Body& o = crowd.bodies[i];
		Fvector p = {o.now[0].w, o.now[1].w + kinds[kind].height * .5f, o.now[2].w};
		if (p.distance_to_sqr(eye) < range * range && view.testSphere_dirty(p, kinds[kind].radius * kinds[kind].size * 2.5f)) seen.push_back(i);
	}
	if (seen.empty()) return;
	if (uploaded[kind] != Device.dwFrame)
	{
		if (!bodies[kind].put(crowd.bodies.data(), u32(crowd.bodies.size()), sizeof(Body))) return;
		uploaded[kind] = Device.dwFrame;
	}
	if (!lists[kind].put(seen.data(), u32(seen.size()), sizeof(u32))) return;
	for (Part& part : b.parts)
	{
		Way& way = shadow ? part.shade : part.picture;
		if (!way.element) continue;
		RCache.set_Element(way.element);
		RCache.set_VS(way.vs);
		RCache.set_Constants(way.constants);
		RCache.set_Geometry(part.geometry);
		RCache.set_CullMode(CULL_CCW);
		if (!shadow)
		{
			// measured on creatures of the game under the open sky, the shade of a body takes away what is hidden from it;
			// the material comes from the texture
			const float sky[] = {.24f, .75f, .2f, .24f, .01f, .2f};
			CopyMemory(RImplementation.o_hemi_cube, sky, sizeof(sky));
			RImplementation.o_hemi = .06f;
			RImplementation.o_sun = .75f;
			RImplementation.apply_lmaterial();
		}
		for (u32 m = 0; m < Moves; ++m) RCache.set_ca(&*way.moves, m, b.moves[m].x, b.moves[m].y, b.moves[m].z, b.moves[m].w);
		if (way.before) RCache.set_c(&*way.before, RCache.xforms.m_vp_prev);
		ID3DShaderResourceView* views[3] = {bodies[kind].view, b.posesView, lists[kind].view};
		HW.pContext->VSSetShaderResources(FirstSlot, 3, views);
		RCache.RenderInstanced(0, part.vertices, part.first, part.triangles, u32(seen.size()));
	}
}
}

bool around(float range)
{
	if (!enabled) return false;
	for (int k = 0; k < Kinds; ++k)
		if (!crowds[k].bodies.empty())
		{
			Fbox box = crowds[k].box;
			box.grow(range);
			if (box.contains(Device.vCameraPosition)) return true;
		}
	return false;
}

void draw()
{
	if (!enabled || RImplementation.o.dx10_msaa) return;
	CFrustum view;
	view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
	for (int k = 0; k < Kinds; ++k)
	{
		if (crowds[k].bodies.empty()) continue;
		Beast* b = beast(k);
		u32 mask = view.getMask();
		if (!b || view.testAABB(crowds[k].box.data(), mask) == fcvNone) continue;
		GammaFrameLog::mark("scene swarm");
		RCache.set_xform_world(Fidentity);
		show(k, *b, view, k == Rat ? 260.f : k == Wolf ? 350.f : 600.f, false);
	}
}

void shadow(const Fmatrix& light, float range)
{
	if (!enabled) return;
	Fmatrix m = light;
	CFrustum view;
	view.CreateFromMatrix(m, FRUSTUM_P_LRTB);
	for (int k = 0; k < Kinds; ++k)
	{
		if (crowds[k].bodies.empty()) continue;
		if (Beast* b = beast(k))
		{
			RCache.set_xform_world(Fidentity);
			show(k, *b, view, range, true);
		}
	}
}

void close()
{
	for (Beast& b : beasts)
	{
		_RELEASE(b.posesView);
		_RELEASE(b.poses);
		b = Beast();
	}
	for (int k = 0; k < Kinds; ++k)
	{
		bodies[k].drop();
		lists[k].drop();
		uploaded[k] = 0;
	}
}
}
