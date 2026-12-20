/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The front panel's asks that run inside a match, and the native call each one goes to (zero Lua in a match).
// No engine include.

#pragma once

#include <cmath>
#include <string_view>

namespace KT1::Core::Front {

enum class InMatch { None, GroundShade, ShadowDistance, Action, ResetKeys, Restart };

inline InMatch InMatchAsk(std::string_view what) {
	if (what == "groundshade") return InMatch::GroundShade;        // the ground shade system's level
	if (what == "shadowdistance") return InMatch::ShadowDistance;  // the shadow cut setting
	if (what == "action") return InMatch::Action;                  // the key map's native handler
	if (what == "resetkeys") return InMatch::ResetKeys;            // every key back to its default
	if (what == "restart") return InMatch::Restart;                // the engine reloads with a script
	return InMatch::None;
}

// the level asked from the options screen: math.floor(tonumber(n) or 0), held to 0 .. top
inline int ShadeLevelOf(double asked, int top) {
	if (!std::isfinite(asked)) return asked > 0 ? top : 0;
	const double level = std::floor(asked);
	return level <= 0 ? 0 : level >= top ? top : static_cast<int>(level);
}

// DESIGN: a restart ask carries (kind, text, arguments, script); the script is its fourth value
constexpr int RESTART_SCRIPT = 3;

} // namespace KT1::Core::Front
