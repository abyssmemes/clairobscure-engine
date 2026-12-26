#include "stdafx.h"
#pragma hdrstop
#include "GammaFilm.h"
#include "GammaTextures.h"
#include "../../xrCore/GammaFilm.h"
#include "../../xrCore/GammaWork.h"
// The writer of films came with Windows 7.
#undef WINVER
#define WINVER 0x0601
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace GammaFilmR4
{
namespace
{
constexpr u32 Ring = 3, Voice = 48000;
IMFSinkWriter* writer = nullptr;
DWORD picture = 0, voice = 0;
ID3D11Texture2D* copies[Ring] = {};
u32 wide = 0, high = 0, taken = 0, written = 0;
u64 heard = 0;
bool ten = false; // the screen keeps ten bits for a colour
CTimer spent;
string_path still = "";

LONGLONG moment(u64 n, u32 rate) { return LONGLONG(n * 10000000ull / rate); }

bool ok(HRESULT result, LPCSTR what)
{
	if (FAILED(result)) Msg("! GRE film: %s, %X", what, result);
	return SUCCEEDED(result);
}

bool open(LPCSTR file, int megabits)
{
	wchar_t path[MAX_PATH];
	string_path name;
	xr_strcpy(name, file);
	GammaLetters::path(name, sizeof(name));
	MultiByteToWideChar(CP_UTF8, 0, name, -1, path, MAX_PATH);
	const u32 rate = GammaFilm::rate;
	IMFAttributes* wish = nullptr;
	IMFMediaType *to = nullptr, *from = nullptr;
	bool good = ok(MFStartup(MF_VERSION), "no Media Foundation") && ok(MFCreateAttributes(&wish, 1), "attributes");
	if (good) wish->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
	good = good && ok(MFCreateSinkWriterFromURL(path, nullptr, wish, &writer), "the file cannot be written") &&
		ok(MFCreateMediaType(&to), "type") && ok(MFCreateMediaType(&from), "type");
	if (good)
	{
		for (IMFMediaType* t : {to, from})
		{
			t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
			t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
			t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
			t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
			t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
			t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
			MFSetAttributeSize(t, MF_MT_FRAME_SIZE, wide, high);
			MFSetAttributeRatio(t, MF_MT_FRAME_RATE, rate, 1);
			MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
		}
		to->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
		to->SetUINT32(MF_MT_AVG_BITRATE, megabits * 1000000);
		to->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
		from->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
		from->SetUINT32(MF_MT_DEFAULT_STRIDE, wide);
		good = ok(writer->AddStream(to, &picture), "no H.264") && ok(writer->SetInputMediaType(picture, from, nullptr), "no H.264 of this size");
	}
	_RELEASE(to);
	_RELEASE(from);
	if (good && GammaFilm::sound && ok(MFCreateMediaType(&to), "type") && ok(MFCreateMediaType(&from), "type"))
	{
		for (IMFMediaType* t : {to, from})
		{
			t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
			t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
			t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, Voice);
			t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
		}
		to->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
		to->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
		from->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
		from->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
		from->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Voice * 4);
		good = ok(writer->AddStream(to, &voice), "no AAC") && ok(writer->SetInputMediaType(voice, from, nullptr), "no AAC of this kind");
	}
	_RELEASE(to);
	_RELEASE(from);
	_RELEASE(wish);
	return good && ok(writer->BeginWriting(), "the film does not begin");
}

bool put(DWORD stream, IMFMediaBuffer* buffer, LONGLONG at, LONGLONG lasts)
{
	IMFSample* sample = nullptr;
	bool good = ok(MFCreateSample(&sample), "sample");
	if (good)
	{
		sample->AddBuffer(buffer);
		sample->SetSampleTime(at);
		sample->SetSampleDuration(lasts);
		good = ok(writer->WriteSample(stream, sample), "a frame is not written");
	}
	_RELEASE(sample);
	return good;
}

