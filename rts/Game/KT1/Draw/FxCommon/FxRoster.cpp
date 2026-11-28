/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 EFFECTS draw: roster lookups (LUA-FREE D03; the lookups of gamedata/fx_factions.lua).

#include "Game/KT1/Draw/FxCommon/FxRoster.h"

#include <algorithm>

namespace KT1::FxDraw {

void BuildKeys(KeyTable& table, const std::vector<std::string>& names) {
	table.entries.clear();
	table.entries.reserve(names.size());
	for (size_t i = 0; i < names.size() && i < Core::Fx::NO_KEY; i++)
		table.entries.push_back({names[i], static_cast<RosterKey>(i)});
	std::stable_sort(table.entries.begin(), table.entries.end(),
		[](const KeyTable::Entry& a, const KeyTable::Entry& b) { return a.name < b.name; });
}

RosterKey KeyOf(const KeyTable& table, std::string_view name) {
	const auto it = std::lower_bound(table.entries.begin(), table.entries.end(), name,
		[](const KeyTable::Entry& e, std::string_view n) { return std::string_view(e.name) < n; });
	return (it != table.entries.end() && it->name == name) ? it->key : Core::Fx::NO_KEY;
}

const FactionLook& LookOfFaction(const RosterConfig& roster, Faction faction) {
	static const FactionLook none;
	const size_t i = static_cast<size_t>(faction);
	return i < roster.factions.size() ? roster.factions[i] : none;
}

Rgb ColourOf(const FactionLook& look, PaletteRole role) {
	const float* c = look.main;
	switch (role) {
		case PaletteRole::Core: c = look.core; break;
		case PaletteRole::Spark: c = look.spark; break;
		case PaletteRole::Smoke: c = look.smoke; break;
		case PaletteRole::Shock: c = look.shock; break;
		case PaletteRole::Ichor: c = look.ichor; break;
		case PaletteRole::Alt: c = look.alt; break;
		default: break;
	}
	return {c[0], c[1], c[2]};
}

PaletteRole RoleOf(std::string_view name) {
	static constexpr std::string_view names[] = {"main", "core", "spark", "smoke", "shock", "ichor", "alt"};
	static_assert(std::size(names) == static_cast<size_t>(PaletteRole::Count));
	for (size_t i = 0; i < std::size(names); i++)
		if (names[i] == name) return static_cast<PaletteRole>(i);
	return PaletteRole::Main;
}

} // namespace KT1::FxDraw
