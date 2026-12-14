/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudToggles (port 19-058, 19-059). The keys that switch the strategic icons, the always-show-icons
// option and the names over units; they flip the HUD profile choices that Draw/StrategicIcons and HudOverlays read.
//
// Replaces:   code/LuaUI/Widgets/hud_render_toggles.lua
// Switch:     mod option kt1_hudtoggles. Unsynced
// Reads:      the HUD's profile
// Writes:     the profile keys iconsOff, alwaysIcons, unitnames

#include "../HudHost/Glue.h"
#include "Game/KT1/KT1Register.h"

namespace KT1 {
namespace {

class HudToggles final: public HudKit::Panel {
public:
	HudToggles(): Panel(PanelInfo("HudToggles", "LuaUI/Widgets/hud_render_toggles.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-47, {   // DESIGN: beside the bars
			{"action", "toggle_icons", "icons"},
			{"action", "toggle_icons_always", "always"},
			{"action", "toggle_unitnames", "names"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		const bool names = name == "names";
		const char* key = names ? "unitnames" : name == "always" ? "alwaysIcons" : "iconsOff";
		SetProfile(key, !ProfileIs(key, names));   // unit names are on unless turned off
		Call("WG.hud.SaveProfile");
		return 0;
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudToggles, 8105, HudToggles)

} // namespace KT1
