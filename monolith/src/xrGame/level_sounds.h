//---------------------------------------------------------------------------
#ifndef LevelSoundsH
#define LevelSoundsH
#pragma once

struct SStaticSound
{
	ref_sound m_Source;
	Ivector2 m_ActiveTime;
	Ivector2 m_PlayTime;
	Ivector2 m_PauseTime;
	u32 m_NextTime;
	u32 m_StopTime;
	Fvector m_Position;
	float m_Volume;
	float m_Freq;
public:
	void Load(IReader& F);
	void Update(u32 gt, u32 rt);
};

// music interface
struct SMusicTrack
{
#ifdef DEBUG
	shared_str		m_DbgName;
#endif
	ref_sound m_SourceStereo;
	Ivector2 m_ActiveTime;
	Ivector2 m_PauseTime;
	float m_Volume;
public:
	void Load(LPCSTR fn, LPCSTR params);
	BOOL in(u32 game_time);
	BOOL IsPlaying();
	void Play();
	void Stop();
	void SetVolume(float volume);
};

class CLevelSoundManager
{
	DEFINE_VECTOR(SStaticSound, StaticSoundsVec, StaticSoundsVecIt);
	StaticSoundsVec m_StaticSounds;
	DEFINE_VECTOR(SMusicTrack, MusicTrackVec, MusicTrackVecIt);
	MusicTrackVec m_MusicTracks;
public:
	bool silence(const Fvector& p); // the sound of the built level at this place, asked by the editor
private:
	U32Vec m_PlayedMusicIndices; //Already played music array
	u32 m_NextTrackTime;
	int m_CurrentTrack;
	shared_str m_Music; // the list that is read
	void read_music(LPCSTR place);
public:
	CLevelSoundManager();
	void Load();
	void Unload();
	void __stdcall Update();
};

#endif
