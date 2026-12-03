/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule EcoFrame: Spring.KT1.EcoFrame, synced callers only (eco_facade.lua).
//   NoBlast(u, on)  HasNoBlast(u)   GG.RemoveWithoutBlast      CancelSite(u, team | nil) -> bool      UpgradeUnits() -> { unit, ... }
//   Fixed({ [team] = seconds })     GG.FixedBuild (a development gadget's)
//   AdjacencyGap(cells)             a development gadget's fixture
//   KeepLogs()   from here on the logs below are kept; each call gives them and starts afresh
//   Events() -> as Spring.KT1.BuildSteps.Events   Refunds(), UpgradeRefunds() -> { { unit, team, m, e }, ... }
//   Upgraded() -> { { unit, kind, start, done, new, assistFrames, guardFrames, maxAssistDist }, ... }
//   Grants() -> { handle, share, ... }   the answers to requests made with Spring.KT1.Economy.Request

#include <string>
#include <vector>

#include "Game/KT1/Rules/BuildSteps/BuildStepsBridge.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"

namespace KT1 {

namespace CU = Core::EconomyRules::Upgrade;

namespace {

EcoFrame* Self(lua_State* L) {
	EcoFrame* r = CLuaHandle::GetHandleSynced(L) ? EcoFrame::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.EcoFrame is off or not asked by synced code");
	return r;
}
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
void Number(lua_State* L, const char* name, float v) { lua_pushnumber(L, v); lua_setfield(L, -2, name); }
template<class T, class Fill> int List(lua_State* L, std::vector<T>& list, Fill&& fill) {
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_createtable(L, 0, 0);
		fill(list[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	list.clear();
	return 1;
}

int LNoBlast(lua_State* L) {
	EcoFrame* r = Self(L);
	if (lua_toboolean(L, 2)) r->state.noBlast.insert(luaL_checkint(L, 1));
	else r->state.noBlast.erase(luaL_checkint(L, 1));
	return 0;
}
int LHasNoBlast(lua_State* L) { return Yes(L, Self(L)->state.noBlast.count(luaL_checkint(L, 1)) != 0); }
int LCancelSite(lua_State* L) {
	std::optional<int> team;
	if (lua_isnumber(L, 2)) team = lua_toint(L, 2);
	return Yes(L, Self(L)->CancelSite(luaL_checkint(L, 1), team));
}
int LUpgradeUnits(lua_State* L) {
	const std::vector<int32_t> units = Self(L)->UpgradeUnits();
	lua_createtable(L, static_cast<int>(units.size()), 0);
	for (size_t i = 0; i < units.size(); ++i) {
		lua_pushnumber(L, units[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int LFixed(lua_State* L) {
	EcoFrame* r = Self(L);
	r->state.fixed.clear();
	if (!lua_istable(L, 1)) return 0;
	for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
		lua_rawgeti(L, 1, team);
		if (lua_isnumber(L, -1)) r->state.fixed[team] = lua_tofloat(L, -1);
		lua_pop(L, 1);
	}
	return 0;
}
int LAdjacencyGap(lua_State* L) { Self(L)->SetAdjacencyGap(luaL_checkfloat(L, 1)); return 0; }
int LKeepLogs(lua_State* L) { Self(L)->keepLogs = true; return 0; }
int LEvents(lua_State* L) {
	EcoFrame* r = Self(L);
	BuildSteps::PushEvents(L, r->events);
	r->events.clear();
	return 1;
}
int PushRefunds(lua_State* L, std::vector<EcoFrame::Refund>& list) {
	return List(L, list, [L](const EcoFrame::Refund& x) {
		Number(L, "unit", static_cast<float>(x.unit));
		Number(L, "team", static_cast<float>(x.team));
		Number(L, "m", x.m);
		Number(L, "e", x.e);
	});
}
int LRefunds(lua_State* L) { return PushRefunds(L, Self(L)->refunds); }
int LUpgradeRefunds(lua_State* L) { return PushRefunds(L, Self(L)->upgradeRefunds); }
int LUpgraded(lua_State* L) {
	return List(L, Self(L)->upgraded, [L](const EcoFrame::Upgraded& x) {
		Number(L, "unit", static_cast<float>(x.unit));
		lua_pushstring(L, CU::KindName(static_cast<CU::Kind>(x.kind)));
		lua_setfield(L, -2, "kind");
		Number(L, "start", static_cast<float>(x.start));
		Number(L, "done", static_cast<float>(x.done));
		if (x.made >= 0) Number(L, "new", static_cast<float>(x.made));
		if (x.task.guardSteps <= 0) return;
		Number(L, "assistFrames", static_cast<float>(x.task.assistSteps));
		Number(L, "guardFrames", static_cast<float>(x.task.guardSteps));
		Number(L, "maxAssistDist", x.task.maxAssistDist);
	});
}
int LGrants(lua_State* L) {
	EcoFrame* r = Self(L);
	lua_createtable(L, static_cast<int>(r->luaGrants.size()) * 2, 0);
	int n = 0;
	for (const EcoFrame::LuaGrant& g : r->luaGrants) {
		lua_pushnumber(L, static_cast<float>(g.handle));
		lua_rawseti(L, -2, ++n);
		lua_pushnumber(L, g.share);
		lua_rawseti(L, -2, ++n);
	}
	r->luaGrants.clear();
	return 1;
}

} // namespace

void EcoFrame::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"NoBlast", LNoBlast}, {"HasNoBlast", LHasNoBlast}, {"CancelSite", LCancelSite}, {"UpgradeUnits", LUpgradeUnits},
		{"Fixed", LFixed}, {"AdjacencyGap", LAdjacencyGap}, {"KeepLogs", LKeepLogs}, {"Events", LEvents}, {"Refunds", LRefunds}, {"UpgradeRefunds", LUpgradeRefunds},
		{"Upgraded", LUpgraded}, {"Grants", LGrants}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
