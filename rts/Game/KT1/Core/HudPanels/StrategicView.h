/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// PAN-141: the strategic view window (ui-scan). PARITY: lua.nx2:lua/ui/game/multifunction.lua:66-80, 355-552: the first overlay
// button opens a window with a group a view; the main view has Cartographic and Resources (and Split or Join, which ours leaves out:
// split view is DECIDED never), the minimap Enabled, Resources and Disable meshes. Each row is a check that changes the view at once
// and is saved in the profile.
#ifndef KT1_CORE_HUD_PANELS_STRATEGIC_VIEW_H
#define KT1_CORE_HUD_PANELS_STRATEGIC_VIEW_H

#include <array>
#include <optional>

namespace KT1::Core::HudPanels {

enum class ViewDoes { Profile, Action, MinimapWindow };   // flip the profile key; run the key's action; the overview map's own toggle
struct ViewRow {
	const char *group, *label, *key;
	bool unset;       // the row's state while the key is unset
	bool inverted;    // the key stores the opposite of the check
	ViewDoes does;
};
inline constexpr std::array<ViewRow, 5> VIEW_ROWS{{
	{"Main view", "Cartographic", "cartoview", false, false, ViewDoes::Action},             // RND-005 R1, Shift+F2
	{"Main view", "Resources", "worldresources", true, false, ViewDoes::Profile},           // 20-054
	{"Overview map", "Enabled", "minimapHidden", true, true, ViewDoes::MinimapWindow},      // KEY-MINIMAP, MM-WINDOW
	{"Overview map", "Resources", "mmresources", false, false, ViewDoes::Profile},          // MM-RESOURCES
	{"Overview map", "Hide models", "mmhidemodels", true, false, ViewDoes::Profile},        // PNG-049, the original's Disable meshes
}};
// the check of a row from the stored value (nullopt: unset)
inline constexpr bool ViewRowOn(const ViewRow& row, std::optional<bool> stored) {
	if (!stored) return row.unset;
	return row.inverted ? !*stored : *stored;
}

} // namespace KT1::Core::HudPanels

#endif