// Colours of the screen to the brightness of every point and the tint of every four.
void convert(const u8* from, u32 pitch, u8* to)
{
	const u32 parts = 16;
	const int shift = ten ? 2 : 0;
	GammaWork::parallel(parts, [&](u32 part)
	{
		const u32 first = high / 2 * part / parts, last = high / 2 * (part + 1) / parts;
		for (u32 pair = first; pair < last; ++pair)
		{
			const u32* a = (const u32*)(from + size_t(pair) * 2 * pitch);
			const u32* b = (const u32*)(from + (size_t(pair) * 2 + 1) * pitch);
			u8* top = to + size_t(pair) * 2 * wide;
			u8* low = top + wide;
			u8* tint = to + size_t(high) * wide + size_t(pair) * wide;
			const auto split = [&](u32 c, int& r, int& g, int& b)
			{
				if (ten) r = c & 1023, g = c >> 10 & 1023, b = c >> 20 & 1023;
				else r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255;
			};
			const auto light = [&](int r, int g, int b) { return u8((r * 11966 + g * 40254 + b * 4064 + (16 << (16 + shift)) + (32768 << shift)) >> (16 + shift)); };
			for (u32 x = 0; x < wide; x += 2)
			{
				int r[4], g[4], l[4];
				split(a[x], r[0], g[0], l[0]);
				split(a[x + 1], r[1], g[1], l[1]);
				split(b[x], r[2], g[2], l[2]);
				split(b[x + 1], r[3], g[3], l[3]);
				top[x] = light(r[0], g[0], l[0]);
				top[x + 1] = light(r[1], g[1], l[1]);
				low[x] = light(r[2], g[2], l[2]);
				low[x + 1] = light(r[3], g[3], l[3]);
				const int R = r[0] + r[1] + r[2] + r[3], G = g[0] + g[1] + g[2] + g[3], B = l[0] + l[1] + l[2] + l[3];
				const int half = 32768 << (shift + 2), middle = 128 << (18 + shift);
				tint[x] = u8((-R * 6596 - G * 22188 + B * 28784 + middle + half) >> (18 + shift));
				tint[x + 1] = u8((R * 28784 - G * 26145 - B * 2639 + middle + half) >> (18 + shift));
			}
		}
	});
}

bool write(ID3D11Texture2D* copy)
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (!ok(HW.pContext->Map(copy, 0, D3D11_MAP_READ, 0, &map), "the picture is not read")) return false;
	const u32 size = wide * high * 3 / 2;
	IMFMediaBuffer* buffer = nullptr;
	bool good = ok(MFCreateMemoryBuffer(size, &buffer), "memory");
	if (good)
	{
		BYTE* to = nullptr;
		buffer->Lock(&to, nullptr, nullptr);
		convert((const u8*)map.pData, map.RowPitch, to);
		buffer->Unlock();
		buffer->SetCurrentLength(size);
	}
	HW.pContext->Unmap(copy, 0);
	const u32 rate = GammaFilm::rate;
	good = good && put(picture, buffer, moment(written, rate), moment(written + 1, rate) - moment(written, rate));
	_RELEASE(buffer);
	++written;
	return good;
}

bool hear()
{
	if (!GammaFilm::sound) return true;
	const u64 due = u64(taken) * Voice / GammaFilm::rate;
	const u32 samples = u32(due - heard);
	if (!samples) return true;
	IMFMediaBuffer* buffer = nullptr;
	if (!ok(MFCreateMemoryBuffer(samples * 4, &buffer), "memory")) return false;
	BYTE* to = nullptr;
	buffer->Lock(&to, nullptr, nullptr);
	GammaFilm::sound((short*)to, samples);
	buffer->Unlock();
	buffer->SetCurrentLength(samples * 4);
	const bool good = put(voice, buffer, moment(heard, Voice), moment(due, Voice) - moment(heard, Voice));
	_RELEASE(buffer);
	heard = due;
	return good;
}

void clean()
{
	for (auto& c : copies) _RELEASE(c);
	_RELEASE(writer);
	GammaFilm::end();
}
}

