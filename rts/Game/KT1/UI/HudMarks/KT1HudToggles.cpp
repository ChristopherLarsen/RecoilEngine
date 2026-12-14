/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudToggles (port 19-058, 19-059). The keys that switch the strategic icons, the always-show-icons
// option, the names over units and the selection-set numbers over units; they flip the HUD profile choices that Draw/StrategicIcons and HudOverlays read.
//
// Replaces:   code/LuaUI/Widgets/hud_render_toggles.lua
// Switch:     mod option kt1_hudtoggles. Unsynced
// Reads:      the HUD's profile
// Writes:     the profile keys iconsOff, alwaysIcons, unitnames, setnames

#include "../HudHost/Glue.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"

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
			{"action", "toggle_setnames", "sets"},
		}};
	}
	void Update(float) override { PortLeavesTest(); }
	int Event(const std::string& name) override {
		const char* key = KeyOf(name);
		SetProfile(key, !ProfileIs(key, true));   // absent: off (iconsOff absent: the icons show)
		if (!testing) Call("WG.hud.SaveProfile");
		return 0;
	}

private:
	static const char* KeyOf(const std::string& name) {
		return name == "names" ? "unitnames" : name == "sets" ? "setnames" : name == "always" ? "alwaysIcons" : "iconsOff";
	}
	// test only (mod option kt1_portleavestest 19-058): each of the four toggles flips its profile key and back
	void PortLeavesTest() {
		if (testDone || gs->frameNum <= 0) return;
		testDone = true;
		if (!PortLeaves::Wanted("19-058")) return;
		testing = true;
		bool ok = true;
		for (const char* name: {"icons", "always", "names", "sets"}) {
			const bool before = ProfileIs(KeyOf(name), true);
			Event(name);
			ok = ok && ProfileIs(KeyOf(name), true) != before;
			Event(name);
			ok = ok && ProfileIs(KeyOf(name), true) == before;
		}
		testing = false;
		LOG("[PL19] 19-058 render toggles %s", ok ? "ok" : "FAIL");
	}
	bool testDone = false, testing = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudToggles, 8105, HudToggles)

} // namespace KT1
