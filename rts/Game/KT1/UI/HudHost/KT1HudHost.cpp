/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudHost (version 4, LUA-FREE U01). The HUD's document, store, profile, scale, dialogs and status line
// (HudStore.h) and the driver of the native panels (Host/HudDriver.h).
//
// Replaces:   code/LuaUI/Widgets/hud_core.lua, hud_status.lua, code/LuaUI/lib/hud_driver.lua, hud_native.lua
// Switch:     none that matters: the HUD runs whatever mod option kt1_hudhost says (hud_off=1 starts a match without it)
// Reads:      the view size and the context "hud"; no Sim/ include
// Lua:        Spring.KT1.HudHost = { Main, Core, Icons, SaveState, Widgets, Bind }; Main is LuaUI's start (Lua/LuaUI.cpp)
// Doc:        game-build docs/engine/rules/hudhost.md

#include "HudStore.h"
#include "Glue.h"
#include "Handler.h"
#include "HudDocument.h"
#include "HudStatusPanel.h"
#include "IconsWidget.h"
#include "SaveState.h"

#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudDriver.h"
#include "Game/KT1/KT1Register.h"
#include "Lua/LuaUtils.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "HudHost";

class HudHost: public Rule, public DrawSystem {
public:
	HudHost(): Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo i{NAME, 4, false, "LuaUI/Widgets/hud_core.lua", false};   // DESIGN: version 4 runs without the Lua core
		i.persist = Core::Registry::Persist::Stateless;
		return i;
	}

	void Start() override { DrawPhases::Add(this); }
	void PushLua(lua_State* L) override {
		HudDriver::SetDoorFunctions(HudGlue::Run);
		LuaPushNamedCFunc(L, "Core", HudCore::LCore);
		LuaPushNamedCFunc(L, "Icons", IconsWidget::LMake);
		LuaPushNamedCFunc(L, "SaveState", SaveState::LMake);
		LuaPushNamedCFunc(L, "Main", HudHandler::LMain);
		LuaPushNamedCFunc(L, "Widgets", HudDriver::LWidgets);
		LuaPushNamedCFunc(L, "Bind", HudDriver::LBind);
	}
	// RmlUi draws the document. Register only for end-of-game resource cleanup.
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return 0; }
	bool Active() const override { return false; }
	void Draw(const DrawContext&) override {}
	void Kill() override {
		if (!CloseHudDocument()) ClearHudStatus();
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudHost, 8000, HudHost)

} // namespace KT1
