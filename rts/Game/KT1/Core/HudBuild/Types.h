/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Bulkhead stage 6: the types a builder's structures are sorted into, their fixed letters and the short cost. No engine include.

#pragma once

#include "../HudKit/UnitText.h"
#include "Game/KT1/Core/HudKit/Amount.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudBuild {

enum Group { FACTORIES, ECONOMY, DEFENCE, SENSORS, SUPPORT, SUPERS, SLOTS, SAVED, GROUPS };   // the upper line's order
// DESIGN (owner 2026-12-26, decision 2): fixed also when a type is hidden
inline constexpr std::string_view GROUP_KEYS = "qwertiyu";
inline constexpr std::array GROUP_LABEL{"Factories", "Economy", "Defence", "Sensors", "Support", "T4", "Upgrades", "Templates"};
inline constexpr std::array GROUP_ICON{"t-factory", "t-res1", "t-defence", "t-intel", "t-support", "t-t4", "upgrade", "t-tpl"};
// a submenu's letters, left to right and top to bottom; B leaves the mode
inline constexpr std::string_view ITEM_KEYS = "qwertyuiopasdfghjklzxcvnm";

// The building kind in a definition's name ("t2_sfac_land_a": "sfac"), as the mock-up's list (docs/ui/concepts/src/build.py).
// Decision 6: omni sensor under Sensors, strategic defence and launcher under Defence, gate, air pad and station under Support.
inline std::optional<Group> GroupOfKind(std::string_view name) {
	const auto first = name.find('_');
	if (first == std::string_view::npos) return std::nullopt;
	auto kind = name.substr(first + 1);
	if (kind.starts_with("nav_sonar")) return SENSORS;
	kind = kind.substr(0, kind.find('_'));
	constexpr std::array<std::pair<std::string_view, Group>, 27> KINDS{{
		{"fac", FACTORIES}, {"sfac", FACTORIES},
		{"pgen", ECONOMY}, {"mex", ECONOMY}, {"hydro", ECONOMY}, {"estor", ECONOMY}, {"mstor", ECONOMY}, {"mfab", ECONOMY},
		{"pd", DEFENCE}, {"aa", DEFENCE}, {"torp", DEFENCE}, {"wall", DEFENCE}, {"shield", DEFENCE}, {"arty", DEFENCE},
		{"tml", DEFENCE}, {"abm", DEFENCE}, {"sabm", DEFENCE}, {"strike", DEFENCE},
		{"radar", SENSORS}, {"sonar", SENSORS}, {"counter", SENSORS}, {"omni", SENSORS}, {"optics", SENSORS},
		{"airpad", SUPPORT}, {"engstn", SUPPORT}, {"gate", SUPPORT}, {"spc", SUPPORT},
	}};
	for (const auto& [word, group]: KINDS) if (kind == word) return group;
	return std::nullopt;
}
// superTier: the tier 4 tab. An unknown kind stays buildable, under Support.
inline Group GroupOf(std::string_view name, bool superTier) { return superTier ? SUPERS : GroupOfKind(name).value_or(SUPPORT); }

} // namespace KT1::Core::HudBuild
