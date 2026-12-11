/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05 tooltips: the description table, the title with its key, and the placement (hud_tooltips.lua). No engine include.

#ifndef KT1_CORE_HUD_TOOLTIPS_PLACE_H
#define KT1_CORE_HUD_TOOLTIPS_PLACE_H

#include "../HudKit/Format.h"

#include <array>
#include <utility>

namespace KT1::Core::HudTooltips {

constexpr float GAP = 6.0f;           // PLACEHOLDER: dp between control and tooltip
constexpr int DEPTH = 8;              // DESIGN: parents searched for a tip

// placeholder wording (UI-BUILD-NOTES 6), keyed by action id
inline constexpr std::array<std::pair<std::string_view, std::string_view>, 27> DESC{{
	{"move", "Move to a point. Shift queues."}, {"attack", "Attack a unit or the ground; drag a circle for an area."},
	{"fight", "Move, engaging enemies on the way."}, {"patrol", "Patrol between points."}, {"stop", "Clear orders."},
	{"guard", "Follow and protect a unit."}, {"menu", "Game menu."}, {"relations", "Allies, enemies and sharing."},
	{"pause", "Pause the game for everyone."}, {"score", "Score board."}, {"hideui", "Hide the interface."},
	{"repair", "Restore a unit's health, or help build it."},
	{"reclaim", "Take materials and power from a wreck, rock or unit."},
	{"capture", "Take an enemy unit over."},
	{"manualfire", "Fire the special weapon at a point you choose."},
	{"firestate", "Choose when the unit fires on its own."},
	{"movestate", "Choose how far the unit chases."},
	{"repeat", "Run the order queue over and over."},
	{"onoff", "Switch the unit's function on or off."},
	{"selfd", "Destroy the unit after a short countdown."},
	{"wait", "Hold the order queue until pressed again."},
	{"load_units", "Pick units up with a transport."},
	{"unload_units", "Set carried units down at a point."},
	{"missilelaunch", "Launch a stored missile at a target."},
	{"strategiclaunch", "Launch a stored strategic missile."},
	{"screenshot", "Save a picture of the screen."},
	{"pausegame", "Pause the game for everyone."},
}};

inline std::string Description(std::string_view action) {
	for (const auto& [id, text]: DESC) if (id == action) return std::string(text);
	return {};
}

inline std::string Title(const std::string& title, const std::string& key) {
	return key.empty() ? title : title + " (" + HudKit::PrettyKey(key) + ")";
}

struct Box { float left, top, width, height; };
// above the control, below when there is no room, centred, snapped inside the view
inline std::pair<int, int> Place(const Box& el, float tipWidth, float tipHeight, float scale, float viewWidth, float viewHeight) {
	const float gap = GAP * scale;
	const float centre = el.left + el.width / 2.0f;
	float top = el.top - tipHeight - gap;
	if (top < 0.0f) top = el.top + el.height + gap;
	const float left = std::max(0.0f, std::min(viewWidth - tipWidth, centre - tipWidth / 2.0f));
	top = std::max(0.0f, std::min(viewHeight - tipHeight, top));
	return {static_cast<int>(std::floor(left)), static_cast<int>(std::floor(top))};
}

} // namespace KT1::Core::HudTooltips

#endif
