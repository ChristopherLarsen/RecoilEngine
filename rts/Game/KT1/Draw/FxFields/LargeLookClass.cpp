/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free: which look a launcher has, by its unit name (LargeLook.h). Apart from the reading of the table, so the native cases link.

#include "Game/KT1/Draw/FxFields/LargeLook.h"

#include <string_view>

namespace KT1::FxFields {
namespace {

bool Lower(char c) { return c >= 'a' && c <= 'z'; }

// the faction slot letter of a unit name: name:match("_(%l)$") or name:match("_(%l)_"); 0: none
char SlotOf(const std::string& s) {
	if (s.size() >= 2 && s[s.size() - 2] == '_' && Lower(s.back())) return s.back();   // DESIGN: the last two characters
	for (size_t i = 0; i + 2 < s.size(); ++i) {                                        // DESIGN: "_x_"
		if (s[i] == '_' && Lower(s[i + 1]) && s[i + 2] == '_') return s[i + 1];        // DESIGN
	}
	return 0;
}

} // namespace

const FlightClass* LargeLook::ClassOf(const std::string& name) const {
	// DATA: the pack's order of the factions, a y x z (gamedata/fx_stm.lua ClassOf): B and F are the Grey's, C and G the Arachnids'
	static constexpr std::string_view SLOTS = "ayxz", LAND = "ABCD", SEA = "EFGH";
	// PARITY: projectiles/TIFMissileNukeCDR has the missile submarine's beam and trails (TIFMissileNuke02), so the class of its launcher
	if (name == "hum_cmd_01") return ClassOf("t3_nav_strikesub_a");
	const char slot = SlotOf(name);
	const size_t i = slot != 0 ? SLOTS.find(slot) : std::string_view::npos;
	if (i == std::string_view::npos) return nullptr;
	const bool sea = name.find("nav") != std::string::npos || name.find("sub") != std::string::npos || name.find("batt") != std::string::npos;
	const auto at = classes.find(std::string(1, sea ? SEA[i] : LAND[i]));
	return at != classes.end() ? &at->second : nullptr;
}

const MissileLook* LargeLook::MissileOf(MissileKind kind, const std::string& name) const {
	const auto at = missiles.find({kind, name});
	return at != missiles.end() ? &at->second : nullptr;
}

std::string LargeLook::TreeOf(const std::string& name) const {
	if (const auto own = trees.find(name); own != trees.end()) return own->second;
	const char slot = SlotOf(name);
	const auto at = slot != 0 ? trees.find(std::string(1, slot)) : trees.end();
	return at != trees.end() ? at->second : std::string();
}

DefenceShotLook LargeLook::ShotOf(const std::string& name) const {
	const auto at = shots.find(SlotOf(name));
	return at != shots.end() ? at->second : DefenceShotLook{};
}

} // namespace KT1::FxFields
