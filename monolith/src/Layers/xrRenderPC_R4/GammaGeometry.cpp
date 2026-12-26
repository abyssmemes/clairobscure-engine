#include "stdafx.h"
#pragma hdrstop
#include "GammaGeometry.h"
#include "GammaFrameLog.h"
#include "GammaTextures.h"
#include "GammaMemory.h"
#include "../xrRenderDX10/dx10BufferUtils.h"
#include "../xrRender/FProgressive.h"
#include "../xrRender/FTreeVisual.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/environment.h"
#include "../../xrEngine/xrLevel.h"
#include <algorithm>
#include <array>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

namespace GammaGeometry
{
int enabled = 1;

namespace
{
constexpr float Cell = 128.f; // side of the square whose meshes share a chunk
constexpr u32 ChunkBytes = 1024 * 1024;
constexpr float Near = 260.f; // kept on every side so that a quick turn is not empty
constexpr u32 Plenty = 1200, Scarce = 600; // MB of the card; with plenty the whole circle is kept, not only the view
constexpr float FastNear = 220.f; // the same for the simple copies that throw shadows
constexpr float Behind = 90.f; // what is out of view waits as if it were that much farther
constexpr float TextureView = 420.f; // textures are prepared this far in the view, and less by Behind elsewhere
constexpr float TextureNear = 40.f; // and in full size this far
constexpr u32 Readers = 2;
constexpr float TreeNear = 130.f; // farther trees are flat pictures
constexpr float TreeFar = 500.f; // but large ones only from here, they are read when there is plenty of memory
constexpr float Margin = 0.45f; // radians added on each side of the view
constexpr u32 Hold = 30000; // ms without a look before the chunk is released
constexpr u32 Ahead = 48; // chunks given to the reader at once
constexpr float Patience = 3.f; // ms per frame the picture may wait for far chunks
constexpr float MustSee = 50.f; // closer chunks are always waited for

struct Source
{
	u32 offset, count, stride;
	u32 file; // which location
};

struct Piece // a part of the file that goes into a chunk
{
	u32 offset, size;
	u32 file;
	u32 at; // place in the chunk
	u32 base; // added to the indices
};

struct Plan
{
	bool alternative = false, trees = false;
	u32 format = 0, stride = 0;
	u32 vertexBytes = 0, indexBytes = 0;
	std::vector<Piece> vertices, indices;
	std::vector<Fsphere> places;
	std::vector<ref_shader> shaders;
	std::vector<RayPart> parts;
	std::vector<Fsphere> partPlaces;
	Fbox box;
	u32 textured = 0; // when its textures were asked for
	GammaChunk chunk;
};

struct Mesh
{
	IRender_Mesh* mesh;
	ref_shader shader;
	Fsphere place;
	u32 vertices, indices;
	bool alternative, tree;
	dxRender_Visual* owner;
};

// Large reads asked from the disk all at once. A mapped file comes page by page, ten times slower.
struct DirectFile
{
	HANDLE file = INVALID_HANDLE_VALUE;
	u32 start[2]{}; // of the indices and of the vertices

	struct Part
	{
		u32 from, size;
		u8* to;
	};

