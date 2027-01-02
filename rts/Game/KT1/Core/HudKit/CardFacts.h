/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The unit cards' lines for weapons, abilities, engineering, movement, death weapons and armour, shared by the build card
// (HudBuild) and the unit detail view (HudUnitDetail). Our wording; what each line holds follows the original's detail
// card (PARITY:lua ui/game/unitviewDetail.lua). Text is not escaped. No engine include.

#ifndef KT1_CORE_HUD_KIT_CARD_FACTS_H
#define KT1_CORE_HUD_KIT_CARD_FACTS_H

#include "UnitInfo.h"

#include <cmath>

namespace KT1::Core::HudKit {

enum class LineKind : uint8_t { Head, Stat, Charge, Total, Death, Ability, Engineering, Upgrade };
struct CardLine { LineKind kind; std::string text; };

// the class a renderer gives a line, after its own prefix
inline const char* LineClass(LineKind kind) {
	constexpr const char* NAMES[] = {"weapon", "wstats", "charge", "total", "death", "ability", "eng", "upgrade"};
	return NAMES[static_cast<int>(kind)];
}

// ------------------------------------------------------------------ weapons
inline const char* CategoryName(const std::string& category) {
	constexpr std::pair<std::string_view, const char*> NAMES[] = {
		{"direct", "Direct fire"}, {"indirect", "Indirect fire"}, {"antiair", "Anti-air"}, {"antinaval", "Anti-naval"},
		{"defence", "Defence"}, {"bomb", "Bomb"}, {"kamikaze", "Self-destruct charge"},
	};
	for (const auto& [id, name]: NAMES) if (category == id) return name;
	return "";
}
// PARITY:lua ui/game/unitviewDetail.lua:561-566, 684: the card's kind is the weapon's own category, which the data gives where it is not
// its range ring's (gamedata/range_category.lua, cards): "none" is not on the card, "other" is of no kind that has a total
inline void SetCardCategory(Weapon& w, const std::string& card, const std::string& total) {
	w.apart = total == "0";
	if (card.empty()) return;
	w.unlisted = card == "none";
	w.category = card == "none" || card == "other" ? std::string() : card;
}
// Owner 2027-01-01: a weapon goes by what it is, in our own plain words; its definition's name is a code no player sees. The played
// set's weapons have their name as text (strings/weapons_en, Host/HudData.h WeaponText); this is the rule for one without.
struct WeaponKind {
	std::string look;                     // customParams.fx_class
	std::string targets;                  // customParams.targets
	std::string engineType;               // where the data gives no look
	std::string category;                 // as Weapon::category
	std::string silo;                     // customParams.silo_kind
	bool artillery = false, overcharge = false;
};
inline std::string SiloTitle(const std::string& kind) {
	return kind == "tactical missile" ? "Tactical missile" : kind == "strategic missile" ? "Nuclear missile"
		: kind == "missile interceptor" ? "Nuclear missile defence" : "Missile";
}
// A look is a plain word ("dart") or a family of effects with a letter for its class ("pls_k": docs/fx, WVFX-PLS-001): the word
// that stands for the family. Gun barrels without a family of their own (t1d) stay "Gun".
inline std::string_view LookWord(std::string_view look) {
	if (look.starts_with("aa_f")) return "flak";
	if (look.starts_with("aa_m")) return "missile";
	constexpr std::pair<std::string_view, std::string_view> FAMILIES[] = {
		{"beam", "beam"}, {"pls", "bolt"}, {"las", "plasma"}, {"tms", "missile"}, {"stm", "missile"}, {"rkt", "rocket"}, {"art", "artillery"},
		{"trp", "torpedo"}, {"bmb", "bomb"}, {"sui", "charge"}, {"t2d", "shell"},
	};
	const auto family = look.substr(0, look.find('_'));
	if (family.size() < look.size()) for (const auto& [name, word]: FAMILIES) if (family == name) return word;
	return look;
}
inline std::string WeaponTitle(const WeaponKind& k) {
	const auto look = LookWord(k.look);
	if (!k.silo.empty()) return SiloTitle(k.silo);
	if (k.category == "kamikaze" || look == "charge") return "Self-destruct charge";
	if (k.overcharge) return "Overcharge";
	if (k.targets.find("incoming torpedo") != std::string::npos) return "Torpedo defence";
	if (k.targets.find("incoming rocket") == std::string::npos && k.targets.find("incoming strategic rocket") != std::string::npos)
		return SiloTitle("missile interceptor");
	if (k.targets.find("incoming") != std::string::npos) return "Missile defence";
	const bool missile = look == "missile" || (k.look.empty() && (k.engineType == "MissileLauncher" || k.engineType == "StarburstLauncher"));
	const bool beam = look == "beam" || (k.look.empty() && k.engineType == "BeamLaser");
	if (look == "flak") return "Flak gun";
	if (k.targets == "air" || (k.targets.empty() && k.category == "antiair")) return missile ? "Anti-air missiles" : beam ? "Anti-air beam" : "Anti-air gun";
	if (missile) return "Missiles";
	if (beam) return "Beam";
	const bool lobbed = k.artillery || k.category == "indirect";
	if (look == "artillery" || (lobbed && (look == "shell" || look == "sonic"))) return "Artillery";
	if (look == "shell") return "Cannon";
	if (k.engineType == "TorpedoLauncher") return "Torpedoes";       // also a corrosive one
	constexpr std::pair<std::string_view, const char*> NAMES[] = {
		{"torpedo", "Torpedoes"}, {"depth", "Depth charges"}, {"bomb", "Bombs"}, {"cmdbolt", "Main gun"}, {"rail", "Rail gun"},
		{"plasma", "Plasma gun"}, {"bolt", "Energy gun"}, {"dart", "Machine gun"},
		{"rocket", "Rockets"}, {"sonic", "Sonic gun"}, {"corrosive", "Corrosive gun"}, {"charged", "Charged gun"}, {"gravity", "Gravity gun"},
		{"shieldbreaker", "Shield breaker"},
	};
	for (const auto& [word, title]: NAMES) if (look == word) return title;
	return k.engineType == "AircraftBomb" ? "Bombs" : "Gun";
}
inline float Shots(const Weapon& w) { return static_cast<float>(w.salvo) * static_cast<float>(w.projectiles); }
// what one projectile deals: each of its pulses, and the hit's extra once (CMB-006; Core/Damage/DamageState.cpp)
inline float ShotDamage(const Weapon& w) { return w.damage * std::max(1.0f, w.pulses) + w.initialDamage; }
inline float Reload(const Weapon& w) { return std::max(w.reload, 0.01f); }   // DESIGN: not by zero
// PARITY:lua ui/game/unitviewDetail.lua:677-681: manual-fire, self-destruct and defence weapons state no damage a second.
// Plain damage over reload: the original's figure also steps through charge and muzzle delays.
inline float Dps(const Weapon& w) {
	if (w.manualFire || w.category == "kamikaze" || w.category == "defence") return 0.0f;
	return ShotDamage(w) * Shots(w) / Reload(w);
}

// map units, to the nearest tenth, no ".0"
inline std::string Distance(float mu) {
	if (mu >= 1000.0f) return Amount(mu);   // DESIGN: no tenths on a figure this long
	std::string out = Fmt("%.1f", mu);
	if (out.ends_with(".0")) return Separated(out.substr(0, out.size() - 2));
	return out;
}
// one or two areas about a point: the smaller takes both, the ring outside it the wider one's alone
inline std::string AreaText(float damage, float radius, float alsoDamage, float alsoRadius) {
	if (alsoDamage <= 0.0f || alsoRadius <= 0.0f) return "damage " + CardNumber(damage) + (radius > 0.0f ? ", splash " + Distance(radius) : "");
	if (damage <= 0.0f || radius <= 0.0f) return "damage " + CardNumber(alsoDamage) + ", splash " + Distance(alsoRadius);
	if (radius == alsoRadius) return "damage " + CardNumber(damage + alsoDamage) + ", splash " + Distance(radius);
	const bool first = radius < alsoRadius;
	return "damage " + CardNumber(damage + alsoDamage) + " within " + Distance(first ? radius : alsoRadius) + ", "
		+ CardNumber(first ? alsoDamage : damage) + " out to " + Distance(first ? alsoRadius : radius);
}

inline std::string RangeText(float least, float most) {   // map units
	return "range " + (least > 0.0f ? Distance(least) + "-" : std::string()) + Distance(most);
}

// PARITY:lua ui/game/unitviewDetail.lua:597-602: a launcher's ranges are its missile's, not the engine weapon's
inline MissileFacts UnitSilo(const Def& d) {
	MissileFacts s;
	if (!d.params.contains("spc_silo_kind")) return s;
	const auto n = [&](const char* key) { return d.Number(key).value_or(0.0f); };
	s.set = true;
	s.innerDamage = n("spc_silo_ring_inner_damage");
	s.innerRadius = n("spc_silo_ring_inner_radius");
	s.outerDamage = n("spc_silo_ring_outer_damage");
	s.outerRadius = n("spc_silo_ring_outer_radius");
	s.damage = n("spc_silo_damage");
	s.radius = n("spc_silo_damage_radius");
	s.mass = n("spc_silo_missile_cost_mass");
	s.energy = n("spc_silo_missile_cost_energy");
	s.work = n("spc_silo_missile_work");
	s.rangeMin = n("spc_silo_range_min");
	s.rangeMax = n("spc_silo_range_max");
	return s;
}
// the weapons with a launcher's facts on them: its own (an upgrade's), else the unit's, on the first manual-fire weapon
// without, or the interceptor; a launcher with no such weapon gets a line of its own. Shields are not weapons here.
inline std::vector<Weapon> CardWeapons(const Def& d) {
	std::vector<Weapon> out;
	for (const auto& w: d.weapons) if (w.shield <= 0.0f && !w.unlisted) out.push_back(w);
	const MissileFacts unit = UnitSilo(d);
	if (!unit.set) return out;
	const auto title = SiloTitle(d.Param("spc_silo_kind"));
	for (auto& w: out) {
		if ((w.manualFire || w.title == title) && !w.silo.set && w.upgrade.empty()) {   // an interceptor's weapon fires by itself
			w.silo = unit;
			w.title = title;
			return out;
		}
	}
	Weapon missile;
	missile.title = title;
	missile.manualFire = true;
	missile.silo = unit;
	out.push_back(std::move(missile));
	return out;
}

// `number`: which of several unlike weapons of one title, 0: the only one
inline std::string WeaponHead(const Weapon& w, int count, int number) {
	const auto lower = [](std::string s) { for (char& c: s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A'; return s; };
	std::string out = w.title.empty() ? std::string("Weapon") : w.title;
	std::string tags = CategoryName(w.category);
	if (out.starts_with("Anti-air") || lower(out).find(lower(tags)) != std::string::npos) tags.clear();   // the title says it already
	if (number > 0) out += " " + std::to_string(number);
	if (w.manualFire) tags += (tags.empty() ? "" : ", ") + std::string("manual fire");
	if (!tags.empty()) out += " (" + tags + ")";
	if (count > 1) out += " x" + std::to_string(count);
	return out;
}
inline std::string WeaponStats(const Weapon& w) {
	const auto& s = w.silo;
	if (s.set && ((s.innerDamage > 0.0f && s.innerRadius > 0.0f) || s.damage > 0.0f)) {
		std::string out = s.innerDamage > 0.0f && s.innerRadius > 0.0f ? AreaText(s.innerDamage, s.innerRadius, s.outerDamage, s.outerRadius)
			: AreaText(s.damage, s.radius, 0.0f, 0.0f);
		out.front() = 'D';
		return out + ", " + RangeText(s.rangeMin, s.rangeMax > 0.0f ? s.rangeMax : MapUnits(w.range));
	}
	std::string out = "Damage " + CardNumber(ShotDamage(w));
	if (Shots(w) > 1.0f) out += " x" + Whole(Shots(w));
	// DESIGN: 4 elmos is the engine's radius for a weapon that states no area (WeaponDef areaOfEffect 8), not a splash
	if (w.splash > 4.0f) out += ", splash " + Distance(MapUnits(w.splash));
	if (w.category != "kamikaze") {
		out += ", " + RangeText(MapUnits(w.minRange), MapUnits(w.range)) + ", every " + CardNumber(Reload(w)) + "s";
	} else {
		out += ", " + RangeText(MapUnits(w.minRange), MapUnits(w.range));
	}
	if (const float dps = Dps(w); dps > 0.0f) out += ", " + CardNumber(dps) + "/s";
	if (!w.damageType.empty()) out += ", " + w.damageType;
	return out;
}
// the energy a shot takes and the missile's price; empty: neither
inline std::vector<std::string> WeaponCosts(const Weapon& w) {
	std::vector<std::string> out;
	if (w.chargeEnergy > 0.0f) out.push_back("Charge cost: Power " + AmountText(w.chargeEnergy)
		+ (w.chargeDrain > 0.0f ? " (" + AmountText(w.chargeDrain) + "/s)" : ""));
	if (w.silo.set && (w.silo.mass > 0.0f || w.silo.energy > 0.0f))
		out.push_back("Missile cost: Material " + AmountText(w.silo.mass) + ", Power " + AmountText(w.silo.energy)
			+ (w.silo.work > 0.0f ? ", work " + CardNumber(w.silo.work) : ""));
	return out;
}

// PARITY:lua ui/game/unitviewDetail.lua:560-579, 683-693: totals by kind, only for a unit with more than one weapon. Its death weapons and
// those of its upgrades are counted for that, and add nothing
struct Totals { float direct = 0, indirect = 0, naval = 0, air = 0; };
inline Totals TotalsOf(const std::vector<Weapon>& weapons, size_t deaths) {
	Totals out;
	if (weapons.size() + deaths < 2) return out;
	for (const auto& w: weapons) {
		if (!w.upgrade.empty() || w.apart) continue;
		float* sum = w.category == "direct" ? &out.direct : w.category == "indirect" || w.category == "bomb" ? &out.indirect
			: w.category == "antinaval" ? &out.naval : w.category == "antiair" ? &out.air : nullptr;
		if (sum != nullptr) *sum += Dps(w);
	}
	return out;
}

inline std::vector<std::string> DeathLines(const Def& d) {
	std::vector<std::string> out;
	for (const auto& b: d.deaths) {
		if (b.damage <= 0.0f && b.alsoDamage <= 0.0f) continue;
		out.push_back("On death: " + AreaText(b.damage, MapUnits(b.radius), b.alsoDamage, MapUnits(b.alsoRadius)));
	}
	return out;
}

// every weapon's lines: those the unit is built with, their totals, death weapons, then what upgrades bring
inline std::vector<CardLine> WeaponLines(const Def& d) {
	std::vector<CardLine> out;
	const auto weapons = CardWeapons(d);
	struct Group { const Weapon* w; std::string head, stats; int count, number; };
	std::vector<Group> groups;                     // alike weapons share a line; unlike ones of one title are numbered
	for (const bool upgrades: {false, true}) {
		for (const auto& w: weapons) {
			if (w.upgrade.empty() == upgrades) continue;
			const auto head = WeaponHead(w, 1, 0), stats = WeaponStats(w);
			const auto at = std::find_if(groups.begin(), groups.end(), [&](const Group& g) {
				return g.w->upgrade.empty() != upgrades && g.head == head && g.stats == stats;
			});
			if (at != groups.end()) ++at->count;
			else groups.push_back({&w, head, stats, 1, 0});
		}
	}
	for (auto& g: groups) {
		int before = 0, all = 0;
		for (const auto& other: groups) {
			if (other.w->title != g.w->title) continue;
			++all;
			if (&other <= &g) ++before;
		}
		if (all > 1) g.number = before;
	}
	const auto list = [&](bool upgrades) {
		bool first = true;
		for (const auto& g: groups) {
			if (g.w->upgrade.empty() == upgrades) continue;
			if (upgrades && first) out.push_back({LineKind::Upgrade, "With upgrades:"});
			first = false;
			out.push_back({LineKind::Head, WeaponHead(*g.w, g.count, g.number)});
			out.push_back({LineKind::Stat, g.stats});
			for (auto& cost: WeaponCosts(*g.w)) out.push_back({LineKind::Charge, std::move(cost)});
		}
	};
	list(false);
	const auto totals = TotalsOf(weapons, d.deaths.size());
	const auto total = [&](const char* what, float v) { if (v > 0.0f) out.push_back({LineKind::Total, std::string(what) + " damage a second: " + CardNumber(v)}); };
	total("Direct fire", totals.direct);
	total("Indirect fire", totals.indirect);
	total("Anti-naval", totals.naval);
	total("Anti-air", totals.air);
	for (auto& line: DeathLines(d)) out.push_back({LineKind::Death, std::move(line)});
	list(true);
	return out;
}

// ------------------------------------------------------------------ abilities and engineering
// PARITY:lua ui/game/unitviewDetail.lua:229-434, 459-486: one line an ability, with its numbers. The keys of
// customParams.abilities are worded by the game's hud.ability.<key>; facts the list leaves out are added.
// `word`(key, fallback) gives a text.
template <class Word> std::vector<std::string> AbilityLines(const Def& d, const Word& word) {
	std::vector<std::string> keys;
	const std::string list = d.Param("abilities");
	for (size_t at = 0; at < list.size();) {
		const size_t end = std::min(list.find(',', at), list.size());
		if (end > at) keys.push_back(list.substr(at, end - at));
		at = end + 1;
	}
	const auto has = [&](const char* key) { return std::find(keys.begin(), keys.end(), key) != keys.end(); };
	const auto add = [&](const char* key, bool fact) { if (fact && !has(key)) keys.push_back(key); };
	const auto number = [&](const char* key) { return d.Number(key).value_or(0.0f); };
	const auto intel = IntelOf(d, {});
	const float stealth = std::max(intel.stealthRadar, intel.stealthSonar);
	const float shield = d.Param("shd_by_upgrade") == "1" ? 0.0f : number("shd_max_health");
	add("flies", d.canFly);
	add("land_and_water", d.floats && d.canMove && !has("hover"));
	add("radar", intel.radar > 0.0f);
	add("sonar", intel.sonar > 0.0f);
	add("deep_sensor", intel.omni > 0.0f);
	add("jamming", d.jammer > 0);
	add("stealth_field", stealth > 0.0f);
	add("cloak", d.canCloak);
	add(d.Param("shd_kind") == "personal" ? "own_shield" : "area_shield", shield > 0.0f && !has("own_shield") && !has("area_shield"));
	add("transport", d.CargoTransport());
	add("carrier", number("spc_carry_storage_slots") > 0.0f);
	add("aircraft_repair", number("spc_dock_slots") > 0.0f);
	add("factory", d.factory && d.ProductionFactory());
	add("self_detonation", d.canKamikaze && !has("suicide_weapon") && !has("volatile"));

	std::vector<std::string> out;
	for (const auto& key: keys) {
		std::string numbers;
		const auto say = [&](const std::string& part) { numbers += (numbers.empty() ? "" : ", ") + part; };
		const auto figure = [&](const char* label, float v, const char* unit) { if (v > 0.0f) say(std::string(label) + " " + CardNumber(v) + unit); };
		const auto distance = [&](const char* label, float mu) { if (mu > 0.0f) say(std::string(label) + " " + Distance(mu)); };
		if (key == "radar") distance("radius", intel.radar);
		else if (key == "sonar") distance("radius", intel.sonar);
		else if (key == "deep_sensor") distance("radius", intel.omni);
		else if (key == "jamming") distance("radius", MapUnits(static_cast<float>(d.jammer)));
		else if (key == "cloak") distance("field radius", intel.cloakField);
		else if (key == "stealth_field") distance("radius", stealth);
		else if ((key == "own_shield" || key == "area_shield") && shield > 0.0f) {
			if (key == "area_shield") distance("radius", number("shd_radius"));
			figure("strength", shield, "");
			figure("regeneration", number("shd_regen_rate"), "/s");
			figure("recharge", number("shd_recharge_time"), " s");
		} else if (key == "transport") {
			if (d.params.contains("spc_slots_small") || d.params.contains("spc_slots_medium") || d.params.contains("spc_slots_large"))
				say("small " + Whole(number("spc_slots_small")) + ", medium " + Whole(number("spc_slots_medium")) + ", large " + Whole(number("spc_slots_large")));
			else if (d.transportCapacity > 0) say("capacity " + std::to_string(d.transportCapacity));
		} else if (key == "carrier") {
			if (const float v = number("spc_carry_storage_slots"); v > 0.0f) say("storage " + Whole(v));
		} else if (key == "aircraft_repair") {
			if (const float v = number("spc_dock_slots"); v > 0.0f) say("docking slots " + Whole(v));
			figure("repair", number("spc_dock_repair_amount"), "/s");
		} else if (key == "factory") figure("build rate", d.buildSpeed, "");
		else if (key == "flies") {
			figure("speed", MapUnits(d.speed), "");
			if (d.turnRate > 0.0f) say("turn rate " + Whole(d.turnRate));
		} else if (key == "missile_turnback") {
			distance("radius", number("spc_redirect_range"));
			figure("every", number("spc_redirect_period"), " s");
		}
		std::string fallback = key;
		std::replace(fallback.begin(), fallback.end(), '_', ' ');
		std::string line = word("hud.ability." + key, fallback);
		if (!numbers.empty()) line += " - " + numbers;
		out.push_back(std::move(line));
	}
	return out;
}

// PARITY:lua ui/game/unitviewDetail.lua:487-509: build rate, build radius and the orders an engineer takes; empty: none
inline std::vector<std::string> EngineeringLines(const Def& d) {
	if (!d.builder || d.buildSpeed <= 0.0f || (d.factory && !d.params.contains("spc_drones"))) return {};
	std::string head = "Engineering - build rate " + CardNumber(d.buildSpeed);
	if (d.buildDistance > 0.0f) head += ", radius " + Distance(MapUnits(d.buildDistance));
	std::string orders = "Assist";
	if (d.options > 0) orders += ", Build";
	if (d.repairSpeed > 0.0f) orders += ", Repair";
	if (d.reclaimSpeed > 0.0f) orders += ", Reclaim";
	if (d.captureSpeed > 0.0f) orders += ", Capture";
	return {head, orders};
}

// ------------------------------------------------------------------ movement
// PARITY:lua ui/game/unitviewDetail.lua:789-806: speed, reverse, acceleration and turn rate for what drives or sails;
// an aircraft's speed and turn are with its flying ability. Map units.
inline std::vector<std::string> MoveLines(const Def& d) {
	std::vector<std::string> out;
	if (d.speed <= 0.0f) return out;
	std::string line = "speed " + CardNumber(MapUnits(d.speed));
	if (!d.canFly) line += ", reverse " + CardNumber(MapUnits(d.reverseSpeed)) + ", acceleration " + CardNumber(MapUnits(d.acceleration))
		+ ", turn rate " + Whole(d.turnRate);
	out.push_back(std::move(line));
	if (d.transportSlow > 0.0f) out.push_back("Slows its transport by " + Fmt("%.2f", MapUnits(d.transportSlow)));
	return out;
}

// ------------------------------------------------------------------ armour
inline std::string ArmourClass(const Def& d) {
	for (const char* key: {"armour_class", "cmb_armour_class", "armour_profile"}) if (d.params.contains(key)) return d.Param(key);
	return "unassigned";
}
// the multipliers that are not neutral, sorted by their text
inline std::string ArmourLine(const std::vector<std::pair<std::string, float>>& multipliers) {
	std::vector<std::string> parts;
	for (const auto& [type, m]: multipliers) if (std::abs(m - 1.0f) > 1e-6f) parts.push_back(type + " " + InfoNumber(m) + "x");   // DESIGN: unit_info.lua's tolerance
	std::sort(parts.begin(), parts.end());
	std::string out;
	for (const auto& p: parts) out += (out.empty() ? "" : ", ") + p;
	return out;
}

} // namespace KT1::Core::HudKit

#endif
