/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Dev Mode on the HUD (owner request 2026-10-29; gamedata/dev_mode_lists.lua has the synced side's lists): the faction of a unit
// definition, what the tray may list and the tag its cells carry. No engine include.

#ifndef KT1_CORE_HUD_BUILD_DEV_MODE_H
#define KT1_CORE_HUD_BUILD_DEV_MODE_H

#include "Game/KT1/Core/HudKit/UnitText.h"

#include <algorithm>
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

} // namespace KT1::Core::DevMode

#endif