	bool read(std::vector<Part>& parts, std::vector<u8>& scratch) const
	{
		constexpr u32 Gap = 64 * 1024, Most = 1024 * 1024, Together = 16;
		std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.from < b.from; });
		struct Run
		{
			u32 from, end, first, last, at;
		};
		std::vector<Run> runs;
		u32 total = 0;
		for (u32 i = 0; i < parts.size(); ++i)
		{
			const Part& p = parts[i];
			if (runs.empty() || p.from > runs.back().end + Gap || std::max(p.from + p.size, runs.back().end) - runs.back().from > Most)
				runs.push_back({p.from, p.from + p.size, i, i + 1, 0});
			else
			{
				runs.back().end = std::max(runs.back().end, p.from + p.size);
				runs.back().last = i + 1;
			}
		}
		for (auto& r : runs)
		{
			r.at = total;
			total += r.end - r.from;
		}
		scratch.resize(total);
		struct Asked
		{
			OVERLAPPED o{};
			Asked() { o.hEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr); }
			~Asked() { CloseHandle(o.hEvent); }
		};
		thread_local Asked asked[Together];
		bool ok = true;
		for (u32 begin = 0; begin < runs.size(); begin += Together)
		{
			const u32 end = std::min(begin + Together, u32(runs.size()));
			bool pending[Together]{};
			for (u32 i = begin; i < end; ++i)
			{
				OVERLAPPED& o = asked[i - begin].o;
				o.Offset = runs[i].from;
				o.OffsetHigh = 0;
				pending[i - begin] = ReadFile(file, scratch.data() + runs[i].at, runs[i].end - runs[i].from, nullptr, &o)
					|| GetLastError() == ERROR_IO_PENDING;
			}
			// Every answer is waited for: the disk writes into this memory until then.
			for (u32 i = begin; i < end; ++i)
			{
				DWORD got = 0;
				if (!pending[i - begin] || !GetOverlappedResult(file, &asked[i - begin].o, &got, TRUE) || got != runs[i].end - runs[i].from) ok = false;
			}
		}
		if (!ok) return false;
		for (const auto& r : runs)
			for (u32 i = r.first; i < r.last; ++i) CopyMemory(parts[i].to, scratch.data() + r.at + (parts[i].from - r.from), parts[i].size);
		return true;
	}
};

struct Files
{
	CStreamReader* file[2]{};
	CStreamReader* vertices[2]{};
	CStreamReader* indices[2]{};
	DirectFile direct[2];

