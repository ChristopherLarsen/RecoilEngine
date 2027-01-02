/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Unit facts as the player reads them: the plain unit definition the HUD panels share, the class line
// (config/unit_class.lua) and the stat lines in map units (config/unit_stats.lua, gamedata/int_radii.lua). No engine include.

#pragma once

#include "Format.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"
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
	std::string title, damageType;        // title: WeaponTitle (CardFacts.h), never the definition's own name
	float damage = 0, shield = 0, reload = 0, range = 0;   // range in elmos
	int salvo = 1, projectiles = 1;
	std::string category;                 // customParams.card_category or range_category, or "bomb" / "kamikaze"; empty: none
	bool unlisted = false;                // card_category "none": the card leaves it out
	bool apart = false;                   // card_total "0": one of several modes of a gun, in no total
	std::string upgrade;                  // customParams.enhancement: the upgrade that fits it
	bool manualFire = false;
	float splash = 0, minRange = 0;       // elmos
	float pulses = 1, initialDamage = 0;  // each shot's damage is dealt this often, plus this once
	float chargeEnergy = 0, chargeDrain = 0;   // energy a shot takes, and a second
	MissileFacts silo;
};
struct Def {                              // a unit definition's fields, named as Lua's UnitDefs
	int id = 0;
	Ident::Unit ident;                    // race, tier, domain, role: what the unit is, never read from its name or code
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

// a role in our wording (placeholder wording, UI-BUILD-NOTES 6); "": none
inline std::string_view RoleName(Ident::Role role) {
	using enum Ident::Role;
	switch (role) {
		case AntiAir: case EggAntiAir: return "Anti-air";
		case Amphibious: return "Amphibious";
		case Hover: return "Hover";
		case Tank: return "Tank";
		case Giant: return "Super-unit";
		case Artillery: case EggArtillery: return "Artillery";
		case Engineer: case CombatEngineer: case EggEngineer: return "Engineer";
		case EngineeringStation: return "Engineering station";
		case Shield: return "Shield";
		case Sonar: return "Sonar";
		case Torpedo: return "Torpedo";
		case Jammer: return "Counter-intel";
		case MissileDefence: return "Missile defence";
		case StrategicDefence: return "Strategic missile defence";
		case MissileLauncher: return "Tactical missile";
		case StrategicLauncher: return "Strike";
		case EnergyStorage: return "Power storage";
		case MassStorage: return "Material storage";
		case FactoryLand: case FactoryAir: case FactoryNaval: return "Factory";
		case AnnexLand: case AnnexAir: case AnnexNaval: return "Support factory";
		case Gate: return "Gateway";
		case Gantry: return "Gantry";
		case Teleport: return "Teleport pad";
		case Hydro: return "Hydro power";
		case Generator: return "Power generator";
		case Extractor: return "Extractor";
		case Fabricator: return "Converter";
		case Omni: return "Omni sensor";
		case Optics: return "Optics";
		case Radar: return "Radar";
		case PointDefence: return "Point defence";
		case Wall: return "Wall";
		case AirPad: return "Air service pad";
		default: return {};
	}
}
inline std::string_view RaceName(Ident::Race race) {
	constexpr std::array<std::string_view, 5> NAMES{"", "Human", "Arachnid", "The Grey", "Hadean"};
	const auto at = static_cast<size_t>(race);
	return at < NAMES.size() ? NAMES[at] : std::string_view();
}

struct UnitClass { std::optional<int> tier; std::string domain, kind, faction; };
inline UnitClass ClassOf(const Def& def) {
	using enum Ident::Role;
	UnitClass out;
	const auto& is = def.ident;
	if (!is.Tiered()) return out;
	out.tier = is.tier;
	// PARITY: the tech level is the definition's
	if (const auto own = def.Number(def.params.contains("tier") ? "tier" : "eco_tier")) out.tier = static_cast<int>(*own);
	out.faction = RaceName(is.race);
	if (is.Building() || !is.Is(Jammer)) out.kind = RoleName(is.role);   // a mobile jammer has no wording of its own yet
	out.domain = is.Building() || is.In({Engineer, CombatEngineer, Hover}) ? out.kind : is.Land() ? "Land" : is.Air() ? "Air" : "Naval";
	return out;
}
// owner 2027-01-01: a unit's call sign, its own line under the name; a unit without one shows the placeholder, in red
inline std::string CallSignLine(const std::string& sign, const std::string& placeholder) {
	return sign.empty() ? "<div class=\"callsign none\">" + Esc(placeholder) + "</div>" : "<div class=\"callsign\">" + Esc(sign) + "</div>";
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
inline std::string Amount(float v) { return Thousands(static_cast<int>(std::floor(v + 0.5f))); }   // DESIGN: to the nearest; 12000 -> "12,000", never 12K
// the card's number: whole from 100 up, one decimal under it
inline std::string CardNumber(float v) { return v >= 100.0f ? Amount(v) : Fmt("%.1f", v); }   // DESIGN: the card's rounding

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
