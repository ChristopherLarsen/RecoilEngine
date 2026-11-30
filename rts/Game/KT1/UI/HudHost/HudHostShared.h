/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: HudHost's state shared by the rule and its Lua bridge (unsynced).

#ifndef KT1_UI_HUD_HOST_SHARED_H
#define KT1_UI_HUD_HOST_SHARED_H

#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/Registry/Switch.h"

namespace KT1 {

using Mode = Core::Registry::SwitchMode;

struct HudHostShared {
	Mode mode = Mode::Off;
	Core::HudHost::ScaleRules rules;
	float lastDpRatio = 0;   // the last value Apply worked out
	int compared = 0;
	int differed = 0;
};

inline HudHostShared& HudShared() {
	static HudHostShared s;
	return s;
}

} // namespace KT1

#endif