	void open(int i, LPCSTR folder, LPCSTR name)
	{
		file[i] = FS.rs_open(folder, name);
		R_ASSERT2(file[i], name);
		vertices[i] = file[i]->open_chunk(fsL_VB);
		indices[i] = file[i]->open_chunk(fsL_IB);
		R_ASSERT2(vertices[i] && indices[i], name);
		string_path path;
		static const bool old = getenv("GRE_OLDREAD") != nullptr;
		const auto* desc = FS.exist(path, folder, name);
		if (!desc || old) return;
		const bool packed = desc->vfs != 0xffffffff;
		const char* disk = packed ? *FS.m_archives[desc->vfs].path : desc->real ? desc->real : path;
		const u32 from = packed ? desc->ptr : 0;
		direct[i].file = CreateFile(disk, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
		if (direct[i].file == INVALID_HANDLE_VALUE) return;
		file[i]->find_chunk(fsL_IB);
		direct[i].start[0] = from + u32(file[i]->tell());
		file[i]->find_chunk(fsL_VB);
		direct[i].start[1] = from + u32(file[i]->tell());
	}

	void close()
	{
		for (int i = 0; i < 2; ++i)
		{
			if (vertices[i]) vertices[i]->close();
			if (indices[i]) indices[i]->close();
			if (file[i]) FS.r_close(file[i]);
			if (direct[i].file != INVALID_HANDLE_VALUE) CloseHandle(direct[i].file);
			direct[i] = {};
			vertices[i] = indices[i] = file[i] = nullptr;
		}
	}
};

std::vector<Source> sources[2][2]; // [alternative][vertices]
std::vector<Mesh> meshes;
std::vector<std::unique_ptr<Plan>> plans;
std::vector<Files> readerFiles[Readers + 1], mainFiles; // the last one is for the rays
std::vector<RayTree> rayed; // of every location
std::vector<Fvector> shifts; // place of every location
std::vector<u8> mainScratch;

std::thread reader[Readers];
std::mutex guard;
std::condition_variable wake;
std::vector<Plan*> queue; // the most needed chunk is the last
std::vector<Plan*> done;
bool stopping = false, running = false;

u32 unforeseen = 0;
u32 turn = 0, waited = 0, waitedPeriod = 0, missed = 0, released = 0, loaded = 0;
float waitedMs = 0, waitedMsPeriod = 0, worstMs = 0;
u64 totalBytes = 0, residentBytes = 0, peakBytes = 0;
u32 reported = 0, frame = 0;

std::atomic<u32> readMs{0}, readBytes{0}; // microseconds of the readers since the last report
u32 lateFrom = 0, lateLast = 0, lateFrames = 0; // the picture lacks something

u32 bytes(const Plan& p) { return p.vertexBytes + p.indexBytes; }

void fill(const Plan& p, std::vector<Files>& files, std::vector<u8>& scratch, bool vertices)
{
	const int a = p.alternative;
	const std::vector<Piece>& pieces = vertices ? p.vertices : p.indices;
	const u32 size = vertices ? p.vertexBytes : p.indexBytes;
	{
		scratch.resize(size);
		// The pieces of one location stand together.
		thread_local std::vector<DirectFile::Part> parts;
		thread_local std::vector<u8> raw;
		std::vector<bool> got(pieces.size());
		for (u32 i = 0; i < pieces.size(); ++i)
		{
			const auto& direct = files[pieces[i].file].direct[a];
			if (got[i] || direct.file == INVALID_HANDLE_VALUE) continue;
			parts.clear();
			for (u32 j = i; j < pieces.size(); ++j)
				if (pieces[j].file == pieces[i].file) parts.push_back({direct.start[vertices] + pieces[j].offset, pieces[j].size, scratch.data() + pieces[j].at});
			if (!direct.read(parts, raw)) continue;
			for (u32 j = i; j < pieces.size(); ++j) if (pieces[j].file == pieces[i].file) got[j] = true;
		}
		for (u32 index = 0; index < pieces.size(); ++index)
		{
			const auto& piece = pieces[index];
			const u32 at = piece.at;
			if (!got[index])
			{
				CStreamReader* from = vertices ? files[piece.file].vertices[a] : files[piece.file].indices[a];
				from->seek(int(piece.offset));
				from->r(scratch.data() + at, piece.size);
			}
			// Trees have a transform of their own.
			if (vertices && !p.trees && GammaWorld::active())
			{
				const Fvector& shift = shifts[piece.file];
				for (u32 v = at; v < at + piece.size; v += p.stride) ((Fvector*)(scratch.data() + v))->add(shift);
			}
			if (!vertices && piece.base)
				for (u16 *i = (u16*)(scratch.data() + at), *end = i + piece.size / 2; i != end; ++i) *i = u16(*i + piece.base);
		}
	}
}

bool read(Plan& p, std::vector<Files>& files, std::vector<u8>& scratch)
{
	fill(p, files, scratch, true);
	if (FAILED(dx10BufferUtils::CreateVertexBuffer(&p.chunk.vb, scratch.data(), p.vertexBytes))) return false;
	fill(p, files, scratch, false);
	if (FAILED(dx10BufferUtils::CreateIndexBuffer(&p.chunk.ib, scratch.data(), p.indexBytes)))
	{
		_RELEASE(p.chunk.vb);
		return false;
	}
	return true;
}

void work(u32 index)
{
	std::vector<u8> scratch;
	std::unique_lock<std::mutex> lock(guard);
	for (;;)
	{
		wake.wait(lock, [] { return stopping || !queue.empty(); });
		if (stopping) return;
		Plan* p = queue.back();
		queue.pop_back();
		int expected = GammaChunk::Queued;
		if (!p->chunk.state.compare_exchange_strong(expected, GammaChunk::Loading)) continue;
		lock.unlock();
		const u64 from = CPU::QPC();
		const bool ok = read(*p, readerFiles[index], scratch);
		readMs += u32(float(CPU::QPC() - from) * 1e6f / float(CPU::qpc_freq));
		readBytes += bytes(*p);
		lock.lock();
		if (!ok) p->chunk.state = GammaChunk::Failed;
		done.push_back(p);
		wake.notify_all();
	}
}

void publish(Plan& p)
{
	if (p.chunk.state == GammaChunk::Failed) return;
	const auto& format = p.alternative ? RImplementation.xDC[p.format] : RImplementation.nDC[p.format];
	p.chunk.geom.create(const_cast<D3DVERTEXELEMENT9*>(format.begin()), p.chunk.vb, p.chunk.ib);
	p.chunk.state = GammaChunk::Ready;
	residentBytes += bytes(p);
	peakBytes = std::max(peakBytes, residentBytes);
	++loaded;
}

void collect()
{
	std::vector<Plan*> ready;
	{
		std::lock_guard<std::mutex> lock(guard);
		ready.swap(done);
	}
	for (Plan* p : ready) publish(*p);
}

void release(Plan& p)
{
	p.chunk.geom.destroy();
	_RELEASE(p.chunk.vb);
	_RELEASE(p.chunk.ib);
	p.chunk.state = GammaChunk::Empty;
	residentBytes -= bytes(p);
	++released;
}

float distance(const Fbox& box, const Fvector& eye)
{
	Fvector d;
	d.x = std::max({box.min.x - eye.x, 0.f, eye.x - box.max.x});
	d.y = std::max({box.min.y - eye.y, 0.f, eye.y - box.max.y});
	d.z = std::max({box.min.z - eye.z, 0.f, eye.z - box.max.z});
	return d.magnitude();
}

struct View
{
	Fvector eye, look;
	float half, range, depth;
	float around; // kept behind the back
	float trees;
	float halfCos, halfSin;
};

// Distance to the nearest place of the chunk worth having, or a negative number.
float wanted(const Plan& p, const View& view)
{
	const float reach = p.alternative ? FastNear : p.trees ? view.trees : view.range;
	if (distance(p.box, view.eye) > reach) return -1.f;
	float best = -1.f;
	for (const auto& place : p.places)
	{
		Fvector to;
		to.sub(place.P, view.eye);
		const float centre = to.magnitude(), away = std::max(0.f, centre - place.R);
		if (away > reach || (best >= 0 && away >= best)) continue;
		// Specks are not drawn at that distance anyway.
		if (place.R < away * 0.008f) continue;
		float rank = away;
		if (away > MustSee && !p.alternative)
		{
			// No angles are taken here, thousands of places are looked over in each frame.
			static const float marginCos = cosf(Margin), marginSin = sinf(Margin);
			const float along = to.dotproduct(view.look), aside = _sqrt(std::max(0.f, centre * centre - along * along));
			// The far border of the view is flat, so its corners reach farther than its middle.
			if (along * marginCos - aside * marginSin - place.R > view.depth) continue;
			if (aside * view.halfCos - along * view.halfSin > place.R || along * view.halfCos + aside * view.halfSin < 0.f)
			{
				if (away > view.around) continue;
				rank += away > Near ? 3000.f : Behind;
			}
		}
		if (best < 0 || rank < best) best = rank;
	}
	return best;
}

// Full textures come before the camera turns to the meshes.
void textures(Plan& p, float away)
{
	for (auto& shader : p.shaders)
		for (auto& element : shader->E)
		{
			if (!element) continue;
			for (auto& pass : element->passes)
				if (pass->T) for (auto& t : *pass->T) if (t.second && t.second->stream)
				{
					GammaTextures::still(*t.second);
					if (away >= 0 && away < TextureView) GammaTextures::prepare(*t.second, away < TextureNear);
				}
		}
}
}

