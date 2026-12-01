/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudHost (version 3, LUA-FREE U01). Owns the shared HUD document and visibility, sets its context
// scale and binds the native status model. Lua widgets still supply panel intent and keyboard-build preview.
//
// Replaces:   the scale part of code/LuaUI/Widgets/hud_core.lua (and code/LuaUI/hud/scale_fit.lua), which call
//             Spring.KT1.HudHost.Apply when this is on. hud_status.lua forwards hide and build-preview flags.
// Switch:     mod option kt1_hudhost = 0 (default) / 1 / check; family hud (kt1_fam_hud). Unsynced.
//             check: Apply only works the value out, the Lua sets its own and reports it (Report); Kill logs the count
// Reads:      the view size and the context "hud"; no Sim/ include
// Lua:        Spring.KT1.HudHost (HudHostBridge.h)
// Doc:        game-build docs/engine/rules/hudhost.md

#include "HudDocument.h"
#include "HudHostBridge.h"
#include "HudHostShared.h"
#include "HudStatusPanel.h"

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "HudHost";

class HudHost : public Rule, public DrawSystem {
public:
	// unsynced, off by default, check-safe (it writes nothing the game reads), nothing to save (the profile is the Lua's file)
	HudHost() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo i{NAME, 3, false, "LuaUI/Widgets/hud_core.lua (document, scale) and hud_status.lua (status model)", false};  // DESIGN: API version 3 adds document ownership
		i.checkSafe = true;
		i.persist = Core::Registry::Persist::Stateless;
		return i;
	}

	void Start() override {
		ResetHudPanelVisibility();
		HudShared() = HudHostShared{};
		HudShared().mode = SwitchMode();
		DrawPhases::Add(this);
	}
	void PushLua(lua_State* L) override { PushHudHostBridge(L); }
	// RmlUi draws the document. Register only for end-of-game resource cleanup.
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return 0; }
	bool Active() const override { return false; }
	void Draw(const DrawContext&) override {}
	void Kill() override {
		if (!CloseHudDocument()) ClearHudStatus();
		const HudHostShared& s = HudShared();
		if (s.mode == Mode::Check) LOG("[KT1] %s: %i scale reports compared, %i differ", NAME, s.compared, s.differed);
		HudShared() = HudHostShared{};
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudHost, 8000, HudHost)

} // namespace KT1
