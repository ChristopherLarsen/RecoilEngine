/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Formations: its call-ins, and Spring.KT1.Formations, synced callers only (tests).
//   Move(units, x, z, fx, fz, kind[, travel = true[, shift[, order]]]) -> { { id, x, z, front }, ... }   UseFixture(name | nil)
//   GuardValues([first ring, ring places, squeeze, spacing]) -> the four now; nil: no rings   Ring(unit) -> guarded, dx, dz | nil
//   Waits(unit) -> the group orders it still waits for (kt1orderspread), all those waiting   AiOrder(unit, cmd, params[, options]): as the computer player gives it

#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Core/Orders/AiOrder.h"
#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Host/ScriptIssue.h"
#include "Game/KT1/Rules/Formations/FormationsRule.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"

namespace KT1 {

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5, A6, A7, A8, A9 };

Formations* Self(lua_State* L) {
	Formations* r = CLuaHandle::GetHandleSynced(L) ? Formations::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Formations is off or not asked by synced code");
	return r;
}

int LMove(lua_State* L) {
	Formations* r = Self(L);
	std::vector<int32_t> units;
	const int n = lua_istable(L, A1) ? static_cast<int>(lua_objlen(L, A1)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, A1, i);
		units.push_back(lua_toint(L, -1));
		lua_pop(L, 1);
	}
	Formations::MoveOrder o;
	o.x = luaL_checkfloat(L, A2);
	o.z = luaL_checkfloat(L, A3);
	o.fx = luaL_optfloat(L, A4, 0.0f);
	o.fz = luaL_optfloat(L, A5, 0.0f);
	o.kind = luaL_optfloat(L, A6, 0.0f);
	o.travel = lua_isnoneornil(L, A7) || lua_toboolean(L, A7);
	o.shift = lua_toboolean(L, A8);
	o.order = luaL_optint(L, A9, 0);
	const KT1ScriptIssue oneOrder;   // as a player's formation order (Formations::Serve): one command to all of them
	const std::vector<Core::Formations::Slot> slots = r->Move(units, o);
	lua_createtable(L, static_cast<int>(slots.size()), 0);
	for (size_t i = 0; i < slots.size(); ++i) {
		lua_createtable(L, 0, A4);
		LuaPushNamedNumber(L, "id", slots[i].id);
		LuaPushNamedNumber(L, "x", slots[i].x);
		LuaPushNamedNumber(L, "z", slots[i].z);
		LuaPushNamedBool(L, "front", slots[i].front);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int LUseFixture(lua_State* L) { Self(L)->UseFixture(luaL_optstring(L, A1, "")); return 0; }
int LGuardValues(lua_State* L) {
	Formations* r = Self(L);
	if (lua_isnumber(L, A1)) {
		r->guard.firstRing = luaL_checkint(L, A1);
		r->guard.ringPlaces = luaL_checkint(L, A2);
		r->guard.squeeze = luaL_checkfloat(L, A3);
		r->guard.spacingExtra = luaL_checkfloat(L, A4);
	}
	if (!r->hasGuard) return 0;
	lua_pushnumber(L, r->guard.firstRing);
	lua_pushnumber(L, r->guard.ringPlaces);
	lua_pushnumber(L, r->guard.squeeze);
	lua_pushnumber(L, r->guard.spacingExtra);
	return A4;
}
int LRing(lua_State* L) {
	Self(L);
	int guarded = Doors::NO_UNIT;
	float dx = 0, dz = 0;
	if (!Orders::Internal::RingOf(luaL_checkint(L, A1), guarded, dx, dz)) return 0;
	lua_pushnumber(L, static_cast<float>(guarded));
	lua_pushnumber(L, dx);
	lua_pushnumber(L, dz);
	return A3;
}

int LWaits(lua_State* L) {
	const auto& batches = Self(L)->state.batches;
	const int32_t unit = luaL_checkint(L, A1);
	lua_pushnumber(L, static_cast<float>(std::count_if(batches.begin(), batches.end(), [unit](const auto& b) { return b.Has(unit); })));
	lua_pushnumber(L, static_cast<float>(batches.size()));
	return A2;
}
int LAiOrder(lua_State* L) {
	Self(L);
	CUnit* u = Doors::Unit(luaL_checkint(L, A1));
	luaL_checktype(L, A3, LUA_TTABLE);
	if (u == nullptr) return 0;
	Command c(luaL_checkint(L, A2), static_cast<unsigned char>(luaL_optint(L, A4, 0)));
	for (int i = 1, n = static_cast<int>(lua_objlen(L, A3)); i <= n; ++i) {
		lua_rawgeti(L, A3, i);
		c.PushParam(luaL_checkfloat(L, -1));
		lua_pop(L, 1);
	}
	const Core::Orders::AiOrder chosen(u->id);
	u->commandAI->GiveCommand(c, -1, true, true);   // KT1 lint: allow direct-write,number-label a test's order; no player
	return 0;
}

// dev reader (FRM-005 v1): do the two units share a formation lane? A missing unit shares none
int LShareLane(lua_State* L) {
	Formations* r = Self(L);
	const CUnit* a = Doors::Unit(luaL_checkint(L, A1));
	const CUnit* b = Doors::Unit(luaL_checkint(L, A2));
	lua_pushboolean(L, a != nullptr && b != nullptr && r->ShareLane(*a, *b));
	return 1;
}

// dev reader (DIAG AI-005-F): the unit's hold record: group, capped, cap pending, the speed it was last set to (elmos a second)
int LHeld(lua_State* L) {
	Formations* r = Self(L);
	if (r == nullptr) return 0;
	const auto it = r->state.held.find(luaL_checkint(L, A1));
	if (it == r->state.held.end()) return 0;
	lua_pushnumber(L, static_cast<float>(it->second.group));
	lua_pushboolean(L, it->second.capped);
	lua_pushboolean(L, it->second.capPending);
	lua_pushnumber(L, it->second.boostSet ? static_cast<float>(it->second.boost) : -1.0f);
	return A4;
}

} // namespace

