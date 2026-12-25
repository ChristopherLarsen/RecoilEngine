/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Unit facts as the player reads them: the plain unit definition the HUD panels share, the class line
// (config/unit_class.lua) and the stat lines in map units (config/unit_stats.lua, gamedata/int_radii.lua). No engine include.

#pragma once

#include "Format.h"
#include "Game/KT1/Core/UnitCap/UnitCapCore.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <optional>
#include <utility>

namespace KT1::Core::HudKit {

constexpr float ELMOS_PER_MU = 8.0f;      // REQ OUT-0001: elmos a map unit

// PARITY:lua ui/game/unitviewDetail.lua:556-741: what a weapon's lines say beside damage and reload
struct MissileFacts {                     // a missile launcher's missile; radii and ranges in map units
	bool set = false;
	float innerDamage = 0, innerRadius = 0, outerDamage = 0, outerRadius = 0, damage = 0, radius = 0;
	float mass = 0, energy = 0, work = 0, rangeMin = 0, rangeMax = 0;
};
// a death weapon: one or two areas about the dying unit, radii in elmos
struct DeathBlast { float damage = 0, radius = 0, alsoDamage = 0, alsoRadius = 0; };
struct Weapon {
	std::string name, description, damageType;
	float damage = 0, shield = 0, reload = 0, range = 0;   // range in elmos
	int salvo = 1, projectiles = 1;
	std::string category;                 // customParams.range_category, or "bomb" / "kamikaze"; empty: none
	std::string upgrade;                  // customParams.enhancement: the upgrade that fits it
	bool manualFire = false;
	float splash = 0, minRange = 0;       // elmos
	float pulses = 1, initialDamage = 0;  // each shot's damage is dealt this often, plus this once
	float chargeEnergy = 0, chargeDrain = 0;   // energy a shot takes, and a second
	MissileFacts silo;
};
struct Def {                              // a unit definition's fields, named as Lua's UnitDefs
	int id = 0;
	std::string name, title, tooltip, iconType;
	bool factory = false, builder = false, immobile = false, building = false, canFly = false, canMove = false, floats = false, canCloak = false, canKamikaze = false;
	int firstOption = 0;                  // the first build option's id, 0: none
	int options = 0;                      // how many build options
	float speed = 0, health = 0, buildSpeed = 0, buildTime = 0, metalCost = 0, energyCost = 0;
	float extracts = 0, energyMake = 0, metalMake = 0, energyUpkeep = 0, metalUpkeep = 0, energyStorage = 0, metalStorage = 0, wind = 0, tidal = 0;
	float reclaimSpeed = 0, repairSpeed = 0, captureSpeed = 0, autoHeal = 0, idleAutoHeal = 0;
	int transportCapacity = 0;
	float sight = 0, minWaterDepth = 0;
	int radar = 0, sonar = 0, jammer = 0;
	std::vector<Weapon> weapons;
	std::map<std::string, std::string> params;
	float reverseSpeed = 0, acceleration = 0, turnRate = 0;   // elmos a second, elmos a second squared, degrees a second
	float buildDistance = 0;              // elmos
	float transportSlow = 0;              // elmos a second it takes off a transport that carries it
	std::vector<DeathBlast> deaths;
	bool deathsRead = false;              // the host has asked the rules for them

	std::string IconPath(const std::string* original) const {
		const auto& type = original && !original->empty() ? *original : iconType;
		return type.empty() ? std::string() : "icons/" + type + ".png";
	}

