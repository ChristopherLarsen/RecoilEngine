/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Dev Mode on the HUD (owner request 2026-10-29; gamedata/dev_mode_lists.lua has the synced side's lists): the faction of a unit
// definition, what the tray may list and the tag its cells carry. No engine include.

#ifndef KT1_CORE_HUD_BUILD_DEV_MODE_H
#define KT1_CORE_HUD_BUILD_DEV_MODE_H

#include "Game/KT1/Core/HudKit/UnitText.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace KT1::Core::DevMode {

inline constexpr const char* COST = "2s · free";   // DESIGN: the card's cost and time
struct Tag { std::string_view text, colour; };
inline Tag TagOf(char faction) {                   // DESIGN 2026-10-29: short and readable on the dark cell
	switch (faction) {
		case 'a': return {"HUM", "#7fb8ff"};
		case 'x': return {"ARA", "#ff9a5c"};
		case 'y': return {"GRY", "#c9a6ff"};
		case 'z': return {"HAD", "#ff6b6b"};
		default: return {};
	}
}

inline bool Letters(std::string_view s) {
	return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
}
// the faction's letter; 0: none (test fixtures, probes, map markers)
inline char FactionOf(const HudKit::Def& def) {
	if (def.Param("test_only") == "1") return 0;
	const auto code = def.Param("eco_code");
	if (const auto dash = code.rfind('-'); code != def.name && dash != std::string::npos) {
		const auto last = code.substr(dash + 1);
		if (last == "A") return 'a';
		if (last == "X") return 'x';
		if (last == "Y") return 'y';
		if (last == "Z") return 'z';
	}
	const auto prefix = def.name.substr(0, def.name.find('_'));   // command units without a code (unitdefs_post's rule)
	if (prefix.size() == def.name.size() || !Letters(prefix)) return 0;
	if (prefix == "hum") return 'a';
	if (prefix == "ara" || prefix == "arachnid") return 'x';
	return prefix == "y" || prefix == "z" ? prefix[0] : 0;
}
// definitions with no faction (fixtures) and the army's own; own 0: only the former (owner 2026-11-04)
inline bool Allowed(const HudKit::Def& def, char own) {
	const char f = FactionOf(def);
	return f == 0 || f == own;
}

// 27-012: the cheat picker is independent of the player's normal build list.
struct SpawnFilter {
	static constexpr std::array FACTIONS{'\0', 'a', 'x', 'y', 'z'};
	enum Kind { Units, Land, Air, Naval, Structures, Props };
	static constexpr std::array KINDS{"All units", "Land", "Air", "Naval", "Structures", "Props"};
	size_t faction = 0, type = Units;
	int tier = 0;
	bool Matches(const HudKit::Def& d) const {
		if (type == Props || (faction && FactionOf(d) != FACTIONS[faction])) return false;
		const auto cls = HudKit::ClassOf(d);
		const int tech = static_cast<int>(d.Number("tier").value_or(d.Number("eco_tier").value_or(
			d.Number("techlevel").value_or(cls.tier.value_or(1)))));
		if (tier && tier != tech) return false;
		if (type == Units) return true;
		const bool naval = cls.domain == "Naval" || d.minWaterDepth > 0.0f;
		return type == (d.Structure() ? Structures : d.canFly ? Air : naval ? Naval : Land);
	}
	static bool Placeable(std::string_view name) {
		return !name.empty() && name != "all" && name.find_first_not_of("0123456789") != std::string_view::npos
			&& name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == std::string_view::npos;
	}
	static int NextArmy(const std::vector<int>& armies, int current) {
		if (armies.empty()) return current;
		const auto it = std::find(armies.begin(), armies.end(), current);
		return it == armies.end() || it + 1 == armies.end() ? armies.front() : *(it + 1);
	}
};

} // namespace KT1::Core::DevMode

#endif