bool active() { return running; }

void open(LPCSTR folder, LPCSTR file, bool alternative)
{
	if (!running)
	{
		running = true;
		stopping = false;
		turn = waited = waitedPeriod = missed = released = loaded = 0;
		waitedMs = waitedMsPeriod = worstMs = 0;
		totalBytes = residentBytes = peakBytes = 0;
	}
	if (!alternative)
	{
		for (auto& f : readerFiles) f.emplace_back();
		mainFiles.emplace_back();
		shifts.push_back(GammaWorld::shift);
	}
	for (auto& f : readerFiles) f.back().open(alternative, folder, file);
	mainFiles.back().open(alternative, folder, file);
}

void buffer(bool alternative, bool vertices, u32 offset, u32 count, u32 stride)
{
	sources[alternative][vertices].push_back({offset, count, stride, u32(mainFiles.size() - 1)});
}

void add(IRender_Mesh* mesh, dxRender_Visual* owner, u32 vertices, u32 indices, bool alternative)
{
	const auto& base = RImplementation.base.buffers[alternative];
	meshes.push_back({mesh, owner->shader, owner->vis.sphere, base[1] + vertices, base[0] + indices, alternative,
		owner->Type == MT_TREE_ST || owner->Type == MT_TREE_PM, owner});
}

