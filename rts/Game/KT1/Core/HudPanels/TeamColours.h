/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The current palette supplies the team colours and the defaults for the relation roles.
#ifndef KT1_CORE_HUD_PANELS_TEAM_COLOURS_H
#define KT1_CORE_HUD_PANELS_TEAM_COLOURS_H

#include <array>
#include <string>
#include <string_view>

namespace KT1::Core::HudPanels {

using TeamRgb = std::array<float, 3>;

inline std::string_view TeamRole(int team, int mine, bool allied, bool neutral = false) {
	return team == mine ? "self" : neutral ? "neutral" : allied ? "ally" : "enemy";
}

// Number allies and enemies separately, in army order. Civilian and neutral armies share one choice.
struct RoleSlots {
	int allies = 0, enemies = 0;
	int Next(std::string_view role) {
		return role == "ally" ? ++allies : role == "enemy" ? ++enemies : 0;
	}
};
inline std::string RoleKey(std::string_view role, int slot = 0) {
	return "relcol_" + std::string(role) + (slot > 0 ? std::to_string(slot) : "");
}

// A numbered slot inherits its role's choice, then the accessibility setting, then the palette.
inline constexpr std::array<std::string_view, 9> ROLE_CHOICES{"default", "green", "blue", "yellow", "orange", "red", "purple", "cyan", "white"};
inline std::string_view NextChoice(std::string_view current, bool back) {
	size_t i = 0;
	while (i < ROLE_CHOICES.size() && ROLE_CHOICES[i] != current) ++i;
	if (i == ROLE_CHOICES.size()) i = 0;
	return ROLE_CHOICES[(i + (back ? ROLE_CHOICES.size() - 1 : 1)) % ROLE_CHOICES.size()];
}
inline TeamRgb RoleColour(TeamRgb palette, std::string_view interfacePick, std::string_view accessPick, std::string_view slotPick = {}) {
	struct Pick { std::string_view name; TeamRgb rgb; };
	static constexpr Pick PICKS[] = {   // PLACEHOLDER: the colours on offer
		{"green", {0.25f, 0.85f, 0.3f}}, {"yellow", {0.95f, 0.85f, 0.25f}}, {"red", {0.9f, 0.25f, 0.2f}},
		{"blue", {0.25f, 0.5f, 0.95f}}, {"cyan", {0.3f, 0.85f, 0.9f}}, {"purple", {0.7f, 0.35f, 0.9f}},
		{"orange", {0.95f, 0.55f, 0.15f}}, {"white", {0.95f, 0.95f, 0.95f}}};
	for (const auto choice: {slotPick, interfacePick, accessPick})
		for (const auto& pick: PICKS) if (pick.name == choice) return pick.rgb;
	return palette;
}

} // namespace KT1::Core::HudPanels
#endif
