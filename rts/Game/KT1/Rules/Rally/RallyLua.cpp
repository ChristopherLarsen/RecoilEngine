/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Rally: Spring.KT1.Rally, synced callers only (ord_rally.lua, fac_guard.lua).
//   Values(move off s, exit side, exit fwd)  AssistStart(s)  Points(def, { side, fwd, side, fwd... })  SidePoint(def[, side, fwd])
//   Allow(fac, cmd, params, shift, fromLua) -> allowed  Set(fac, cmd, params, add)  Clear(fac)  Orders(fac) -> n
//   FromFactory(u, fac)  Frame(f)  Destroyed(u)  Given(u)  GuardAllow(fac, cmd, params, fromLua) -> allowed  AssistFrame(f)  Of(fac) -> factory | nil

#include <string>
#include <vector>

#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

Rally* Self(lua_State* L) {
	Rally* r = CLuaHandle::GetHandleSynced(L) ? Rally::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Rally is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
std::vector<float> Numbers(lua_State* L, int t) {
	std::vector<float> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
	}
	return out;
}

int LValues(lua_State* L) {
	Core::Rally::Values& v = Self(L)->state.values;
	v.moveOffDelay = luaL_checkfloat(L, A1);
	v.exitSide = luaL_checkfloat(L, A2);
	v.exitFwd = luaL_checkfloat(L, A3);
	return 0;
}
int LAssistStart(lua_State* L) { Self(L)->state.values.assistStart = luaL_checkfloat(L, A1); return 0; }
int LPoints(lua_State* L) {
	Rally* r = Self(L);
	const std::vector<float> v = Numbers(L, A2);
	std::vector<Core::Rally::Point> list;
	for (size_t i = 0; i + 1 < v.size(); i += 2) list.push_back({v[i], v[i + 1]});   // DESIGN: pairs
	r->state.points[Int(L, A1)] = list;
	return 0;
}
int LSidePoint(lua_State* L) {
	Rally* r = Self(L);
	const int def = Int(L, A1);
	r->state.pointsSet.erase(def);
	if (lua_isnoneornil(L, A2)) return 0;
	const float side = luaL_checkfloat(L, A2), fwd = luaL_optfloat(L, A3, 0.0f);
	r->state.pointsSet[def] = {{side, fwd}, {-side, fwd}};
	return 0;
}
int LAllow(lua_State* L) { return Yes(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Numbers(L, A3), lua_toboolean(L, A4), lua_toboolean(L, A5))); }
int LSet(lua_State* L) { Self(L)->Set(Int(L, A1), Int(L, A2), Numbers(L, A3), lua_toboolean(L, A4)); return 0; }
int LClear(lua_State* L) { Self(L)->Clear(Int(L, A1)); return 0; }
int LOrders(lua_State* L) {
	const Rally* r = Self(L);
	const auto it = r->state.rally.find(Int(L, A1));
	lua_pushnumber(L, it != r->state.rally.end() ? static_cast<float>(it->second.size()) : 0.0f);
	return 1;
}
int LFromFactory(lua_State* L) { Self(L)->FromFactory(Int(L, A1), Int(L, A2)); return 0; }
int LFrame(lua_State* L) {
	Rally* r = Self(L);
	ScopedTimer t(hashString("KT1::Rally"));
	r->Frame(Int(L, A1));
	return 0;
}
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LGiven(lua_State* L) { Self(L)->Given(Int(L, A1)); return 0; }
int LGuardAllow(lua_State* L) { return Yes(L, Self(L)->GuardAllow(Int(L, A1), Int(L, A2), Numbers(L, A3), lua_toboolean(L, A4))); }
int LAssistFrame(lua_State* L) { Self(L)->AssistFrame(Int(L, A1)); return 0; }
int LOf(lua_State* L) {
	const int of = Self(L)->Of(Int(L, A1));
	if (of == Doors::NO_UNIT) return 0;
	lua_pushnumber(L, static_cast<float>(of));
	return 1;
}

int LCreatedGuard(lua_State* L) {   // a factory takes the player's guard order (R10)
	CUnit* u = Doors::Unit(Int(L, A1));
	if (u == nullptr || !u->unitDef->IsFactoryUnit() || Doors::HasDesc(*u, CMD_GUARD)) return 0;
	SCommandDescription d;
	d.id = CMD_GUARD;
	d.type = CMDTYPE_ICON_UNIT;
	d.name = "Guard";
	d.action = "guard";
	d.tooltip = "Order a factory to build from another factory's queue";
	Doors::InsertDesc(*u, std::move(d));
	return 0;
}

} // namespace

// fac_guard.lua's call-ins
int Rally::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	if (callin == "AllowCommand" && lua_toint(L, first + 3) != CMD_GUARD) return 0;   // DESIGN: unit, def, team, command
	return PassDoors::Answer(L, first, callin, {{"AllowCommand", LGuardAllow, {0, 3, 4, 9}}, {"UnitCreated", LCreatedGuard, {0}}, {"UnitDestroyed", LDestroyed, {0}}});   // DESIGN: the call-ins' arguments
}

void Rally::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"AssistStart", LAssistStart}, {"Points", LPoints}, {"SidePoint", LSidePoint}, {"Allow", LAllow}, {"Set", LSet}, {"Clear", LClear}, {"Orders", LOrders}, {"FromFactory", LFromFactory}, {"Frame", LFrame}, {"Destroyed", LDestroyed}, {"Given", LGiven}, {"GuardAllow", LGuardAllow}, {"AssistFrame", LAssistFrame}, {"Of", LOf}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
