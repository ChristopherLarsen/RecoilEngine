/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SOUNDSOURCE_H
#define SOUNDSOURCE_H

#include <string>
#include <memory>

#include <al.h>

#include "System/Misc/NonCopyable.h"
#include "System/Misc/SpringTime.h"
#include "System/float3.h"

class IAudioChannel;
class SoundItem;
class MusicStream;

/**
 * @brief One soundsource which can play some sounds
 *
 * Construct some of them, and they can play SoundItems positioned anywhere in 3D-space for you.
 */
class CSoundSource
{
public:
	/// is ready after this
	CSoundSource();
	CSoundSource(CSoundSource&& src);
	CSoundSource(const CSoundSource& src) = delete;
	~CSoundSource();

	CSoundSource& operator = (CSoundSource&& src);
	CSoundSource& operator = (const CSoundSource& src) = delete;

	void Update();
	void Delete();

	void UpdateVolume();
	bool IsValid() const { return (id != 0); };
	bool PlaysOnce() const { return (!curStream && curPlayingItem.id != 0 && curPlayingItem.loopTime == 0); } // KT1: neither music nor a loop

	int GetCurrentPriority() const;
	bool IsPlaying(const bool checkOpenAl = false) const;
	void Stop();
	bool StopItem(size_t itemID, const IAudioChannel* channel);

	/// will stop a currently playing sound, if any
	void Play(IAudioChannel* channel, SoundItem* item, float3 pos, float3 velocity, float volume, bool relative = false);
	void PlayAsync(IAudioChannel* channel, size_t id, float3 pos, float3 velocity, float volume, float priority, bool relative = false);
	void PlayStream(IAudioChannel* channel, const std::string& file, float volume);
	void StreamStop();
	void StreamPause();
	float GetStreamTime();
	float GetStreamPlayTime();

	static void SetPitch(const float& newPitch) { globalPitch = newPitch; }

private:
	void swap(CSoundSource& other);

	struct AsyncSoundItemData {
		IAudioChannel* channel = nullptr;

		size_t id = 0;

		float3 position;
		float3 velocity;

		float volume = 1.0f;
		float priority = 0.0f;

		bool relative = false;
	};

	// light-weight SoundItem with only the data needed for playback
	struct SoundItemData {
		size_t id = 0;

		unsigned int loopTime = 0;
		int priority = 0;

		float rndGain = 0.0f;
		float rolloff = 0.0f;
		bool blast = false;
	};

private:
	// used to adjust the pitch to the GameSpeed (optional)
	static float globalPitch;


private:
	/// KT1 hook: SoundManager: the gain to play at, by the sound's distance from the listener (rr-050)
	float Gain() const;

	ALuint id = 0;

	SoundItemData curPlayingItem;
	AsyncSoundItemData asyncPlayItem;

	IAudioChannel* curChannel = nullptr;
	std::unique_ptr <MusicStream> curStream;

	float curVolume = 1.0f;
	spring_time loopStop {1e9};
	spring_time pauseStart {0};
	bool channelPaused = false;
	bool in3D = false;
	bool efxEnabled = false;
	int efxUpdates = 0;

	float3 curPos;   // map units (the listener's metres); 3D sounds only
};

#endif
