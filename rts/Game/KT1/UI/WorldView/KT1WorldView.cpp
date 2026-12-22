/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD panel: WorldView (version 1). The cartographic view's action and its switch at the largest zoom (RND-005 v2
// R16), the player's reduced motion for the jammer rings, and the WG names other Lua still calls (WG.fx, WG.gfxLadder,
// WG.groundShade.SetLevel, WG.cartoView). The default key for the action lives in the game build's uikeys, not here.
// Replaces: LuaUI/Widgets/gfx_carto_view.lua, gfx_jammer_ring.lua and the WG tables of gfx_fx_guard, gfx_ladder, gfx_ground_shade

#include "Game/Camera/CameraController.h"
#include "Game/CameraHandler.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/WorldView/CartoState.h"
#include "Game/KT1/Draw/FarView/KT1FarView.h"
#include "Game/KT1/Draw/FxGuard/FxGuard.h"
#include "Game/KT1/Draw/VisionOverlay/VisionMotion.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <cctype>

namespace KT1 {
namespace {

constexpr char NAME[] = "WorldView";

class WorldView final: public HudKit::Panel {
public:
	WorldView(): HudKit::Panel(PanelInfo(NAME, "LuaUI/Widgets/gfx_carto_view.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-71, {   // DESIGN: the widget's layer
			{"step", "", ""},
			{"action", "cartoview", "toggle"},
			{"api", "cartoView.Toggle", "toggle"},
			{"api", "cartoView.IsOn", "on"},
			{"api", "cartoView.AtMax", "atmax"},
			{"api", "fx.Allow", "allow"},
			{"api", "fx.On", "switch"},
			{"api", "fx.Average", "average"},
			{"api", "fx.Limiting", "limiting"},
			{"api", "fx.Force", "force"},
			{"api", "fx.Refresh", "refresh"},
			{"api", "gfxLadder.Taken", "taken"},
			{"api", "gfxLadder.Suggest", "suggest"},
			{"api", "groundShade.SetLevel", "shadelevel"},
		}};
	}
	void Taken() override {
		carto.on = ProfileIs("cartoview", true);   // only an explicit true restores the toggle
		carto.atMax = false;
		const auto& options = CGameSetup::GetModOptions();
		const auto it = options.find("kt1_farview_force");
		forced = it != options.end() && it->second == "1";   // test only
		applied.reset();
	}
	void Update(float) override {
		VisionOverlay::SetReducedMotion(ProfileIs("reducemotion", true));
		CCameraController::StateMap state;
		camHandler->GetState(state);
		const auto zoom = state.find("width");   // the zoom itself, as its maximum: on a tall view GetSupComDist is less
		const float most = camHandler->GetCurrentController().GetSupComMaxDist();
		carto.UpdateAtMax(zoom != state.end() ? zoom->second : -1.0f, most);
		Apply();
	}
	int Event(const std::string& name) override {
		if (name == "toggle") {
			carto.Toggle();
			SetProfile("cartoview", carto.on);
			Apply();
			return Answer(true);
		}
		if (name == "on") return Answer(carto.on);
		if (name == "atmax") return Answer(carto.atMax);
		if (name == "allow") return Answer(!(Optional(ArgString(0)) && FxGuard::Limiting()));
		if (name == "switch") return Answer(Switch(ArgString(0)));
		if (name == "limiting") return Answer(FxGuard::Limiting());
		if (name == "force") FxGuard::Force(ArgNil(0) ? std::nullopt : std::optional<float>(ArgNumber(0)));
		else if (name == "refresh") FxGuard::Refresh();
		else if (name == "average") {
			const auto average = FxGuard::Average();
			if (!average) return 0;
			lua_pushnumber(L, *average);
			return 1;
		} else if (name == "taken") {
			const auto steps = FxGuard::Steps();
			lua_createtable(L, static_cast<int>(steps.size()), 0);
			for (size_t i = 0; i < steps.size(); ++i) {
				lua_pushstring(L, steps[i].c_str());
				lua_rawseti(L, -2, static_cast<int>(i) + 1);
			}
			return 1;
		} else if (name == "suggest") {
			const std::string preset = FxGuard::Suggest();
			if (preset.empty()) return 0;
			lua_pushstring(L, preset.c_str());
			return 1;
		} else if (name == "shadelevel") Call("Spring.KT1.GroundShade.SetLevel", {Arg(0)});
		return 0;
	}

private:
	int Answer(bool v) const {
		lua_pushboolean(L, v);
		return 1;
	}
	void Apply() {
		const bool want = carto.Want(forced);
		const bool natural = want && !forced && !carto.on;
		if (applied == want && natural == appliedNatural) return;
		applied = want;
		appliedNatural = natural;
		// terrain-look-zoom (Codex L20363/64): the automatic max-zoom overview keeps the real ground; only a forced or
		// player cartographic view sets the far view manual.
		FarView::SetManual(want && !natural, false);
		LOG("[FARVIEW] cartographic %s%s", want ? "on" : "off", forced ? " (forced)" : carto.on ? " (player)" : carto.atMax ? " (max zoom)" : "");
	}
	static bool Optional(const std::string& kind) {   // DESIGN (owner 2026-10-28): what the guard may skip
		return kind == "light" || kind == "decal" || kind == "footprint" || kind == "post" || kind == "particle";
	}
	static bool Switch(const std::string& id) {       // the effect switches of LuaUI/fx/fx_settings.lua
		if (id == "buildfx") return Looks::SettingOn("KardashevFxBuild", true);
		std::string key = id;
		if (!key.empty()) key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
		return Looks::SettingOn("KardashevFx" + key, id != "bloom");
	}

	Core::WorldView::CartoState carto;   // REQ (RND-005 R1): the main view starts with the cartographic view off
	bool forced = false, appliedNatural = false;
	std::optional<bool> applied;
};

} // namespace

KT1_REGISTER_SYSTEM(WorldView, 8204, WorldView)

} // namespace KT1