namespace
{
// What the rays have to know of a mesh: its finest shape and every place where it stands.
void teach(Plan& plan, const std::vector<u32>& users, u32 base)
{
	const Mesh& m = meshes[users[0]];
	RayPart part = {m.mesh->iBase, m.mesh->iCount, base, &*m.shader};
	if (m.tree)
	{
		const auto piece = static_cast<FTreeVisual*>(m.owner)->piece(1.f);
		part.first = piece.first;
		part.count = piece.triangles * 3;
		for (u32 i : users) rayed.push_back({&static_cast<FTreeVisual*>(meshes[i].owner)->place(), plan.chunk.plan, u32(plan.parts.size()), meshes[i].place.P, meshes[i].place.R});
	}
	else if (auto* p = dynamic_cast<FProgressive*>(m.owner))
	{
		FProgressive::Piece piece;
		p->piece(1.f, piece);
		part.first = piece.first;
		part.count = piece.triangles * 3;
	}
	plan.parts.push_back(part);
	plan.partPlaces.push_back(m.place);
}
}

u32 rayChunks() { return u32(plans.size()); }
const std::vector<RayTree>& rayTrees() { return rayed; }
bool rayChunk(u32 i, RayChunk& out)
{
	const Plan& p = *plans[i];
	if (p.alternative) return false;
	out = {p.trees, p.stride, p.vertexBytes, p.indexBytes, RImplementation.nDC[p.format].begin(), &p.parts, &p.partPlaces, p.box};
	return true;
}
bool rayRead(u32 i, std::vector<u8>& vertices, std::vector<u8>& indices)
{
	fill(*plans[i], readerFiles[Readers], vertices, true);
	fill(*plans[i], readerFiles[Readers], indices, false);
	return true;
}

