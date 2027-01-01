/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudToggles (port 19-058, 19-059). The keys that switch the strategic icons, the always-show-icons
// option, the names over units and the selection-set numbers over units; they flip the HUD profile choices that Draw/StrategicIcons and HudOverlays read.
//
// Replaces:   code/LuaUI/Widgets/hud_render_toggles.lua
// Switch:     mod option kt1_hudtoggles. Unsynced
// Reads:      the HUD's profile
// Writes:     the profile keys iconsOff, alwaysIcons, unitnames, setnames; the engine setting KardashevFxShakeStrength
//             from the profile's shakemult (19-006: the original's shake intensity, 0 to 100 percent)

#include <algorithm>
#include <cmath>

#include "../HudHost/Glue.h"
#include "Game/KT1/Core/IconLexicon/IconForce.h"
#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Core/Input/Cursor.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Config/ConfigHandler.h"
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
			{"start", "", "options"},
			{"on", "options", "options"},
		}};
	}
	void Update(float) override { PortLeavesTest(); }
	int Event(const std::string& name) override {
		if (name == "options") {
			Shake();
			return 0;
		}
		const char* key = KeyOf(name);
		SetProfile(key, !ProfileIs(key, true));   // absent: off (iconsOff absent: the icons show)
		if (!testing) Call("WG.hud.SaveProfile");
		return 0;
	}

private:
	static const char* KeyOf(const std::string& name) {
		return name == "names" ? "unitnames" : name == "sets" ? "setnames" : name == "always" ? "alwaysIcons" : "iconsOff";
	}
	static constexpr float SHAKE_DEFAULT = 100.0f, PERCENT = 100.0f;   // PARITY: options.lua camera_shake_intensity, 0 to 100, default 100

	// 19-006: the shake intensity row; the engine scales every shake by it
	float Shake() {
		const float share = std::clamp(ProfileNumber("shakemult", SHAKE_DEFAULT), 0.0f, PERCENT) / PERCENT;
		configHandler->Set("KardashevFxShakeStrength", share, true);
		return share;
	}

	// test only (mod option kt1_portleavestest): one [PL19] line a leaf, for the broker cases pl-19*
	void PortLeavesTest() {
		if (testDone || gs->frameNum <= 0) return;
		testDone = true;
		const auto on = [](const char* leaf) { return PortLeaves::Wanted(leaf); };
		if (on("19-058")) {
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
		if (on("19-006")) {
			const auto before = Profile("shakemult");
			SetProfile("shakemult", 50.0f);    // DESIGN: a test value
			const float half = Shake(), read = configHandler->GetFloatSafe("KardashevFxShakeStrength", -1.0f);
			SetProfile("shakemult", before);
			Shake();
			const bool ok = std::abs(half - 0.5f) < 1e-4f && std::abs(read - 0.5f) < 1e-4f;   // DESIGN: tolerance
			LOG("[PL19] 19-006 shake intensity %s", ok ? "ok" : "FAIL");
		}
		if (on("19-010")) {
			// the accelerated pan: the original's multiplier 1 to 10 (default 4) is the camera's keyFast 4 times this scale
			const float before = configHandler->GetFloatSafe("KardashevCamPanFastScale", 1.0f);
			bool ok = true;
			for (const float v: {0.25f, 2.5f}) {   // DESIGN: x1 and x10
				configHandler->Set("KardashevCamPanFastScale", v, true);
				ok = ok && std::abs(configHandler->GetFloatSafe("KardashevCamPanFastScale", -1.0f) - v) < 1e-4f;
			}
			configHandler->Set("KardashevCamPanFastScale", before, true);
			LOG("[PL19] 19-010 pan multiplier %s", ok ? "ok" : "FAIL");
		}
		if (on("19-059")) {
			Core::IconLexicon::HudOptions o;
			const bool off = !Core::IconLexicon::IconsForced(o, false);
			Core::IconLexicon::ToggleAlwaysIcons(o);
			const bool ok = off && Core::IconLexicon::IconsForced(o, false) && o.changes > 0;
			LOG("[PL19] 19-059 always icons %s", ok ? "ok" : "FAIL");
		}
		if (on("19-071")) {
			const float edge = Core::Input::RECLAIM_FAR_ZOOM;
			const bool ok = Core::Input::ReclaimTooFar(edge) && !Core::Input::ReclaimTooFar(edge - 1.0f) 
				&& !Core::Input::ReclaimTooFar(edge, 0.0f) && Core::Input::OverlaysHidden(edge, edge) && !Core::Input::OverlaysHidden(edge, 0.0f);
			LOG("[PL19] 19-071 zoom gates %s", ok ? "ok" : "FAIL");
		}
	}
	bool testDone = false, testing = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudToggles, 8105, HudToggles)

} // namespace KT1
