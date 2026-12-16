/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// UI-513 and 18-040: keep the two groups' collapse choices through a whole-HUD hide.
#ifndef KT1_CORE_HUD_SESSION_CONTROLS_H
#define KT1_CORE_HUD_SESSION_CONTROLS_H

namespace KT1::Core::HudSession {

enum class Group { Tabs, Map };

struct Controls {
	bool tabs = true;
	bool map = true;

	bool Toggle(Group group, bool hidden) {
		if (hidden) return false;
		if (group == Group::Tabs) tabs = !tabs;
		else {
			map = !map;
			if (map) tabs = true;   // Visibility lives in the session row.
		}
		return true;
	}

	void Reveal(bool tools) {
		tabs = true;
		if (tools) map = true;
	}

	template<class Display>
	void Paint(bool hidden, Display display) const {
		display("session", !hidden && tabs);
		display("pingbar", !hidden && map);
		display("sc-eye", !hidden && tabs && map);
	}
};

} // namespace KT1::Core::HudSession

#endif
