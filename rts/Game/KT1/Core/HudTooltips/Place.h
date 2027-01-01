/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05 tooltips: the description table, the title with its key, and the placement (hud_tooltips.lua). No engine include.

#ifndef KT1_CORE_HUD_TOOLTIPS_PLACE_H
#define KT1_CORE_HUD_TOOLTIPS_PLACE_H

#include "../HudKit/Format.h"

#include <functional>
#include <utility>

namespace KT1::Core::HudTooltips {

constexpr float GAP = 6.0f;           // PLACEHOLDER: dp between control and tooltip
constexpr int DEPTH = 8;              // DESIGN: parents searched for a tip
constexpr float FADE_RATE = 4.0f;     // PARITY: tooltip.lua alpha += dt*4 (0.25 s fade-in)

// the shown tip's alpha after dt seconds; a new or hidden tip starts again at 0
inline float FadeIn(float alpha, float dt) {
	const float a = alpha + (dt > 0.0f ? dt : 0.0f) * FADE_RATE;
	return a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
}

// placeholder wording (UI-BUILD-NOTES 6), keyed by action id
inline constexpr std::pair<std::string_view, std::string_view> DESC[]{
	{"move", "Click a destination. Hold Shift to queue another move."},
	{"attack", "Click a target or drag a circle for an area. Right-click this button to change target priority."},
	{"fight", "Move, engaging enemies on the way."}, {"patrol", "Patrol between points."}, {"stop", "Clear orders."},
	{"guard", "Follow and protect a unit."}, {"menu", "Game menu."}, {"relations", "Allies, enemies and sharing."},
	{"pause", "Pause the game for everyone."}, {"score", "Score board."}, {"hideui", "Hide the interface."},
	{"repair", "Restore a unit's health, or help build it."},
	{"reclaim", "Take materials and power from a wreck, rock or unit."},
	{"capture", "Take an enemy unit over."},
	{"manualfire", "Click a target for a special shot. Right-click this button to toggle automatic shots."},
	{"firestate", "Choose when the unit fires on its own."},
	{"repeat", "Run the order queue over and over."},
	{"onoff", "Switch the unit's function on or off."},
	{"selfd", "Destroy the unit after a short countdown."},
	{"wait", "Hold the order queue until pressed again."},
	{"loadunits", "Pick units up with a transport."},
	{"unloadunits", "Set carried units down at a point."},
	{"load_units", "Pick units up with a transport."},
	{"unload_units", "Set carried units down at a point."},
	{"ferry", "Set a route for transports to carry units."},
	{"pauseunit", "Pause or resume production, construction or an upgrade."},
	{"dive", "Switch between diving and surfacing. Right-click this button to toggle automatic surfacing."},
	{"autosurface", "Switch automatic surfacing on or off."},
	{"drone_assist", "Click to select the drone. Right-click this button to toggle automatic assistance."},
	{"silobuild", "Build one missile. Right-click this button to toggle automatic building."},
	{"drone_rebuild", "Replace a lost drone."},
	{"factory_rally", "Set where finished units gather. Hold Shift to add a point."},
	{"factory_patrol", "Set where finished units patrol. Hold Shift to add a point."},
	{"cmd_shot_auto", "Switch automatic special shots on or off."},
	{"cmd_teleport", "Choose a destination for teleportation."},
	{"dock", "Send the aircraft to a staging pad."},
	{"callcarrier", "Request a transport for the selected units."},
	{"eco_upgrade", "Upgrade the selected structure."},
	{"eco_enhance", "Enhance the selected unit."},
	{"ord_attack_move", "Move and engage enemies along the way."},
	{"ecooverlay", "Show each unit's net Material and Power per second."},
	{"ping_alert", "Click a location to alert your allies. Right-click to cancel."},
	{"ping_move", "Click a destination to suggest a move to your allies. Right-click to cancel."},
	{"ping_attack", "Click a location to suggest an attack to your allies. Right-click to cancel."},
	{"marker", "Click a location and enter a name. Ctrl-drag your marker to move it or Ctrl-click to delete it."},
	{"missilelaunch", "Launch a stored missile at a target."},
	{"strategiclaunch", "Launch a stored strategic missile."},
	{"screenshot", "Save a picture of the screen."},
	{"pausegame", "Pause the game for everyone."},
};

// text: the player's words for a key, empty for none (UI/HudData Plain). An upgrade's own words are "hud.upgrade_tip.<id>".
inline std::string Description(std::string_view action, const std::function<std::string(const std::string& key)>& text = {}) {
	constexpr std::string_view UPGRADE = "cmd_upgrade_";
	for (const auto& [id, text]: DESC) if (id == action) return std::string(text);
	if (action.starts_with("toggle_")) return "Switch this ability on or off for the selected units.";
	if (action.starts_with("cmd_upgrade_remove_")) return "Remove the upgrade installed in this slot.";
	if (action.starts_with(UPGRADE)) {
		auto own = text ? text("hud.upgrade_tip." + HudKit::Lower(action.substr(UPGRADE.size()))) : std::string();
		return own.empty() ? "Install this upgrade on the selected units." : own;
	}
	return {};
}

inline bool Allowed(bool hidden, bool enabled, bool forced = false) {
	return !hidden && (enabled || forced);
}
inline bool Ready(float elapsed, float delay) {
	return elapsed >= delay;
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

// Keep the tip horizontally aligned with its control but clear of the open panel.
// Use measured pixels so extra lines, UI scale and a moved clock are handled together.
inline std::pair<int, int> PlaceFlyout(Box anchor, const Box& menu, float w, float h, float scale, float vw, float vh) {
	const float bottom = std::max(anchor.top + anchor.height, menu.top + menu.height);
	anchor.top = std::min(anchor.top, menu.top);
	anchor.height = bottom - anchor.top;
	auto [left, top] = Place(anchor, w, h, scale, vw, vh);
	if (top + h <= anchor.top || top >= bottom) return {left, top};

	// Short windows can lack space above and below. Use the roomier side of both boxes.
	const float lo = std::min(menu.left, anchor.left);
	const float hi = std::max(menu.left + menu.width, anchor.left + anchor.width);
	const float x = lo > vw - hi ? std::floor(lo - w - GAP * scale) : std::ceil(hi + GAP * scale);
	return {static_cast<int>(std::max(0.0f, std::min(vw - w, x))), top};
}

} // namespace KT1::Core::HudTooltips

#endif