void start(LPCSTR file, int rate, int megabits)
{
	if (writer) return;
	ID3D11Texture2D* screen = nullptr;
	if (FAILED(HW.m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&screen))) return;
	D3D11_TEXTURE2D_DESC desc;
	screen->GetDesc(&desc);
	_RELEASE(screen);
	wide = desc.Width & ~1u;
	high = desc.Height & ~1u;
	ten = desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
	if (!ten && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || desc.SampleDesc.Count > 1)
	{
		Msg("! GRE film: a screen of format %u cannot be filmed", desc.Format);
		return;
	}
	desc.BindFlags = desc.MiscFlags = 0;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	desc.MipLevels = 1;
	bool good = true;
	for (auto& c : copies) good = good && SUCCEEDED(HW.pDevice->CreateTexture2D(&desc, nullptr, &c));
	GammaFilm::begin(rate);
	taken = written = 0;
	heard = 0;
	spent.Start();
	if (!good || !open(file, megabits)) return clean();
	Msg("* GRE film: %s, %ux%u, %d frames a second", file, wide, high, rate);
}

void stop()
{
	if (!writer) return;
	while (written < taken && write(copies[written % Ring])) {}
	ok(writer->Finalize(), "the film is not finished");
	Msg("* GRE film: %u frames, %.1f s of film in %.0f s", written, float(written) / GammaFilm::rate, spent.GetElapsed_sec());
	clean();
}

void savePicture(ID3D11Texture2D* screen)
{
	// The fourth channel of the screen holds anything, a picture file would take it for see-through.
	D3D11_TEXTURE2D_DESC desc;
	screen->GetDesc(&desc);
	const bool deep = desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = desc.MiscFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
	ID3D11Texture2D *copy = nullptr, *whole = nullptr;
	D3D11_MAPPED_SUBRESOURCE map;
	if (ok(HW.pDevice->CreateTexture2D(&desc, nullptr, &copy), "no picture"))
	{
		HW.pContext->CopyResource(copy, screen);
		if (SUCCEEDED(HW.pContext->Map(copy, 0, D3D11_MAP_READ_WRITE, 0, &map)))
		{
			for (u32 y = 0; y < desc.Height; ++y)
			{
				u32* line = (u32*)((u8*)map.pData + size_t(y) * map.RowPitch);
				for (u32 x = 0; x < desc.Width; ++x)
				{
					const u32 c = line[x];
					line[x] = (deep ? (c >> 2 & 255) | (c >> 12 & 255) << 8 | (c >> 22 & 255) << 16 : c) | 0xff000000;
				}
			}
			desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.Usage = D3D11_USAGE_DEFAULT;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			desc.CPUAccessFlags = 0;
			D3D11_SUBRESOURCE_DATA data = {map.pData, map.RowPitch, 0};
			if (ok(HW.pDevice->CreateTexture2D(&desc, &data, &whole), "no picture"))
				ok(D3DX11SaveTextureToFile(HW.pContext, whole, strstr(still, ".png") ? D3DX11_IFF_PNG : D3DX11_IFF_JPG, still), "no picture");
			HW.pContext->Unmap(copy, 0);
		}
	}
	_RELEASE(whole);
	_RELEASE(copy);
}

void shot(LPCSTR file)
{
	xr_strcpy(still, file);
	GammaLetters::path(still, sizeof(still));
}

void frame()
{
	if (still[0])
	{
		ID3D11Texture2D* screen = nullptr;
		if (SUCCEEDED(HW.m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&screen))) savePicture(screen);
		_RELEASE(screen);
		still[0] = 0;
	}
	if (GammaFilm::patient) GammaTextures::catchUp(250);
	if (!writer) return;
	if (taken - written == Ring && !write(copies[written % Ring])) return clean();
	ID3D11Texture2D* screen = nullptr;
	if (FAILED(HW.m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&screen))) return;
	HW.pContext->CopyResource(copies[taken % Ring], screen);
	_RELEASE(screen);
	++taken;
	if (!hear()) clean();
}
}
