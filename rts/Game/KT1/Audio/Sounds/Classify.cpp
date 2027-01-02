/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

// KT1 engine-free

#include "Classify.h"

#include <algorithm>
#include <array>

namespace KT1::Audio::Rules {
namespace {

using Names = std::pair<const char*, const char*>;

constexpr float BIG_HEALTH = 2000.0f;                        // PLACEHOLDER size split (DESIGN 2026-10-25)
constexpr float LIGHT_DAMAGE = 40.0f, MEDIUM_DAMAGE = 300.0f;   // PLACEHOLDER thresholds (DESIGN 2026-10-25)

template<size_t N> std::string Name(const std::array<Names, N>& list, const std::string& key) {
	for (const auto& [k, v]: list) if (key == k) return v;
	return {};
}
bool Has(const std::vector<std::string>& list, const std::string& v) { return std::find(list.begin(), list.end(), v) != list.end(); }

constexpr std::array<Names, 8> COARSE{{{"commander", "commander"}, {"builder", "engineer"}, {"factory", "factory_land"}, {"structure", "eco_power"},
	{"defence", "defence_gun"}, {"land", "land_tank"}, {"air", "air_fighter"}, {"naval", "naval_escort"}}};
constexpr std::array<Names, 4> ARCH_VOICE{{{"mobile_ground", "land"}, {"mobile_air", "air"}, {"mobile_naval", "naval"}, {"engineer", "engineer"}}};
constexpr std::array<Names, 7> FAMILY_VOICE{{{"commander", "commander"}, {"air", "air"}, {"naval", "naval"}, {"builder", "engineer"},
	{"structure", "structure"}, {"defence", "structure"}, {"factory", "structure"}}};
constexpr std::array<Names, 9> VARIANT_CUE{{{"rocket", "missile"}, {"guided", "missile"}, {"antiair", "light"}, {"longrange", "heavy"},
	{"fieldgun", "medium"}, {"artillery", "heavy"}, {"mortar", "medium"}, {"light", "light"}, {"heavy", "medium"}}};
constexpr std::array<Names, 4> SIDES{{{"Human", "human"}, {"Arachnid", "arachnid"}, {"The Grey", "grey"}, {"Faction Y", "grey"}}};

std::string Or(std::string a, const std::string& b) { return a.empty() ? b : a; }

} // namespace

UnitSounds Classify(const SoundData& data, const UnitFacts* unit) {
	UnitSounds c;
	c.faction = data.defaultFaction;
	if (unit == nullptr) return c;
	if (!unit->soundRace.empty()) c.faction = unit->soundRace;
	if (unit->command) {
		c.family = "commander";
		c.variant = "big";
	} else if (unit->canFly) {
		c.family = "air";
	} else if (unit->factory || unit->plant) {
		c.family = "factory";
		c.variant = "structure";
	} else if (unit->building || unit->speed == 0.0f) {
		c.family = unit->defence || unit->armed ? "defence" : "structure";
		c.variant = "structure";
	} else if (unit->builder) {
		c.family = "builder";
	} else if (unit->naval) {
		c.family = "naval";
	}
	if (c.variant == "small" && unit->health >= BIG_HEALTH) c.variant = "big";
	if (!unit->soundKind.empty()) {
		const bool structure = Has(data.families.structures, unit->soundKind);
		c.variant = structure ? "structure" : unit->soundSize == "l" || unit->soundSize == "c" ? "big" : "small";
		c.voiceKind = structure ? "structure" : Name(ARCH_VOICE, unit->soundKind);
	}
	c.coarse = unit->soundFamily.empty();
	c.cueFamily = Or(unit->soundFamily, Or(Name(COARSE, c.family), "land_tank"));
	c.cueSize = Or(unit->soundSize, c.family == "commander" ? "c" : c.variant == "big" ? "l" : "s");
	c.voiceKind = Or(c.voiceKind, Or(Name(FAMILY_VOICE, c.family), "land"));
	return c;
}

std::string WeaponVariant(const WeaponFacts* w) {
	if (w == nullptr) return "medium";
	if (w->fxClass == "rail" || w->fxClass == "bomb") return w->fxClass;
	if (auto cue = Name(VARIANT_CUE, w->fxVariant); !cue.empty()) return cue;
	if (w->type == "BeamLaser" || w->type == "LightningCannon") return "beam";
	if (w->type == "TorpedoLauncher") return "torpedo";
	if (w->type == "MissileLauncher" || w->type == "StarburstLauncher" || w->type == "LaserCannon") return "missile";
	return w->damage < LIGHT_DAMAGE ? "light" : w->damage < MEDIUM_DAMAGE ? "medium" : "heavy";
}

std::string SideFaction(const std::string& side) { return Name(SIDES, side); }

} // namespace KT1::Audio::Rules
