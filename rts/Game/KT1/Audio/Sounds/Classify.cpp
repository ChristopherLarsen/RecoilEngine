/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

// KT1 engine-free

#include "Classify.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace KT1::Audio::Rules {
namespace {

using Names = std::pair<const char*, const char*>;

constexpr float BIG_HEALTH = 2000.0f;                        // PLACEHOLDER size split (DESIGN 2026-10-25)
constexpr float LIGHT_DAMAGE = 40.0f, MEDIUM_DAMAGE = 300.0f;   // PLACEHOLDER thresholds (DESIGN 2026-10-25)
constexpr float BIG_RAIL_DAMAGE = 500.0f;                  // DESIGN: the battleships' rail guns sound as heavy guns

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

std::string Join(const std::vector<std::string>& parts, size_t n) {
	std::string out;
	for (size_t i = 0; i < n; ++i) out += (i > 0 ? "-" : "") + parts[i];
	return out;
}

// "T<digit>-<rest>"
void FromCode(const Families& families, const std::string& code, UnitSounds& c) {
	constexpr size_t HEAD = 3;                             // DESIGN: "T1-"
	if (code.size() <= HEAD || code[0] != 'T' || !std::isdigit(static_cast<unsigned char>(code[1])) || code[2] != '-') return;   // DESIGN
	std::vector<std::string> parts;
	std::string part;
	for (const char ch: code.substr(HEAD) + '-') {
		if (ch != '-') part += ch;
		else if (!part.empty()) parts.push_back(std::exchange(part, {}));
	}
	if (!parts.empty() && parts.back().size() == 1) {
		if (const auto f = families.factions.find(parts.back()); f != families.factions.end()) {
			c.faction = f->second;
			parts.pop_back();
		}
	}
	std::string arch;
	for (size_t n = parts.size(); n > 0 && arch.empty(); --n) {
		const auto e = families.classes.find(Join(parts, n));
		if (e == families.classes.end()) continue;
		c.cueFamily = e->second.first;
		arch = e->second.second;
	}
	if (arch.empty()) return;
	const auto size = families.tierSize.find(code.substr(0, 2));   // DESIGN: "T1"
	c.cueSize = Has(families.oneBand, arch) || size == families.tierSize.end() ? "s" : size->second;
	const bool structure = Has(families.structures, arch);
	c.variant = structure ? "structure" : c.cueSize == "l" || c.cueSize == "c" ? "big" : "small";
	c.voiceKind = structure ? "structure" : Name(ARCH_VOICE, arch);
}

std::string Or(std::string a, const std::string& b) { return a.empty() ? b : a; }

} // namespace

UnitSounds Classify(const SoundData& data, const UnitFacts* unit) {
	UnitSounds c;
	c.faction = data.defaultFaction;
	if (unit == nullptr) return c;
	for (const auto& [prefix, faction]: data.prefixes) {
		if (unit->name.compare(0, prefix.size(), prefix) != 0) continue;
		c.faction = faction;
		break;
	}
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
	FromCode(data.families, unit->ecoCode, c);
	c.coarse = unit->soundFamily.empty() && c.cueFamily.empty();
	c.cueFamily = Or(unit->soundFamily, Or(c.cueFamily, Or(Name(COARSE, c.family), "land_tank")));
	c.cueSize = Or(unit->soundSize, Or(c.cueSize, c.family == "commander" ? "c" : c.variant == "big" ? "l" : "s"));
	c.voiceKind = Or(c.voiceKind, Or(Name(FAMILY_VOICE, c.family), "land"));
	return c;
}

std::string WeaponVariant(const WeaponFacts* w) {
	if (w == nullptr) return "medium";
	const auto& cls = w->fxClass;
	if (cls == "flak" || cls.starts_with("aa_f")) return "flak";                                         // DESIGN: the effect classes' names
	if (cls == "bomb" || cls.starts_with("bmb_") || w->type == "AircraftBomb") return "bomb";
	if (cls == "rail") return w->damage < BIG_RAIL_DAMAGE ? "rail" : "heavy";
	const bool lobbed = w->fxVariant == "artillery" || w->fxVariant == "mortar" || w->fxVariant == "lobbed";
	if (cls.starts_with("art_") || (cls == "shell" && (lobbed || w->damage >= MEDIUM_DAMAGE))) return "shell";
	if (auto cue = Name(VARIANT_CUE, w->fxVariant); !cue.empty()) return cue;
	if (w->type == "BeamLaser" || w->type == "LightningCannon") return "beam";
	if (w->type == "TorpedoLauncher") return "torpedo";
	if (w->type == "MissileLauncher" || w->type == "StarburstLauncher" || w->type == "LaserCannon") return "missile";
	return w->damage < LIGHT_DAMAGE ? "light" : w->damage < MEDIUM_DAMAGE ? "medium" : "heavy";
}

std::string WeaponSize(const WeaponFacts* w) { return w == nullptr ? "" : w->damage < MEDIUM_DAMAGE ? "s" : "l"; }

std::string SideFaction(const std::string& side) { return Name(SIDES, side); }

} // namespace KT1::Audio::Rules
