#include "stdafx.h"
#include "GammaHaze.h"
#include "../../xrEngine/environment.h"
#include "../../xrCore/GammaWorld.h"
#include <atomic>
#include <future>

namespace GammaHaze
{
namespace
{
constexpr float Darkest = .45f, Brightest = .9f; // of the sky above the horizon
constexpr float Drawn = 1.75f; // the sky shader of GAMMA
constexpr u32 Side = 64, Delay = 4;

struct Sky
{
	std::future<ID3D11Resource*> read;
	Fvector colour = {0, 0, 0};
	bool ready = false;
};

xr_map<shared_str, Sky*> skies;
ID3D11Texture2D* pixels[Delay] = {};
u32 taken = 0;
float current = 1.f, trust = 0.f;

float brightness(const Fvector& c) { return c.x * .3f + c.y * .59f + c.z * .11f; }

ID3D11Resource* load(std::string path)
{
	IReader* file = FS.r_open(path.c_str());
	if (!file) return nullptr;
	D3DX11_IMAGE_LOAD_INFO info;
	info.Width = info.Height = Side;
	info.MipLevels = 1;
	info.Usage = D3D11_USAGE_STAGING;
	info.BindFlags = 0;
	info.CpuAccessFlags = D3D11_CPU_ACCESS_READ;
	info.MiscFlags = 0;
	info.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	info.Filter = D3DX11_FILTER_BOX;
	ID3D11Resource* picture = nullptr;
	if (FAILED(D3DX11CreateTextureFromMemory(HW.pDevice, file->pointer(), file->length(), &info, nullptr, &picture, nullptr)))
		picture = nullptr;
	FS.r_close(file);
	return picture;
}

void measure(Sky& sky, ID3D11Resource* picture)
{
	sky.ready = true;
	if (!picture) return;
	D3D11_TEXTURE2D_DESC desc;
	((ID3D11Texture2D*)picture)->GetDesc(&desc);
	if (desc.ArraySize == 6 && desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM)
	{
		u32 count = 0;
		// Four sides, the strip above the horizon.
		for (u32 face : {0, 1, 4, 5})
		{
			D3D11_MAPPED_SUBRESOURCE map;
			if (FAILED(HW.pContext->Map(picture, face * desc.MipLevels, D3D11_MAP_READ, 0, &map))) continue;
			for (u32 y = desc.Height * 3 / 8; y < desc.Height / 2; ++y)
				for (u32 x = 0; x < desc.Width; ++x, ++count)
				{
					const u8* p = (const u8*)map.pData + y * map.RowPitch + x * 4;
					sky.colour.add(Fvector().set(p[0], p[1], p[2]));
				}
			HW.pContext->Unmap(picture, face * desc.MipLevels);
		}
		if (count) sky.colour.div(count * 255.f);
	}
	_RELEASE(picture);
}

const Sky* find(const shared_str& name)
{
	if (!name.size()) return nullptr;
	auto it = skies.find(name);
	if (it == skies.end())
	{
		it = skies.insert(mk_pair(name, xr_new<Sky>())).first;
		string_path path;
		if (FS.exist(path, "$game_textures$", *name, ".dds"))
			it->second->read = std::async(std::launch::async, load, std::string(path));
		else it->second->ready = true;
	}
	Sky& sky = *it->second;
	if (!sky.ready && sky.read.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		measure(sky, sky.read.get());
		Msg("* GRE haze: sky %s %.2f %.2f %.2f", *name, sky.colour.x, sky.colour.y, sky.colour.z);
	}
	return sky.ready ? &sky : nullptr;
}
}

void exposure(ID3DBaseTexture* pixel)
{
	if (!GammaWorld::active() || !pixel) return;
	if (!pixels[0])
	{
		D3D11_TEXTURE2D_DESC desc;
		((ID3D11Texture2D*)pixel)->GetDesc(&desc);
		if (desc.Format != DXGI_FORMAT_R32_FLOAT || desc.Width != 1) return;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = desc.MiscFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		for (auto& p : pixels)
			if (FAILED(HW.pDevice->CreateTexture2D(&desc, nullptr, &p))) return;
	}
	// The oldest copy is ready by now, a frame never waits for it.
	ID3D11Texture2D* old = pixels[taken % Delay];
	D3D11_MAPPED_SUBRESOURCE map;
	if (taken >= Delay && SUCCEEDED(HW.pContext->Map(old, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map)))
	{
		const float value = *(const float*)map.pData;
		HW.pContext->Unmap(old, 0);
		if (_valid(value) && value > .01f) current = value;
	}
	HW.pContext->CopyResource(old, pixel);
	++taken;
}

float exposure() { return current; }

void adjust(CEnvironment& env)
{
	if (!GammaWorld::active() || !env.Current[0] || !env.Current[1] || taken <= Delay) return;
	const Sky* a = find(env.Current[0]->sky_texture_name);
	const Sky* b = find(env.Current[1]->sky_texture_name);
	const bool known = a && b;
	trust = known ? _min(trust + Device.fTimeDelta, 1.f) : 0.f;
	if (!known) return;
	auto& now = *env.CurrentEnv;
	Fvector sky;
	sky.lerp(a->colour, b->colour, now.weight);
	sky.mul(now.sky_color).mul(Drawn / current);
	const float light = brightness(sky), haze = brightness(now.fog_color);
	if (light < .005f) return;
	Fvector to = now.fog_color;
	if (haze < light * Darkest) to.mad(sky, Darkest - haze / light);
	else if (haze > light * Brightest) to.mul(light * Brightest / haze);
	static u32 told = 0;
	if (Device.dwTimeGlobal - told > 5000)
	{
		told = Device.dwTimeGlobal;
		Msg("* GRE haze: exposure %.2f, sky %.3f, haze %.3f -> %.3f", current, light, haze, brightness(to));
	}
	now.fog_color.lerp(Fvector(now.fog_color), to, trust);
}

void close()
{
	for (auto& p : pixels) _RELEASE(p);
	for (auto& s : skies)
	{
		if (s.second->read.valid())
		{
			ID3D11Resource* picture = s.second->read.get();
			_RELEASE(picture);
		}
		xr_delete(s.second);
	}
	skies.clear();
	taken = 0;
	trust = 0.f;
}
}
