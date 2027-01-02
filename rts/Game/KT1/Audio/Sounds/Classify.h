/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: which sounds a unit and a weapon make (snd_manager.lua Classify, WeaponVariant). No engine include.

#ifndef KT1_AUDIO_SOUND_CLASSIFY_H
#define KT1_AUDIO_SOUND_CLASSIFY_H

#include <string>

#include "SoundData.h"

namespace KT1::Audio::Rules {

struct UnitFacts {
	std::string ecoCode;                                   // the unit's code, its key in the sound keys table
	std::string soundFamily, soundKind, soundSize, soundRace;   // customParams sound_family, sound_kind, sound_size, sound_race or the unit's race
	bool command = false, canFly = false, factory = false, plant = false, building = false, builder = false, naval = false;
	bool defence = false, armed = false, hover = false;
	float speed = 0.0f, health = 0.0f;
};

struct UnitSounds {
	std::string faction, family = "land", variant = "small";
	std::string cueFamily, cueSize, voiceKind;             // empty: an unknown unit
	bool coarse = false;                                   // the family is a guess from the unit type
};
UnitSounds Classify(const SoundData& data, const UnitFacts* unit);   // null: the unit is not known

struct WeaponFacts { std::string type, fxClass, fxVariant; float damage = 0.0f; };
std::string WeaponVariant(const WeaponFacts* weapon);

std::string SideFaction(const std::string& side);          // empty: no sound set

} // namespace KT1::Audio::Rules

#endif
