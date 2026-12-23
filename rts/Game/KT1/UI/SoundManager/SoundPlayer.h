/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SoundManager: one cue on its way to the engine (snd_manager.lua Play): who and where, sight, limits, the item, the
// device. Also the ambience layers. Unsynced; reads only what the viewer may see.

#ifndef KT1_SOUND_PLAYER_H
#define KT1_SOUND_PLAYER_H

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Audio/Manager/MappedCueCatalog.h"
#include "Game/KT1/Audio/Manager/PlaybackAdmission.h"
#include "Game/KT1/Audio/Manager/VoicePolicy.h"
#include "Game/KT1/Audio/Sounds/Classify.h"
#include "Game/KT1/Audio/Sounds/Policy.h"
#include "Game/KT1/Host/SoundReads.h"

namespace KT1::Sounds {

namespace C = Audio::Rules;
using SoundReads::At;

struct Subject {
	int unit = -1;                         // negative: none
	int def = 0, team = -1;                // of a point
	std::optional<At> at;
};
struct Options {
	std::string variant, cueKey, faction;
	std::optional<At> at;
	float volume = 1.0f;
	bool seen = false, flat = false;       // seen: the caller shows this to the viewer; flat: heard map-wide
	bool mapped = true;                    // false: the event's own items, not the family's cue
};
struct Voice { std::string key, event; float seconds = 0.0f; };   // a line that started on a voice channel
struct Counts { int played = 0, dropped = 0; };

class Player {
public:
	bool Load();                           // false: no usable sound table
	const C::SoundData& Data() const { return *data; }
	std::optional<float> Play(const std::string& event, const Subject& subject = {}, const Options& options = {});   // its length; nothing: dropped
	void Ambience(float now);
	void StartAmbience();
	void SetPaused(bool pause);
	bool Paused() const { return playback.Paused(); }
	bool Over() const { return over; }
	void GameOver(bool is) { over = is; }                  // world sounds stop; voice, alerts and the interface go on
	void CueIn(unsigned n = 1) { cues += n; }
	void Held(const std::string& event, unsigned n);       // cues the engine held back for the zoom
	const std::string* BuildLoopKey(int def);
	bool Visible(const At& at, int team) const;            // team -1: none
	std::string TeamFaction(int team) const;
	float CameraHeight() const;
	void Summary() const;                                  // the log at the end
	std::vector<std::string> Overlay(float now);
	float Now() const;

	float density = 1.0f;
	bool debug = false;
	bool voiceEnabled = true;                 // captions continue when speech is muted
	std::function<void(const Voice&)> onVoice;

private:
	std::optional<float> Drop(const std::string& event, const char* reason, const std::string& channel = {});
	const C::Channel* ChannelOf(const std::string& name) const;   // null: the data name no such channel
	const C::UnitSounds& Sounds(int def);
	void Fallback(const std::string& why, int def, const std::string& event);
	bool Engine(const std::string& item, float volume, const std::optional<At>& at, const std::string& channel);
	std::string PickItem(const std::string& key, const std::string& fallback) const;

	std::optional<C::SoundData> data;
	Audio::MappedCueCatalog mapped;
	Audio::DefaultCueCatalog items;
	std::map<std::string, std::vector<std::string>> keys;
	Audio::PlaybackClock playback;
	Audio::PlaybackAdmission admission, uiAdmission;
	C::Device device;
	std::map<int, C::UnitSounds> classes;
	std::map<std::string, int> fallbacks;
	std::set<std::string> logged;          // debug: the plays the log has named
	std::map<std::string, Counts> perEvent, perChannel;
	std::map<std::string, int> reasons;
	std::deque<std::string> recent;
	Counts total;

	struct { std::map<std::string, float> next, gains; std::string biome = "neutral"; bool started = false, water = false; float eval = 0.0f, rate = 0.0f; unsigned base = 0; } ambience;
	unsigned cues = 0;                     // synced cues received: the distant battle's loudness
	float Duck(float db, float now) const; // the gain while a line is spoken
	float spokenUntil = 0.0f;
	bool over = false;
};

} // namespace KT1::Sounds

#endif
