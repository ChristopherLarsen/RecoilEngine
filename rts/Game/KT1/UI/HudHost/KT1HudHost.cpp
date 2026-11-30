/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudHost (version 1, LUA-FREE U01). The native HUD host. Piece 1: the HUD's UI scale. The dp ratio
// of the RmlUi context "hud" is worked out and set here (Core/HudHost/HudHostRules.h) in place of hud_core.lua's
// hud.Scale / EffectiveScale / ApplyScale; the document, the store and the panels stay Lua until their pieces come.
//
// Replaces:   the scale part of code/LuaUI/Widgets/hud_core.lua (and code/LuaUI/hud/scale_fit.lua), which call
//             Spring.KT1.HudHost.Apply when this is on
// Switch:     mod option kt1_hudhost = 0 (default) / 1 / check; family hud (kt1_fam_hud). Unsynced.
//             check: Apply only works the value out, the Lua sets its own and reports it (Report); Kill logs the count
// Reads:      the view size and the context "hud"; no Sim/ include
// Lua:        Spring.KT1.HudHost (HudHostBridge.h)
// Doc:        game-build docs/engine/rules/hudhost.md

#include "HudHostBridge.h"
#include "HudHostShared.h"

#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "HudHost";

class HudHost : public Rule {
public:
	// unsynced, off by default, check-safe (it writes nothing the game reads), nothing to save (the profile is the Lua's file)
	HudHost() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo i{NAME, 1, false, "LuaUI/Widgets/hud_core.lua (the UI scale)", false};
		i.checkSafe = true;
		i.persist = Core::Registry::Persist::Stateless;
		return i;
	}

	void Start() override {
		HudShared() = HudHostShared{};
		HudShared().mode = SwitchMode();
	}
	void PushLua(lua_State* L) override { PushHudHostBridge(L); }
	void Kill() override {
		const HudHostShared& s = HudShared();
		if (s.mode == Mode::Check) LOG("[KT1] %s: %i scale reports compared, %i differ", NAME, s.compared, s.differed);
		HudShared() = HudHostShared{};
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudHost, 8000, HudHost)

} // namespace KT1
