/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Which in-match document the HUD opens, and the scale rules that go with it. No engine include.

#ifndef KT1_CORE_HUD_HOST_LOOK_H
#define KT1_CORE_HUD_HOST_LOOK_H

#include "HudHostRules.h"

#include <string_view>

namespace KT1::Core::HudHost {

// DESIGN (owner 2026-12-26): Bulkhead beside the glass look until it is accepted in play
enum class Look { Glass, Bulkhead };

inline constexpr const char* LOOK_KEY = "hudlook";   // the profile's field

// The resources' panel of Bulkhead: `new` has the figures and a panel of levels, `classic` all figures in one panel
inline constexpr const char* RESOURCES_KEY = "ecolook";
inline bool ClassicResources(std::string_view saved) { return saved == "classic"; }

// anything but the one word is the glass look: an old, a damaged and a missing setting alike
inline Look LookOf(std::string_view saved) { return saved == "bulkhead" ? Look::Bulkhead : Look::Glass; }

// owner 2026-12-31: the menu asks once which look the player wants. Only a player's own start carries the marker, so no test run,
// match or replay ever waits for an answer.
inline constexpr const char* ASK_OPTION = "ask_look";     // the mod option of the player's launcher
inline constexpr const char* ASKED_KEY = "lookAsked";     // the front end's field, once the question is closed
inline bool AskLook(std::string_view marker, bool asked) { return marker == "1" && !asked; }

inline const char* DocumentPath(Look look) { return look == Look::Bulkhead ? "LuaUI/hud/bulkhead.rml" : "LuaUI/hud/hud.rml"; }

// DESIGN: Bulkhead's 125 % below 900 px keeps its smallest text at 12 px, so it needs no floor of its own; it fits 1280 x 720 dp
// whatever the resource panel's height is (its places do not stack in one column).
inline ScaleRules RulesOf(Look look) {
	ScaleRules rules;
	if (look == Look::Bulkhead) rules.cFloor = 0.0f;
	return rules;
}

// opens the wanted document, else the glass one; nothing when neither opens
template<typename Open>
std::optional<Look> OpenLook(Look wanted, Open open) {
	if (open(wanted)) return wanted;
	if (wanted != Look::Glass && open(Look::Glass)) return Look::Glass;
	return std::nullopt;
}

} // namespace KT1::Core::HudHost

#endif