void finish()
{
	// Trees of one kind use the same part of the file.
	struct Unit
	{
		u32 vertexCount = 0, indexCount = 0, first = 0;
		std::vector<u32> users;
	};
	using Key = std::array<u32, 5>;
	std::map<Key, Unit> units;
	for (u32 i = 0; i < meshes.size(); ++i)
	{
		const auto& m = meshes[i];
		auto& u = units[Key{u32(m.alternative), m.vertices, m.mesh->vBase, m.indices, m.mesh->iBase}];
		u.vertexCount = std::max(u.vertexCount, m.mesh->vCount);
		u.indexCount = std::max(u.indexCount, std::max(m.mesh->iCount, m.mesh->iSpan));
		if (u.users.empty()) u.first = i;
		u.users.push_back(i);
	}

	auto same = [](bool alternative, u32 a, u32 b)
	{
		auto& all = alternative ? RImplementation.xDC : RImplementation.nDC;
		return all[a].size() == all[b].size() &&
			!memcmp(all[a].begin(), all[b].begin(), all[a].size() * sizeof(D3DVERTEXELEMENT9));
	};
	// Meshes drawn with the same pass lie side by side, near ones together: what is seen of them goes in few calls.
	struct Place
	{
		int x, z;
		const void* pass;
		u32 near_by;
		const Unit* unit;
	};
	std::vector<Place> order;
	order.reserve(units.size());
	for (auto& [key, u] : units)
	{
		const auto& m = meshes[u.first];
		// Parts of one tree lie side by side in the file, so its order suits the trees.
		Place p = {0, 0, nullptr, 0, &u};
		if (!m.tree)
		{
			p.x = iFloor(m.place.P.x / Cell);
			p.z = iFloor(m.place.P.z / Cell);
			if (m.shader)
			{
				const auto& element = m.shader->E[m.alternative ? SE_R2_SHADOW : SE_R2_NORMAL_HQ];
				p.pass = element && !element->passes.empty() ? (const void*)element->passes[0]._get() : (const void*)m.shader._get();
			}
			const u32 x = u32((m.place.P.x / Cell - p.x) * 15.99f), z = u32((m.place.P.z / Cell - p.z) * 15.99f);
			for (u32 b = 0; b < 4; ++b) p.near_by |= (x >> b & 1) << (2 * b) | (z >> b & 1) << (2 * b + 1);
		}
		order.push_back(p);
	}
	std::stable_sort(order.begin(), order.end(), [](const Place& a, const Place& b)
	{
		return std::tie(a.x, a.z, a.pass, a.near_by) < std::tie(b.x, b.z, b.pass, b.near_by);
	});

	std::map<std::array<int, 5>, Plan*> current;
	for (const Place& place : order)
	{
		const Unit& u = *place.unit;
		const auto& m = meshes[u.first];
		u32 format = 0;
		while (!same(m.alternative, format, m.vertices)) ++format;
		const int x = place.x, z = place.z;
		auto& plan = current[{int(m.alternative), int(m.tree), int(format), x, z}];
		const auto& from = sources[m.alternative][1][m.vertices];
		const auto& fromIndices = sources[m.alternative][0][m.indices];
		R_ASSERT2(m.mesh->vBase + u.vertexCount <= from.count, "Level geometry: vertices outside the buffer");
		R_ASSERT2(m.mesh->iBase + u.indexCount <= fromIndices.count, "Level geometry: indices outside the buffer");
		const u32 size = u.vertexCount * from.stride + u.indexCount * 2;
		if (!plan || bytes(*plan) + size > ChunkBytes || (!m.tree && plan->vertexBytes / from.stride + u.vertexCount > 65535))
		{
			plans.push_back(std::make_unique<Plan>());
			plan = plans.back().get();
			plan->alternative = m.alternative;
			plan->trees = m.tree;
			plan->format = format;
			plan->stride = from.stride;
			plan->box.invalidate();
			plan->chunk.plan = u32(plans.size() - 1);
		}
		const u32 vBase = plan->vertexBytes / from.stride, iBase = plan->indexBytes / 2;
		plan->vertices.push_back({from.offset + m.mesh->vBase * from.stride, u.vertexCount * from.stride, from.file, plan->vertexBytes, 0});
		plan->indices.push_back({fromIndices.offset + m.mesh->iBase * 2, u.indexCount * 2, fromIndices.file, plan->indexBytes, m.tree ? 0 : vBase});
		plan->vertexBytes += u.vertexCount * from.stride;
		plan->indexBytes += u.indexCount * 2;
		for (u32 i : u.users)
		{
			auto& user = meshes[i];
			user.mesh->vBase = m.tree ? vBase : 0;
			user.mesh->iBase = iBase;
			user.mesh->chunk = &plan->chunk;
			plan->places.push_back(user.place);
			if (!plan->alternative && user.shader &&
				std::find(plan->shaders.begin(), plan->shaders.end(), user.shader) == plan->shaders.end())
				plan->shaders.push_back(user.shader);
			Fbox box;
			box.set(user.place.P, user.place.P);
			box.grow(user.place.R);
			plan->box.merge(box);
		}
		if (!m.alternative) teach(*plan, u.users, m.tree ? vBase : 0);
		totalBytes += size;
	}
	// The disk reads forward
	for (auto& p : plans)
		for (auto* pieces : {&p->vertices, &p->indices})
			std::sort(pieces->begin(), pieces->end(), [](const Piece& a, const Piece& b) { return std::tie(a.file, a.offset) < std::tie(b.file, b.offset); });
	u64 trees = 0;
	for (auto& p : plans) if (p->trees) trees += bytes(*p);
	Msg("* GRE geometry: %u meshes, %u different, %u chunks, %u MB on disk, of them trees %u MB", u32(meshes.size()),
		u32(units.size()), u32(plans.size()), u32(totalBytes >> 20), u32(trees >> 20));
	meshes.clear();
	meshes.shrink_to_fit();
	for (auto& a : sources) for (auto& b : a) b.clear();
	for (u32 i = 0; i < Readers; ++i) reader[i] = std::thread(work, i);
}

