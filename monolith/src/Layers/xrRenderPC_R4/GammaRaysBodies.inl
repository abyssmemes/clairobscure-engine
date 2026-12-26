// What moves: people, beasts and things. A part of GammaRays.cpp. The engine says what it would draw around the player, the
// card bends the meshes by the same bones as for the picture and corrects the shapes for rays. What has not moved costs nothing.
struct Mesh // of a model as it was made, one for all who look alike
{
	ComPtr<ID3D11Buffer> from, copy;
	std::vector<u16> indices;
	Buffer data;
	u32 vertices = 0, stride = 0, used = 0;
	int links = 0, bone = 0, slot = -1;
	float scale = 0;
	bool ready = false, wrong = false;
};
struct Body
{
	struct Part { Mesh* mesh; Shader* shader; u32 indices, normals, points; };
	std::vector<Part> parts;
	std::vector<Fvector4> bones; // three lines for each
	Buffer data, shape, scratch;
	int slot = -1;
	u32 used = 0, bent = 0;
	Fmatrix place;
};
struct Met { CKinematics* who; Fmatrix place; float away; };
struct { int most = 48; float reach = 60.f; } flesh;
constexpr u32 MostBones = 8192, BoneSize = 48;
std::map<std::pair<ID3D11Buffer*, u32>, std::unique_ptr<Mesh>> meshes;
std::unordered_map<CKinematics*, Body> bodies;
std::vector<Met> met;
Buffer bonesOf[Slots];
u8* bonesMapped[Slots] = {};
float awayNow = 0;
bool living = false;

