/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: which move and death sounds a unit has, and which of them one moment plays (DS-000269, DS-000270). The original
// looks for the unit's own key at each moment: the movement layer's key first, then the plain one; no key, no sound.
// No engine include.

#ifndef KT1_AUDIO_SOUND_UNIT_KEYS_H
#define KT1_AUDIO_SOUND_UNIT_KEYS_H

#include <array>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "Classify.h"
#include "Game/KT1/Data/Json.h"

namespace KT1::Audio::Rules {

// the names the table gamedata/snd_roster writes: killed, killed_hover, killed_land, explosion, destroyed, destroyed_sunk,
// and start_, stop_, loop_ with water, sub or land
using UnitKeys = std::set<std::string, std::less<>>;

// unit code -> its keys, from the table's unit_keys rows {"keys":[...], "units":[...]}
inline std::map<std::string, UnitKeys> ReadUnitKeys(const Data::Node& table) {
	std::map<std::string, UnitKeys> out;
	const auto* rows = table.Find("unit_keys");
	if (rows == nullptr) return out;
	for (const auto& row: rows->items) {
		const auto* keys = row.Find("keys");
		const auto* units = row.Find("units");
		if (keys == nullptr || units == nullptr) continue;
		UnitKeys has;
		for (const auto& key: keys->items) has.insert(key.text);
		for (const auto& unit: units->items) out[unit.text] = has;
	}
	return out;
}

// DESIGN: a unit the table does not name: what most units of its kind have
inline UnitKeys DefaultUnitKeys(const UnitFacts& f) {
	if (f.building) return {"explosion", "destroyed"};
	if (f.canFly) return {"killed", "destroyed"};
	if (f.naval) return {"killed"};
	if (f.hover) return {"killed_hover", "destroyed"};
	return {"destroyed"};
}

struct DeathPlace {
	std::string_view layer;                                // the movement layer: "land", "water", "sub", "seabed"; empty: none
	bool building = false;
	bool fellInWater = false;                              // an aircraft down over water
};
struct DeathSounds {
	std::string killed;                                    // the event at the kill; empty: none
	bool explosion = false;                                // at the kill
	bool destroyed = false;                                // when the unit is gone, after its death animation
};

// PARITY: Unit.lua OnKilled, one of three keys by layer; a mobile unit that sinks (water or sub layer, or an aircraft down in
// the water) is gone without its destroyed sound, but for a ship that waits for the sea bed (destroyed_sunk)
inline DeathSounds DeathSoundsOf(const UnitKeys& keys, const DeathPlace& at) {
	DeathSounds out;
	if (at.layer == "water" && keys.contains("killed_hover")) out.killed = "death_killed_hover";
	else if (at.layer == "land" && keys.contains("killed_land")) out.killed = "death_killed_land";
	else if (keys.contains("killed")) out.killed = "death_killed";
	out.explosion = at.building && keys.contains("explosion");
	const bool sinks = !at.building && (at.layer == "water" || at.layer == "sub" || at.fellInWater);
	out.destroyed = keys.contains(sinks ? "destroyed_sunk" : "destroyed");
	return out;
}

// PARITY: Unit.lua OnMotionHorzEventChange: the layer's own sound, else the plain one. what: "start", "stop" or "loop"
inline std::string MoveEvent(const UnitKeys& keys, std::string_view what, std::string_view layer) {
	if (what == "loop" && layer == "seabed") layer = "water";   // PARITY: underwater movement uses the water ambience
	std::string event = "move_";
	event += what;
	std::string key(what);
	key += '_';
	key += layer;
	if (!layer.empty() && keys.contains(key)) {
		event += '_';
		event += layer;
	}
	return event;
}

} // namespace KT1::Audio::Rules

#endif