void close()
{
	if (!running) return;
	{
		std::lock_guard<std::mutex> lock(guard);
		stopping = true;
		queue.clear();
	}
	wake.notify_all();
	for (auto& r : reader) if (r.joinable()) r.join();
	done.clear();
	for (auto& p : plans)
	{
		p->chunk.geom.destroy();
		_RELEASE(p->chunk.vb);
		_RELEASE(p->chunk.ib);
	}
	plans.clear();
	meshes.clear();
	for (auto& a : sources) for (auto& b : a) b.clear();
	for (auto& all : readerFiles) for (auto& f : all) f.close();
	for (auto& f : mainFiles) f.close();
	for (auto& f : readerFiles) f.clear();
	mainFiles.clear();
	rayed.clear();
	shifts.clear();
	running = false;
}

SGeometry* demand(GammaChunk& chunk)
{
	chunk.used = Device.dwTimeContinual;
	if (chunk.state == GammaChunk::Ready) return &*chunk.geom;
	Plan& p = *plans[chunk.plan];
	if (chunk.state == GammaChunk::Failed) return nullptr;
	// The prediction was wrong: a jump of the camera or a slow disk. The picture waits only for what is close.
	const float away = distance(p.box, Device.vCameraPosition);
	if (!GammaFilm::patient && (away > MustSee || waitedMs > Patience))
	{
		++missed;
		int empty = GammaChunk::Empty;
		if (chunk.state.compare_exchange_strong(empty, GammaChunk::Queued))
		{
			if (GammaFrameLog::period > 0 && ++unforeseen < 6)
				Msg("GRE geometry: unforeseen %s chunk, %.0f m, size %.0f m", p.alternative ? "shadow" : p.trees ? "tree" : "plain",
					away, p.box.getradius());
			std::lock_guard<std::mutex> lock(guard);
			queue.push_back(&p);
			wake.notify_one();
		}
		return nullptr;
	}
	CTimer timer;
	timer.Start();
	int expected = GammaChunk::Empty;
	bool mine = chunk.state.compare_exchange_strong(expected, GammaChunk::Loading);
	if (!mine && expected == GammaChunk::Queued)
		mine = chunk.state.compare_exchange_strong(expected, GammaChunk::Loading);
	if (mine)
	{
		if (!read(p, mainFiles, mainScratch)) chunk.state = GammaChunk::Failed;
		publish(p);
	}
	else
	{
		{
			std::unique_lock<std::mutex> lock(guard);
			wake.wait(lock, [&] { return std::find(done.begin(), done.end(), &p) != done.end(); });
		}
		collect();
	}
	const float ms = timer.GetElapsed_sec() * 1000.f;
	++waited;
	++waitedPeriod;
	waitedMs += ms;
	waitedMsPeriod += ms;
	return chunk.state == GammaChunk::Ready ? &*chunk.geom : nullptr;
}

