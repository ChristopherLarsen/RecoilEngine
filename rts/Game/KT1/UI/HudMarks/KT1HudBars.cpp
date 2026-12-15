/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudBars (UI-GAP-002 v4). Where the bars over units are drawn among the HUD's panels, and the HUD's choices for
// them (the action "bars", the colour-vision palette); Draw/UnitBars draws them.
//
// Replaces:   code/LuaUI/Widgets/hud_bars.lua
// Switch:     mod option kt1_hudbars. Unsynced
// Reads:      the HUD's options and selection
// Lua:        WG.hudBars { Drawn, Count, FuelBars, On, ZoomLook }, for the checks

#include "../HudHost/Glue.h"
#include "Game/KT1/Draw/UnitBars/BarInstance.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include <algorithm>

namespace KT1 {
namespace {

constexpr float REF_DIST = 600.0f, LEAST = 0.7f, MOST = 1.25f;   // DESIGN: as data/kt1/unitbars.json, what the checks ask

class HudBars final: public HudKit::Panel {
public:
	HudBars(): Panel(PanelInfo("HudBars", "LuaUI/Widgets/hud_bars.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-46, {   // DESIGN: the widget's layer: over the order lines and the placement, under the panels above
			{"action", "bars", "toggle"},
			{"action", "enemybars", "enemy"},      // port 18-039
			{"action", "toggle_icons", "t_icons"},              // port 19-058: the keys of the original's render toggles
			{"action", "toggle_icons_always", "t_always"},
			{"action", "toggle_unitnames", "t_names"},
			{"action", "toggle_setnames", "t_sets"},
			{"callin", "DrawScreen", "draw"},
			{"api", "hudBars.Drawn", "drawn"},
			{"api", "hudBars.Count", "drawn"},
			{"api", "hudBars.FuelBars", "fuels"},
			{"api", "hudBars.On", "ison"},
			{"api", "hudBars.ZoomLook", "look"},
		}};
	}
	void Update(float) override {
		auto& o = UnitBars::Options();
		o.hidden = hidden;
		o.bars = On();
		o.enemyBars = ProfileIs("enemybars", true);
		o.uiScale = Scale();
		const int top = lua_gettop(L);
		const bool one = Status("healthy", o.healthy), two = Status("damaged", o.damaged), three = Status("critical", o.critical);
		o.paletteChosen = one && two && three;
		lua_settop(L, top);
	}
	int Event(const std::string& name) override {
		const auto& state = UnitBars::State();
		if (name == "toggle") {
			SetProfile("bars", !On());
			Call("WG.hud.SaveProfile");
		} else if (name.rfind("t_", 0) == 0) {
			const char* key = name == "t_icons" ? "iconsOff" : name == "t_always" ? "alwaysIcons" : name == "t_names" ? "unitnames" : "setnames";
			SetProfile(key, !ProfileIs(key, true));   // each key's own default is in hud_options.toml; ProfileIs reads it
			Call("WG.hud.SaveProfile");
		} else if (name == "enemy") {
			SetProfile("enemybars", !ProfileIs("enemybars", true));
			Call("WG.hud.SaveProfile");
		} else if (name == "draw") {
			if (!UnitBars::Draw(HudGlue::Selection(L))) return 0;
			if (state.drawn == logged || HudMatch::ModOption("kt1_capture") != "1") return 0;
			logged = state.drawn;                  // a capture run's subject
			LOG("[BARS] f=%d drawn=%d engine=true", HudMatch::Frame(), logged);
		} else if (name == "ison") {
			lua_pushboolean(L, On());
			return 1;
		} else if (name == "look") {               // the size factor at a distance, the opacity
			lua_pushnumber(L, std::clamp(REF_DIST / std::max(ArgNumber(0), 1.0f), LEAST, MOST));
			lua_pushnumber(L, 1.0f);
			return 2;                              // DESIGN: results
		} else {
			lua_pushinteger(L, name == "fuels" ? state.fuels : state.drawn);
			return 1;
		}
		return 0;
	}

private:
	bool On() const { return !ProfileIs("bars", false); }
	bool Status(const char* band, float (&out)[3]) {   // DESIGN: red, green, blue; false: no palette is chosen
		lua_pushstring(L, band);
		if (!HudGlue::CallWg(L, "hudAccess.Status", 1, 1) || !lua_istable(L, -1)) return false;
		for (size_t i = 0; i < std::size(out); ++i) {
			lua_rawgeti(L, -1, static_cast<int>(i) + 1);
			out[i] = static_cast<float>(lua_tonumber(L, -1));
			lua_pop(L, 1);
		}
		return true;
	}
	int logged = -1;                               // DESIGN: none yet
};

} // namespace

KT1_REGISTER_SYSTEM(HudBars, 8101, HudBars)

} // namespace KT1
