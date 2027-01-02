/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free: which look a launcher has (LargeLook.h). Apart from the reading of the table, so the native cases link.

#include "Game/KT1/Draw/FxFields/LargeLook.h"

#include <string_view>

namespace KT1::FxFields {

const FlightClass* LargeLook::ClassOf(const Core::Ident::Unit& is) const {
	// DATA: the pack's order of the factions, a y x z (gamedata/fx_stm.lua ClassOf): B and F are the Grey's, C and G the Arachnids'
	static constexpr std::string_view SLOTS = "ayxz", LAND = "ABCD", SEA = "EFGH";
	// PARITY: projectiles/TIFMissileNukeCDR has the missile submarine's beam and trails (TIFMissileNuke02), so the class of its launcher
	const bool commander = is.Is(Core::Ident::Role::Commander);
	if (commander && is.race != Core::Ident::Race::Human) return nullptr;
	const char letter = Core::Ident::Letter(is.race);
	const size_t i = letter != 0 ? SLOTS.find(letter) : std::string_view::npos;
	if (i == std::string_view::npos) return nullptr;
	const auto at = classes.find(std::string(1, commander || is.Naval() ? SEA[i] : LAND[i]));
	return at != classes.end() ? &at->second : nullptr;
}

const MissileLook* LargeLook::MissileOf(MissileKind kind, const std::string& name) const {
	const auto at = missiles.find({kind, name});
	return at != missiles.end() ? &at->second : nullptr;
}

std::string LargeLook::TreeOf(const std::string& name, const Core::Ident::Unit& is) const {
	if (const auto own = trees.find(name); own != trees.end()) return own->second;
	const char letter = is.Is(Core::Ident::Role::Commander) ? '\0' : Core::Ident::Letter(is.race);
	const auto at = letter != 0 ? trees.find(std::string(1, letter)) : trees.end();
	return at != trees.end() ? at->second : std::string();
}

DefenceShotLook LargeLook::ShotOf(const Core::Ident::Unit& is) const {
	const auto at = shots.find(Core::Ident::Letter(is.race));
	return at != shots.end() ? at->second : DefenceShotLook{};
}

} // namespace KT1::FxFields
