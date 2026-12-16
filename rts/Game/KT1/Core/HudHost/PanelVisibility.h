/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01 shared HUD panel visibility from hud_core.lua.

#ifndef KT1_CORE_HUD_HOST_PANEL_VISIBILITY_H
#define KT1_CORE_HUD_HOST_PANEL_VISIBILITY_H

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudHost {

// F11 hides every layer even on a profile that retains icons when just the panels are hidden.
inline bool HideIconsWithHud(bool hideAll, bool profile) { return hideAll || profile; }

class PanelVisibility {
public:
	explicit PanelVisibility(bool hidden = false) : hidden(hidden) {}

	bool SetWanted(const std::string& id, bool on) {
		wanted.insert_or_assign(id, on);
		return hidden || !on;
	}

	bool Visible(std::string_view id) const {
		const auto found = wanted.find(id);
		return !hidden && found != wanted.end() && found->second;
	}

	template<typename SetClass>
	void SetHidden(bool on, std::optional<bool> hideAll, SetClass setClass, bool minimapClosed = false) {
		hidden = on;
		if (hideAll.has_value()) setClass("hud", "hide-all", *hideAll);
		for (const auto& [id, show] : wanted) setClass(id, "hidden", hidden || !show);
		// The Lua core applies these frame panels last. Their classes can differ from Visible().
		setClass("eco", "hidden", hidden);
		setClass("minimap", "hidden", hidden || minimapClosed);
	}

	const auto& Wants() const { return wanted; }

private:
	bool hidden;
	std::map<std::string, bool, std::less<>> wanted;
};

} // namespace KT1::Core::HudHost

#endif
