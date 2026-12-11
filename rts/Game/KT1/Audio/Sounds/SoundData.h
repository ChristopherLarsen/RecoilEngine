/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: what the sound manager reads of gamedata/sound_events (channels, tiers, event limits, sliders, ambience, alerts,
// unit families) besides the cue map (Audio/Manager/MappedCueCatalog.h). No engine include.

#ifndef KT1_AUDIO_SOUND_DATA_H
#define KT1_AUDIO_SOUND_DATA_H

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Audio/Manager/AlertQueue.h"

namespace KT1::Data { struct Node; }

namespace KT1::Audio::Rules {

struct Channel { std::string engine; float maxVoices = 0.0f; };
struct Tier { std::optional<float> zoomCut; float budget = 0.0f, priority = 0.0f; };
struct EventRule {
	std::string channel;
	bool ownerOnly = false, los = false;
	std::optional<float> rate, unitRate;
};
struct Item { float length = 1.0f; std::string tier; };   // DESIGN: a sound without a length lasts a second
struct Slider { std::string id, cvar; std::vector<std::string> also; float def = 0.0f; };
struct Layer {
	std::string item;
	float gain = 0.0f;
	std::vector<std::pair<float, float>> height;         // camera height -> gain
	bool water = false, battle = false;
};
struct Ambience {
	std::map<std::string, Layer> layers;
	std::map<std::string, std::vector<std::string>> biomes;
	std::vector<std::string> common;
	float fade = 0.0f, length = 1.0f, fullRate = 1.0f;
};
struct Families {
	std::map<std::string, std::pair<std::string, std::string>> classes;   // class code -> cue family, archetype
	std::map<std::string, std::string> factions, tierSize;
	std::vector<std::string> oneBand, structures;
};

struct SoundData {
	std::map<std::string, Channel> channels;
	std::map<std::string, Tier> tiers;
	std::map<std::string, EventRule> events;
	std::map<std::string, Item> items;
	std::vector<Slider> sliders;                          // master, effects, music, voice
	std::map<std::string, float> density;
	std::string defaultDensity, defaultFaction;
	std::vector<std::pair<std::string, std::string>> prefixes;   // unit name prefix -> faction
	Families families;
	Ambience ambience;
	Audio::AlertConfig alerts;
	float duckEffects = 0.0f, duckAmbience = 0.0f;       // dB while a line is spoken; 0: no ducking
};

std::optional<SoundData> ReadSoundData(const Data::Node& root);   // nothing: the table misses a section

} // namespace KT1::Audio::Rules

#endif
