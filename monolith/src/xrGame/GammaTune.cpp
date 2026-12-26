// The player's own music, straight from a file on the disk: anything Windows itself can play.
// Stands apart from the game's common header, which asks for a Windows too old to know this player.
#undef WINVER
#undef _WIN32_WINNT
#undef NTDDI_VERSION
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <mfplay.h>
#include "GammaTune.h"
#pragma comment(lib, "mfplay.lib")

namespace
{
IMFPMediaPlayer* player = nullptr;
}
long gamma_tune::open(const char* path)
{
	stop();
	wchar_t wide[MAX_PATH];
	if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, MAX_PATH)) return E_INVALIDARG;
	const HRESULT hr = MFPCreateMediaPlayer(wide, FALSE, MFP_OPTION_FREE_THREADED_CALLBACK, nullptr, nullptr, &player);
	if (FAILED(hr)) player = nullptr;
	return hr;
}
void gamma_tune::volume(float v)
{
	if (player) player->SetVolume(v < 0 ? 0 : v > 1 ? 1 : v);
}
void gamma_tune::pause(bool on)
{
	if (player) on ? player->Pause() : player->Play();
}
bool gamma_tune::ended()
{
	MFP_MEDIAPLAYER_STATE s = MFP_MEDIAPLAYER_STATE_EMPTY;
	if (player) player->GetState(&s);
	return s == MFP_MEDIAPLAYER_STATE_EMPTY || s == MFP_MEDIAPLAYER_STATE_STOPPED || s == MFP_MEDIAPLAYER_STATE_SHUTDOWN;
}
void gamma_tune::stop()
{
	if (!player) return;
	player->Shutdown();
	player->Release();
	player = nullptr;
}
