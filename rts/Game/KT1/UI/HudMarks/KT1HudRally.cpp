/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudRally. A factory's rally is its own order list, apart from its build queue (ORD-010 R7, published as unit
// rules params); the action "rally_clear" clears the selected factories'. Draw/OrderLines draws the flag on the ground.
//
// Replaces:   code/LuaUI/Widgets/hud_rally.lua
// Switch:     mod option kt1_hudrally. Unsynced
// Reads:      the rally rules params of seen units, the selection
// Lua:        WG.hudRally { Orders, Get, Clear, Drawn, MarkerOf }, for the checks

#include "../HudHost/Glue.h"
#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/KT1Register.h"

namespace KT1 {
namespace {

namespace OG = Core::OrderGeom;
namespace U = HudUnits;

class HudRally final: public HudKit::Panel {
public:
	HudRally(): Panel(PanelInfo("HudRally", "LuaUI/Widgets/hud_rally.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-47, {   // DESIGN: the widget's layer
			{"action", "rally_clear", "clear"},
			{"api", "hudRally.Clear", "clear"},
			{"api", "hudRally.Orders", "orders"},
			{"api", "hudRally.Get", "get"},
			{"api", "hudRally.MarkerOf", "marker"},
			{"api", "hudRally.Drawn", "drawn"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "clear") {                     // the given factories, else the selected ones
			std::vector<int> units;
			for (int i = 0; !ArgNil(i); ++i) units.push_back(static_cast<int>(ArgNumber(i)));
			int cleared = 0;
			for (const int u: units.empty() ? HudGlue::Selection(L) : units) {
				if (Count(u) <= 0) continue;
				RulesMsg("rally_clear:" + std::to_string(u));
				++cleared;
			}
			lua_pushinteger(L, cleared);
			return 1;
		}
		if (name == "drawn") {
			int n = 0;
			for (const int u: HudGlue::Selection(L)) if (n < OG::RallyLook().maxFactories && OG::RallyOf(Orders(u)).set) ++n;
			lua_pushinteger(L, n);
			return 1;
		}
		const int unit = static_cast<int>(ArgNumber(0));
		if (name == "orders") return PushOrders(unit);
		const auto rally = OG::RallyOf(Orders(unit));
		if (!rally.set) return 0;
		if (name == "marker") {
			lua_pushstring(L, "flag");             // one flag decal for every order kind (owner 2026-11-14)
			return 1;
		}
		lua_newtable(L);
		int place = 0;
		for (const auto v: {rally.x, rally.y, rally.z}) {
			lua_pushnumber(L, v);
			lua_rawseti(L, -2, ++place);
		}
		for (const auto& [field, v]: {std::pair{"cmd", rally.cmd}, {"n", rally.n}}) {
			lua_pushinteger(L, v);
			lua_setfield(L, -2, field);
		}
		return 1;
	}

private:
	static int Count(int unit) {
		const auto* d = U::Find(U::Seen(unit).def);
		return d == nullptr || !d->factory ? 0 : static_cast<int>(U::Rule(unit, "rally_n").value_or(0.0f));
	}
	static float Part(int unit, int i, const char* part) { return U::Rule(unit, ("rally_" + std::to_string(i) + "_" + part).c_str()).value_or(0.0f); }
	std::vector<OG::RallyOrder> Orders(int unit) const {
		std::vector<OG::RallyOrder> out;
		for (int i = 1; i <= Count(unit); ++i) {
			const int target = static_cast<int>(Part(unit, i, "t"));
			OG::RallyOrder o;
			o.cmd = static_cast<int>(Part(unit, i, "cmd"));
			if (o.cmd == 0) continue;
			if (target == 0) o = {o.cmd, true, Part(unit, i, "x"), Part(unit, i, "y"), Part(unit, i, "z")};
			else if (const auto at = HudSites::Place(L, target)) o = {o.cmd, true, at->x, at->y, at->z};
			out.push_back(o);
		}
		return out;
	}
	int PushOrders(int unit) {                     // { { id, params }, ... }
		lua_newtable(L);
		int row = 0;
		for (int i = 1; i <= Count(unit); ++i) {
			const int cmd = static_cast<int>(Part(unit, i, "cmd"));
			const float target = Part(unit, i, "t");
			if (cmd == 0) continue;
			lua_newtable(L);
			lua_pushinteger(L, cmd);
			lua_setfield(L, -2, "id");
			lua_newtable(L);
			int place = 0;
			for (const float v: target != 0.0f ? std::vector{target} : std::vector{Part(unit, i, "x"), Part(unit, i, "y"), Part(unit, i, "z")}) {
				lua_pushnumber(L, v);
				lua_rawseti(L, -2, ++place);
			}
			lua_setfield(L, -2, "params");
			lua_rawseti(L, -2, ++row);
		}
		return 1;
	}
};

// Where the placement's outlines are drawn (REQ BLD-010 v2 R1, R11): HudPlacement draws them, with the adjacency partners and whether
// strategic icons show (R10). Replaces code/LuaUI/Widgets/gfx_build_grid.lua. Switch: mod option kt1_placementgrid.
class PlacementGrid final: public HudKit::Panel {
public:
	PlacementGrid(): Panel(PanelInfo("PlacementGrid", "LuaUI/Widgets/gfx_build_grid.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-47, {   // DESIGN: the widget's layer
			{"step", "", "", {"stratZoom.IconAlpha"}},
			{"callin", "DrawWorld", "world"},
		}};
	}
	void Update(float) override {
		const bool icons = ArgNumber(0) > 0.0f;
		const int top = lua_gettop(L);
		std::vector<int> ids;
		if (HudGlue::Send(L, "UnitMarks", "preview", 0) > 0 && lua_istable(L, -1)) {
			const int list = lua_gettop(L);
			for (int i = 1; i <= static_cast<int>(lua_objlen(L, list)); ++i) {
				lua_rawgeti(L, list, i);
				lua_getfield(L, -1, "other");
				ids.push_back(static_cast<int>(lua_tonumber(L, -1)));
				lua_pop(L, 2);                     // DESIGN: the row and its value
			}
		}
		lua_settop(L, top);
		lua_checkstack(L, static_cast<int>(ids.size()) + LUA_MINSTACK);
		lua_pushboolean(L, icons);
		for (const int id: ids) lua_pushinteger(L, id);
		HudGlue::Send(L, "HudPlacement", "grid", static_cast<int>(ids.size()) + 1);
		lua_settop(L, top);
	}
	int Event(const std::string&) override {
		HudGlue::Send(L, "HudPlacement", "outlines", 0);
		return 0;
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudRally, 8102, HudRally)
KT1_REGISTER_SYSTEM(PlacementGrid, 8103, PlacementGrid)

} // namespace KT1