bool Formations::PassGone(const std::string& name, const UnitGone& gone) {
	if (name == "Group guard rings") Orders::Internal::DropRing(gone.unit);
	else {
		state.CancelPending(gone.unit);
		state.DropHold(gone.unit);
	}
	return true;
}

int Formations::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	constexpr int TEAM = 2, COMMAND = 3, PLAYER = 7;   // DESIGN: AllowCommand's arguments after the unit
	const int unit = luaL_checkint(L, first);
	const bool rings = name == "Group guard rings";
	if (callin == "UnitDestroyed") {
		if (rings) Orders::Internal::DropRing(unit);
		else {
			state.CancelPending(unit);
			state.DropHold(unit);
		}
		return 0;
	}
	if (callin == "UnitGiven") {
		// Match ChangeTeamReset. An allied gift keeps its command queue.
		if (!teamHandler.AlliedTeams(luaL_checkint(L, first + TEAM + 1), luaL_checkint(L, first + TEAM))) {
			state.CancelPending(unit);
			EndHold(unit);
		}
		return 0;
	}
	if (callin == "UnitCommand") {
		if (issuing) {
			chosen = {};
			return 0;
		}
		if (!state.batches.empty() || (state.held.contains(unit) && lua_tointeger(L, first + COMMAND) == CMD_REMOVE))
			Heard(unit, PlacedAsk::ReadCommand(L, first), luaL_optint(L, first + PLAYER, -1));
		return 0;
	}
	if (callin != "AllowCommand" || rings) return 0;
	const CUnit* u = Doors::Unit(unit);
	if (u == nullptr) return 0;
	const Command c = PlacedAsk::ReadCommand(L, first);
	lua_pushboolean(L, Allow(c, *u, luaL_checkint(L, first + TEAM), luaL_optint(L, first + PLAYER, -1)));
	return 1;
}

OrderAnswer Formations::PassAllow(const std::string& name, const OrderAsk& ask) {
	const CUnit* u = name == "Group guard rings" ? nullptr : Doors::Unit(ask.unit);
	return u == nullptr ? OrderAnswer::Nothing : OrderSays(Allow(ask.order, *u, ask.team, ask.player));
}
bool Formations::PassHears(const std::string&, const OrderAsk& order) {
	if (issuing) chosen = {};
	else if (!state.batches.empty() || (order.Id() == CMD_REMOVE && state.held.contains(order.unit))) Heard(order.unit, order.order, order.player);
	return true;
}

void Formations::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Move", LMove}, {"UseFixture", LUseFixture}, {"GuardValues", LGuardValues}, {"Ring", LRing}, {"Held", LHeld}, {"ShareLane", LShareLane}, {"Waits", LWaits}, {"AiOrder", LAiOrder}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
