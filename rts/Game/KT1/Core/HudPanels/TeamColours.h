/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The current palette supplies the team colours and the defaults for the three relation roles.
#ifndef KT1_CORE_HUD_PANELS_TEAM_COLOURS_H
#define KT1_CORE_HUD_PANELS_TEAM_COLOURS_H

#include <array>
#include <string_view>

namespace KT1::Core::HudPanels {

using TeamRgb = std::array<float, 3>;

inline std::string_view TeamRole(int team, int mine, bool allied) {
	return team == mine ? "self" : allied ? "ally" : "enemy";
}

// 18-178 overrides 20-093. "default" and "palette" inherit the next choice.
inline constexpr std::array<std::string_view, 9> ROLE_CHOICES{"default", "green", "blue", "yellow", "orange", "red", "purple", "cyan", "white"};
inline std::string_view NextChoice(std::string_view current, bool back) {
	size_t i = 0;
	while (i < ROLE_CHOICES.size() && ROLE_CHOICES[i] != current) ++i;
	if (i == ROLE_CHOICES.size()) i = 0;
	return ROLE_CHOICES[(i + (back ? ROLE_CHOICES.size() - 1 : 1)) % ROLE_CHOICES.size()];
}
inline TeamRgb RoleColour(TeamRgb palette, std::string_view interfacePick, std::string_view accessPick) {
	struct Pick { std::string_view name; TeamRgb rgb; };
	static constexpr Pick PICKS[] = {   // PLACEHOLDER: the colours on offer
		{"green", {0.25f, 0.85f, 0.3f}}, {"yellow", {0.95f, 0.85f, 0.25f}}, {"red", {0.9f, 0.25f, 0.2f}},
		{"blue", {0.25f, 0.5f, 0.95f}}, {"cyan", {0.3f, 0.85f, 0.9f}}, {"purple", {0.7f, 0.35f, 0.9f}},
		{"orange", {0.95f, 0.55f, 0.15f}}, {"white", {0.95f, 0.95f, 0.95f}}};
	for (const auto choice: {interfacePick, accessPick})
		for (const auto& pick: PICKS) if (pick.name == choice) return pick.rgb;
	return palette;
}

} // namespace KT1::Core::HudPanels
#endif