void update()
{
	if (!running || frame == Device.dwFrame) return;
	frame = Device.dwFrame;
	worstMs = std::max(worstMs, waitedMs);
	static u32 before = 0;
	if (GammaFrameLog::period > 0)
	{
		const u32 at = Device.dwTimeContinual;
		if (missed > before)
		{
			if (!lateFrom) lateFrom = at;
			lateLast = at;
			++lateFrames;
		}
		else if (lateFrom && at - lateLast > 700)
		{
			Msg("GRE geometry: the picture was not full for %u ms, %u frames", lateLast - lateFrom, lateFrames);
			lateFrom = lateFrames = 0;
		}
	}
	before = missed;
	waitedMs = 0;
	collect();

	const u32 now = Device.dwTimeContinual;
	View view;
	view.eye = Device.vCameraPosition;
	view.look = Device.vCameraDirection;
	const float vertical = tanf(deg2rad(Device.fFOV) * .5f);
	view.half = atanf(vertical * _sqrt(1.f + _sqr(1.f / Device.fASPECT))) + Margin;
	view.halfCos = cosf(view.half);
	view.halfSin = sinf(view.half);
	view.depth = g_pGamePersistent->Environment().CurrentEnv->far_plane + 20.f;
	view.range = view.depth / cosf(std::min(view.half - Margin, 1.2f));

	// A quarter of the chunks is looked over in each frame.
	static std::vector<std::pair<float, Plan*>> order;
	order.clear();
	turn = (turn + 1) & 3;
	// Most of the world is far away: such a chunk is left alone for a second, its plan is not even touched.
	static std::vector<u32> rest;
	static Fvector stood = {};
	static float ranged = 0;
	if (rest.size() != plans.size() || stood.distance_to_sqr(view.eye) > 400.f || _abs(ranged - view.range) > 20.f)
	{
		rest.assign(plans.size(), 0);
		ranged = view.range;
	}
	// Nothing to read for the view: then what is behind the back is read too, step by step.
	static float around = Near;
	static u32 calm = 0, asked = 0;
	if (stood.distance_to_sqr(view.eye) > 400.f) around = Near;
	if (now - asked > 250)
	{
		asked = now;
		const u32 spare = GammaMemory::spare();
		if (spare < Scarce) around = std::max(Near, around - 100.f);
		else if (spare > Plenty && calm >= 8) around = std::min(around + 100.f, std::max(Near, view.range));
	}
	view.around = around;
	view.trees = clampr(around, TreeNear, around > Near ? TreeFar : TreeNear);
	stood = view.eye;
	const float beyond = std::max(view.range, float(std::max(FastNear, TreeFar))) + 60.f;
	for (u32 i = turn; i < plans.size(); i += 4)
	{
		if (now < rest[i]) continue;
		Plan& p = *plans[i];
		const int state = p.chunk.state;
		if (state == GammaChunk::Empty && distance(p.box, view.eye) > beyond)
		{
			rest[i] = now + 1000;
			continue;
		}
		if (state == GammaChunk::Ready && !p.shaders.empty() && now - p.textured > (p.trees ? 2000u : 500u))
		{
			const float away = wanted(p, view);
			textures(p, away);
			p.textured = now;
		}
		if (state == GammaChunk::Ready && now - p.chunk.used < (p.trees ? 5000u : 1000u)) continue;
		if (state != GammaChunk::Ready && state != GammaChunk::Empty) continue;
		const float away = wanted(p, view);
		if (state == GammaChunk::Ready)
		{
			if (away >= 0) p.chunk.used = now;
			else if (now - p.chunk.used > Hold) release(p);
		}
		else if (away >= 0) order.push_back({away, &p});
	}
	calm = order.empty() ? calm + 1 : 0;
	if (!order.empty())
	{
		std::sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first > b.first; });
		std::lock_guard<std::mutex> lock(guard);
		const u32 room = queue.size() < Ahead ? Ahead - u32(queue.size()) : 0;
		const u32 take = std::min(room, u32(order.size()));
		for (u32 i = u32(order.size()) - take; i < order.size(); ++i)
		{
			auto& chunk = order[i].second->chunk;
			chunk.used = now;
			chunk.state = GammaChunk::Queued;
			queue.push_back(order[i].second);
		}
	}
	wake.notify_all();

	if (GammaFrameLog::period > 0 && now - reported >= u32(GammaFrameLog::period) * 1000)
	{
		reported = now;
		Msg("GRE geometry: %u of %u MB, peak %u, read %u, released %u, waited %u for %.1f ms, worst frame %.1f ms, missed %u, readers %u ms for %u kb",
			u32(residentBytes >> 20), u32(totalBytes >> 20), u32(peakBytes >> 20), loaded, released, waitedPeriod,
			waitedMsPeriod, worstMs, missed, readMs.exchange(0) / 1000, readBytes.exchange(0) >> 10);
		before = 0;
		loaded = released = waitedPeriod = missed = unforeseen = 0;
		waitedMsPeriod = worstMs = 0;
	}
}
}