void turn(const Buffer& b, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
	D3D12_RESOURCE_BARRIER t = {};
	t.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	t.Transition = {b.gpu.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
	gpu.list->ResourceBarrier(1, &t);
}
bool fill(Buffer& to, const void* data, u32 size) // the beginning of it
{
	Buffer up = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
	u8* p = nullptr;
	if (!up.gpu || FAILED(up.gpu->Map(0, nullptr, (void**)&p))) return false;
	CopyMemory(p, data, size);
	up.gpu->Unmap(0, nullptr);
	gpu.list->CopyBufferRegion(to.gpu.Get(), 0, up.gpu.Get(), 0, size);
	later(up);
	return true;
}
int show(const Buffer& b, u32 size) // to the shaders, among the chunks
{
	if (freeSlots.empty()) return -1;
	const int slot = int(freeSlots.back());
	freeSlots.pop_back();
	D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
	v.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
	v.Format = DXGI_FORMAT_R32_TYPELESS;
	v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	v.Buffer.NumElements = size / 4;
	v.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
	gpu.device->CreateShaderResourceView(b.gpu.Get(), &v, descriptor(2 + Images + slot));
	return slot;
}
void hide(int& slot)
{
	if (slot >= 0) gone.push_back({gpu.value + 2, nullptr, slot});
	slot = -1;
}
void bury(Body& b)
{
	for (Buffer* p : {&b.data, &b.shape, &b.scratch}) gpu.held -= p->size, later(*p);
	hide(b.slot);
}

// Four bones and their weights for every point, whatever way the engine keeps them
bool learnMesh(Mesh& m)
{
	auto* x = HW.pContext;
	if (!m.copy)
	{
		D3D11_BUFFER_DESC d;
		m.from->GetDesc(&d);
		d.Usage = D3D11_USAGE_STAGING;
		d.BindFlags = d.MiscFlags = 0;
		d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (d.ByteWidth < m.vertices * m.stride || FAILED(HW.pDevice->CreateBuffer(&d, nullptr, &m.copy))) { m.wrong = true; return false; }
		x->CopyResource(m.copy.Get(), m.from.Get());
		return false;
	}
	D3D11_MAPPED_SUBRESOURCE map;
	const HRESULT r = x->Map(m.copy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
	if (r == DXGI_ERROR_WAS_STILL_DRAWING) return false;
	if (FAILED(r)) { m.wrong = true; return false; }
	struct Point { Fvector at; u32 normal, place, weights, bones, pad; };
	std::vector<Point> all(m.vertices);
	const u8* v = (const u8*)map.pData;
	float most = .001f;
	auto uv = [&](u32 i) { return (const float*)(v + size_t(i) * m.stride + 28); };
	for (u32 i = 0; i < m.vertices; ++i) most = std::max({most, _abs(uv(i)[0]), _abs(uv(i)[1])});
	m.scale = most / 32767.f;
	for (u32 i = 0; i < m.vertices; ++i)
	{
		const u8* p = v + size_t(i) * m.stride;
		const float* t = uv(i);
		const u32 n = *(const u32*)(p + 16), a = *(const u32*)(p + 20), b = *(const u32*)(p + 24);
		u32 bone[4] = {}, weight[4] = {255, 0, 0, 0};
		switch (m.links)
		{
		case 0: bone[0] = m.bone; break;
		case 1: bone[0] = (n >> 24) / 3; break;
		case 2:
			bone[0] = u32(t[2]) / 3, bone[1] = u32(t[3]) / 3;
			weight[1] = n >> 24, weight[0] = 255 - weight[1];
			break;
		case 3:
			bone[0] = u32(t[2]) / 3, bone[1] = u32(t[3]) / 3, bone[2] = (b >> 24) / 3;
			weight[0] = n >> 24, weight[1] = a >> 24;
			weight[2] = 255 - std::min(255u, weight[0] + weight[1]);
			break;
		default:
		{
			const u32 k = *(const u32*)(p + 36);
			bone[0] = ((k >> 16) & 255) / 3, bone[1] = ((k >> 8) & 255) / 3, bone[2] = (k & 255) / 3, bone[3] = (k >> 24) / 3;
			weight[0] = n >> 24, weight[1] = a >> 24, weight[2] = b >> 24;
			weight[3] = 255 - std::min(255u, weight[0] + weight[1] + weight[2]);
		}
		}
		Point& o = all[i];
		CopyMemory(&o.at, p, 12);
		o.normal = n;
		o.place = u32(u16(s16(t[0] / m.scale))) | u32(u16(s16(t[1] / m.scale))) << 16;
		o.weights = weight[0] | weight[1] << 8 | weight[2] << 16 | weight[3] << 24;
		o.bones = bone[0] | bone[1] << 8 | bone[2] << 16 | bone[3] << 24;
		o.pad = 0;
	}
	x->Unmap(m.copy.Get(), 0);
	m.copy.Reset();
	const u32 size = m.vertices * sizeof(Point);
	m.data = buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
	if (!m.data.gpu || !fill(m.data, all.data(), size) || (m.slot = show(m.data, size)) < 0) { m.wrong = true; return false; }
	turn(m.data, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	gpu.held += m.data.size;
	return m.ready = true;
}

Mesh* meshOf(Fvisual& f, CSkeletonX& x)
{
	if (!f.p_rm_Vertices || !x.faces() || !f.rm_geom || f.vCount > 65535) return nullptr;
	u32 first = 0, count = f.dwPrimitives * 3;
	if (auto* p = dynamic_cast<FProgressive*>(&f)) first = p->window(0).offset, count = u32(p->window(0).num_tris) * 3;
	auto& m = meshes[{f.p_rm_Vertices, first}];
	if (!m)
	{
		m = std::make_unique<Mesh>();
		f.p_rm_Vertices->AddRef();
		m->from.Attach(f.p_rm_Vertices);
		m->indices.assign(x.faces() + first, x.faces() + first + count);
		m->vertices = f.vCount;
		m->stride = f.rm_geom.stride();
		m->links = x.links();
		m->bone = x.oneBone();
		const u32 need[] = {36, 36, 44, 44, 40};
		if (x.soft() || m->stride != need[m->links] || !count) m->wrong = true;
	}
	m->used = Device.dwTimeContinual;
	if (!m->ready && !m->wrong)
	{
		static u32 frame = 0, done = 0; // not all at once
		if (frame != Device.dwFrame) frame = Device.dwFrame, done = 0;
		if (done++ < 6) learnMesh(*m);
	}
	return m.get();
}

// Who is around, in the poses of this frame
void meet()
{
	met.clear();
	if (flesh.most <= 0 || flesh.reach <= 0) return;
	const Fvector eye = Device.vCameraPosition;
	static xr_vector<ISpatial*> all;
	struct Near { float away; IRenderable* one; ISpatial* place; };
	static std::vector<Near> near2;
	all.clear();
	near2.clear();
	g_SpatialSpace->q_sphere(all, 0, STYPE_RENDERABLE, eye, flesh.reach);
	for (ISpatial* s : all)
	{
		IRenderable* one = s->dcast_Renderable();
		if (!one || !one->renderable.visual) continue;
		const u32 type = ((dxRender_Visual*)one->renderable.visual)->Type;
		if (type != MT_SKELETON_ANIM && type != MT_SKELETON_RIGID) continue;
		const float away = _max(0.f, s->spatial.sphere.P.distance_to(eye) - s->spatial.sphere.R);
		if (s->spatial.sphere.R > away * .008f) near2.push_back({away, one, s});
	}
	std::sort(near2.begin(), near2.end(), [](const Near& a, const Near& b) { return a.away < b.away; });
	if (int(near2.size()) > flesh.most) near2.resize(flesh.most);
	auto& r = RImplementation;
	const u32 phase = r.phase;
	r.phase = CRender::PHASE_SMAP; // one's own body is there only where its shadow is
	recording = true;
	for (Near& n : near2)
	{
		awayNow = n.away;
		const u32 seen = ((dxRender_Visual*)n.one->renderable.visual)->vis.hom_frame;
		r.set_Object(n.one);
		n.one->renderable_Render();
		r.set_Object(nullptr);
		((dxRender_Visual*)n.one->renderable.visual)->vis.hom_frame = seen;
	}
	recording = false;
	r.phase = phase;
}

bool make(Body& b) // room for a body and what in it does not change
{
	const u32 lines = u32(b.parts.size()) * 16;
	u32 size = lines;
	for (auto& p : b.parts) p.indices = size, size = (size + u32(p.mesh->indices.size()) * 2 + 7) & ~7u;
	const u32 still1 = size;
	for (auto& p : b.parts) p.normals = size, size += p.mesh->vertices * 8;
	const u32 seen = size;
	for (auto& p : b.parts) p.points = size, size += p.mesh->vertices * 12;
	std::vector<u8> begin(still1);
	for (u32 i = 0; i < b.parts.size(); ++i)
	{
		auto& p = b.parts[i];
		const Skin s = skinOf(p.shader);
		const u32 line[4] = {p.indices, p.normals, s.tile | (s.glow ? 0x10000u : 0), *(const u32*)&p.mesh->scale};
		CopyMemory(begin.data() + i * 16, line, 16);
		CopyMemory(begin.data() + p.indices, p.mesh->indices.data(), p.mesh->indices.size() * 2);
	}
	b.data = buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
	if (!b.data.gpu || !fill(b.data, begin.data(), still1) || (b.slot = show(b.data, seen)) < 0) return false;
	turn(b.data, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	gpu.held += b.data.size;
	return true;
}

void bend(Slot& s) // before the world is raised
{
	const u32 now = Device.dwTimeContinual;
	meet();
	if (met.empty() && bodies.empty() && meshes.empty()) return;
	Buffer& bones = bonesOf[gpu.slot];
	if (!bones.gpu)
	{
		bones = buffer(MostBones * BoneSize, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
		if (!bones.gpu || FAILED(bones.gpu->Map(0, nullptr, (void**)&bonesMapped[gpu.slot]))) { bones = {}; return; }
	}
	struct Work { Body* b; u32 bones; };
	static std::vector<Work> work1;
	static std::vector<Body::Part> parts;
	static std::vector<Fvector4> pose;
	work1.clear();
	u32 written = 0;
	for (const Met& m : met)
	{
		parts.clear();
		bool whole = true;
		for (auto* child : m.who->children)
		{
			auto* f = dynamic_cast<Fvisual*>((dxRender_Visual*)child);
			auto* x = dynamic_cast<CSkeletonX*>((dxRender_Visual*)child);
			if (!f || !x || skinOf(f->shader._get()).skip) continue;
			Mesh* mesh = meshOf(*f, *x);
			if (!mesh || mesh->wrong) continue;
			whole = whole && mesh->ready;
			parts.push_back({mesh, f->shader._get()});
		}
		if (!whole || parts.empty()) continue;
		const u32 count = m.who->LL_BoneCount();
		if (written + count > MostBones) break;
		Body& b = bodies[m.who];
		const bool same = b.parts.size() == parts.size() && std::equal(parts.begin(), parts.end(), b.parts.begin(), [](auto& a, auto& c) { return a.mesh == c.mesh && a.shader == c.shader; });
		if (!same)
		{
			bury(b);
			b = {};
			b.parts = parts;
			if (!make(b)) { bury(b); bodies.erase(m.who); continue; }
		}
		b.used = now;
		b.place = m.place;
		pose.resize(count * 3);
		for (u32 i = 0; i < count; ++i)
		{
			const Fmatrix& t = m.who->LL_GetTransform_R(u16(i));
			pose[i * 3].set(t._11, t._21, t._31, t._41);
			pose[i * 3 + 1].set(t._12, t._22, t._32, t._42);
			pose[i * 3 + 2].set(t._13, t._23, t._33, t._43);
		}
		if (same && b.shape.gpu && pose.size() == b.bones.size() && !memcmp(pose.data(), b.bones.data(), pose.size() * sizeof(pose[0]))) continue;
		b.bones = pose;
		CopyMemory(bonesMapped[gpu.slot] + written * BoneSize, pose.data(), pose.size() * sizeof(pose[0]));
		work1.push_back({&b, written * BoneSize});
		written += count;
	}
	for (auto i = bodies.begin(); i != bodies.end();)
		if (now - i->second.used > 1000) bury(i->second), i = bodies.erase(i);
		else ++i;
	static u32 swept = 0;
	if (now - swept > 5000)
	{
		swept = now;
		for (auto i = meshes.begin(); i != meshes.end();)
			if (now - i->second->used > KeepFor) gpu.held -= i->second->data.size, later(i->second->data), hide(i->second->slot), i = meshes.erase(i);
			else ++i;
	}
	if (work1.empty()) return;

	auto* l = gpu.list.Get();
	l->SetDescriptorHeaps(1, gpu.heap.GetAddressOf());
	l->SetComputeRootSignature(gpu.root.Get());
	l->SetComputeRootConstantBufferView(0, s.frame.at());
	l->SetComputeRootShaderResourceView(3, bones.at());
	auto table = gpu.heap->GetGPUDescriptorHandleForHeapStart();
	table.ptr += u64(2 + Images) * gpu.step;
	l->SetComputeRootDescriptorTable(5, table);
	l->SetPipelineState(gpu.pass[Bend].Get());
	barrier();
	for (auto& w : work1)
	{
		l->SetComputeRootUnorderedAccessView(6, w.b->data.at());
		for (auto& p : w.b->parts)
		{
			const u32 k[6] = {u32(p.mesh->slot), w.bones, p.mesh->vertices, p.normals, p.points, 0};
			l->SetComputeRoot32BitConstants(1, 6, k, 0);
			l->Dispatch((p.mesh->vertices + 63) / 64, 1, 1);
		}
	}
	static std::vector<D3D12_RESOURCE_BARRIER> turns;
	turns.clear();
	for (auto& w : work1)
	{
		D3D12_RESOURCE_BARRIER t = {};
		t.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		t.Transition = {w.b->data.gpu.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
		turns.push_back(t);
	}
	l->ResourceBarrier(u32(turns.size()), turns.data());
	for (auto& w : work1)
	{
		Body& b = *w.b;
		std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> g;
		for (auto& p : b.parts)
		{
			D3D12_RAYTRACING_GEOMETRY_DESC d = {};
			d.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
			d.Flags = skinOf(p.shader).leafy ? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
			auto& t = d.Triangles;
			t.IndexFormat = DXGI_FORMAT_R16_UINT;
			t.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
			t.IndexCount = u32(p.mesh->indices.size());
			t.VertexCount = p.mesh->vertices;
			t.IndexBuffer = b.data.at() + p.indices;
			t.VertexBuffer = {b.data.at() + p.points, 12};
			g.push_back(d);
		}
		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC d = {};
		d.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
		d.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
		d.Inputs.NumDescs = u32(g.size());
		d.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
		d.Inputs.pGeometryDescs = g.data();
		if (!b.shape.gpu)
		{
			D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
			gpu.device->GetRaytracingAccelerationStructurePrebuildInfo(&d.Inputs, &info);
			b.shape = buffer(info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, true);
			b.scratch = buffer(std::max(info.ScratchDataSizeInBytes, info.UpdateScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
			gpu.held += b.shape.size + b.scratch.size;
			if (!b.shape.gpu || !b.scratch.gpu) { b.used = 0; b.shape = {}; continue; }
			b.bent = 0;
		}
		// A shape that was corrected many times is poor, it is made anew; not for all in one frame
		if (b.bent && (b.bent + u32(b.slot)) % 90)
		{
			d.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
			d.SourceAccelerationStructureData = b.shape.at();
		}
		++b.bent;
		d.DestAccelerationStructureData = b.shape.at();
		d.ScratchAccelerationStructureData = b.scratch.at();
		l->BuildRaytracingAccelerationStructure(&d, 0, nullptr);
	}
	barrier();
}

void forgetBodies()
{
	for (auto& b : bodies) if (b.second.slot >= 0) freeSlots.push_back(u32(b.second.slot));
	for (auto& m : meshes) if (m.second->slot >= 0) freeSlots.push_back(u32(m.second->slot));
	bodies.clear();
	meshes.clear();
	met.clear();
	living = false;
}