	std::string Param(const std::string& key) const {
		const auto found = params.find(key);
		return found == params.end() ? std::string() : found->second;
	}
	std::optional<float> Number(const std::string& key) const {   // tonumber(customParams[key])
		const auto text = Trim(Param(key));
		if (text.empty()) return std::nullopt;
		char* end = nullptr;
		const float v = std::strtof(text.c_str(), &end);
		return *end == '\0' ? std::optional<float>(v) : std::nullopt;
	}
	bool Structure() const { return immobile || building || speed == 0.0f; }
	// REQ SPC-015 v11 R1/R2: mobile producers use builder commands. ExpDefs reads the same marker.
	bool MobileFactory() const {
		const auto it = params.find("spc_unit_builder");
		return it != params.end() && (it->second == "1" || it->second == "true");
	}
	// REQ UI-109, UI-110: engineering stations have factory command queues but only deploy their own drones.
	bool ProductionFactory() const { return (factory && !params.contains("spc_drones")) || MobileFactory(); }
	bool Placed() const { return Param("need_mobile_build") == "1"; }
	bool CommandUnit() const { return Param("command_unit") == "1"; }
	bool Extractor() const { return Param("eco_needs_point") == "1" || extracts > 0.0f; }
	bool CargoTransport() const {
		// Air service pads and carriers also have an engine transport capacity of 255.
		if (Param("spc_transport") == "1" || Param("air_transport") == "1") return true;
		return transportCapacity > 0 && !params.contains("spc_dock_slots") && !params.contains("spc_carry_storage_slots");
	}
};

// PARITY: lua/ui/game/unitviewDetail.lua:707-712: a unit's card lists its blueprint's ability labels (Display.Abilities). Ours are the keys of
// customParams.abilities, each worded by the game's string `hud.ability.<key>`; word(string key, fallback) gives the text.
template <class Word> std::string RosterAbilities(const Def& d, const Word& word) {
	const std::string keys = d.Param("abilities");
	std::string out;
	for (size_t at = 0; at < keys.size();) {
		size_t end = keys.find(',', at);
		if (end == std::string::npos) end = keys.size();
		const std::string key = keys.substr(at, end - at);
		at = end + 1;
		if (key.empty()) continue;
		std::string fallback = key;
		std::replace(fallback.begin(), fallback.end(), '_', ' ');   // a key with no string reads as itself
		out += (out.empty() ? "" : ", ") + word("hud.ability." + key, fallback);
	}
	return out;
}

// class token -> our wording (placeholder wording, UI-BUILD-NOTES 6)
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 34> CLASSES{{
	{"LAND", "Land"}, {"AIR", "Air"}, {"NAV", "Naval"}, {"HOVER", "Hover"}, {"AMPH", "Amphibious"}, {"MEGA", "Super-unit"},
	{"AA", "Anti-air"}, {"ABM", "Missile defence"}, {"SABM", "Strategic missile defence"}, {"ARTY", "Artillery"},
	{"COUNTER", "Counter-intel"}, {"ENG", "Engineer"}, {"ENGSTN", "Engineering station"}, {"ESTOR", "Power storage"},
	{"MSTOR", "Material storage"}, {"FAC", "Factory"}, {"SFAC", "Support factory"}, {"GATE", "Gateway"}, {"HYDRO", "Hydro power"},
	{"MEX", "Extractor"}, {"MFAB", "Converter"}, {"OMNI", "Omni sensor"}, {"OPTICS", "Optics"}, {"PD", "Point defence"},
	{"PGEN", "Power generator"}, {"RADAR", "Radar"}, {"SHIELD", "Shield"}, {"SONAR", "Sonar"}, {"STRIKE", "Strike"},
	{"TML", "Tactical missile"}, {"TORP", "Torpedo"}, {"WALL", "Wall"}, {"AIRPAD", "Air service pad"}, {"TANK", "Tank"},
}};
inline std::string ClassName(std::string_view token) {
	if (token == "CMD") return "Command unit";
	for (const auto& [id, text]: CLASSES) if (id == token) return std::string(text);
	return {};
}

struct UnitClass { std::optional<int> tier; std::string domain, kind, faction; };
inline UnitClass ClassOf(const Def& def) {
	UnitClass out;
	std::string code = def.Param("eco_code");
	if (code.empty()) return out;
	constexpr size_t PREFIX = 3;          // DESIGN: "T<digit>-"
	if (code.size() > PREFIX && code[0] == 'T' && code[1] >= '0' && code[1] <= '9' && code[2] == '-') {   // DESIGN: "T<digit>-"
		out.tier = code[1] - '0';
		code = code.substr(PREFIX);
	}
	// PARITY: the tech level is the definition's: the Human tier 1 submarine is coded T2. T0, a command unit, stays.
	if (out.tier != 0) if (const auto own = def.Number(def.params.contains("tier") ? "tier" : "eco_tier")) out.tier = static_cast<int>(*own);
	std::vector<std::string> parts;
	for (size_t at = 0; at <= code.size();) {
		const auto end = std::min(code.find('-', at), code.size());
		if (end > at) parts.push_back(code.substr(at, end - at));
		at = end + 1;
	}
	if (parts.empty()) return out;
	const auto& f = parts.back();
	out.faction = f == "A" ? "Human" : f == "X" ? "Arachnid" : f == "Y" ? "The Grey" : f == "Z" ? "Hadean" : "";
	for (const auto& p: parts) {
		if (p == "LAND" || p == "AIR" || p == "NAV" || ClassName(p).empty()) continue;
		out.kind = ClassName(p);
		break;
	}
	out.domain = ClassName(parts.front());
	return out;
}
// "T2 · Land · Artillery · Arachnid"; empty when the code says nothing
inline std::string ClassLine(const Def& def) {
	const auto c = ClassOf(def);
	std::string out;
	const auto add = [&](const std::string& part) { out += (out.empty() ? "" : " \xC2\xB7 ") + part; };
	if (c.tier) add("T" + std::to_string(*c.tier));
	if (!c.domain.empty()) add(c.domain);
	if (!c.kind.empty() && c.kind != c.domain) add(c.kind);
	if (!c.faction.empty()) add(c.faction);
	return out;
}

inline float MapUnits(float elmos) { return elmos / ELMOS_PER_MU; }
inline std::string Whole(float v) { return std::to_string(static_cast<int>(std::floor(v + 0.5f))); }   // DESIGN: to the nearest
// the card's number: whole from 100 up, one decimal under it
inline std::string CardNumber(float v) { return v >= 100.0f ? Whole(v) : Fmt("%.1f", v); }   // DESIGN: the card's rounding

// what the game's data says beside the definition (gamedata/int_values.lua, cmd_values.lua), handed over by the widget
struct UnitValues { float commandRegen = 0; bool reqWater = false; };

struct Intel { float vision = 0, water = 0, radar = 0, sonar = 0, omni = 0, stealthRadar = 0, stealthSonar = 0, cloakField = 0; };
inline Intel IntelOf(const Def& def, const UnitValues& values) {   // map units
	const auto own = [&](const char* kind) { return std::max(0.0f, def.Number(std::string("int_") + kind).value_or(0.0f)); };
	const auto with = [&](const char* kind, float engine) {
		return def.params.contains(std::string("int_") + kind) ? own(kind) : std::max(0.0f, engine / ELMOS_PER_MU);
	};
	Intel out;
	out.vision = with("vision", def.sight);
	const float water = own("water_vision");
	out.water = values.reqWater || water > 0.0f ? water : out.vision;
	out.radar = with("radar", static_cast<float>(def.radar));
	out.sonar = with("sonar", static_cast<float>(def.sonar));
	out.omni = own("omni");
	out.stealthRadar = own("stealth_radar");
	out.stealthSonar = own("stealth_sonar");
	out.cloakField = own("cloak_field");
	return out;
}
inline std::string IntelLine(const Def& def, const UnitValues& values) {
	const auto i = IntelOf(def, values);
	std::string out;
	const std::pair<const char*, float> rows[] = {{"Radar", i.radar}, {"Sonar", i.sonar}, {"Omni", i.omni},
		{"Radar Stealth", i.stealthRadar}, {"Sonar Stealth", i.stealthSonar}, {"Cloak Field", i.cloakField}};
	for (const auto& [label, v]: rows) if (v > 0.0f) out += (out.empty() ? "" : ", ") + std::string(label) + ": " + Whole(v);
	return out;
}
inline std::optional<float> RegenOf(const Def& def, const UnitValues& values) {
	if (!def.CommandUnit()) return std::nullopt;
	if (const auto v = def.Number("cmd_regen")) return v;
	return values.commandRegen > 0.0f ? std::optional<float>(values.commandRegen) : std::nullopt;
}
inline std::vector<std::string> MetaLines(const Def& def, const UnitValues& values) {
	const auto i = IntelOf(def, values);
	std::vector<std::string> out{"Vision: " + Whole(i.vision), "Underwater Vision: " + Whole(i.water)};
	if (const auto regen = RegenOf(def, values)) out.push_back("Regen: " + Whole(*regen) + "/s");
	const auto cost = def.Number("cap_cost").value_or(1.0f);
	const int milli = def.Param("cap_exempt") == "1" || !std::isfinite(cost) ? 0 : std::max(0, UnitCap::ToMilli(cost));
	std::string cap = Fmt("%d.%03d", milli / UnitCap::MILLI, milli % UnitCap::MILLI);
	while (cap.back() == '0') cap.pop_back();
	if (cap.back() == '.') cap.pop_back();
	out.push_back("Cap Cost: " + cap);
	return out;
}

} // namespace KT1::Core::HudKit
