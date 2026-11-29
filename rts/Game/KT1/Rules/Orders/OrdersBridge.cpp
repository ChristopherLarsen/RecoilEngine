/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: the GG.Ord readers' part of OrdersBridge.h (LUA-FREE S12): what other gadgets read from ord_orders.lua's
// tables, from the engine's state while ord_orders stands down (on mode). The rest of the header's list is not here yet.

#include "OrdersBridge.h"

#include <algorithm>
#include <vector>

#include "OrdersInternal.h"

#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/OrdersState.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1 {

namespace {

namespace CO = Core::Orders;

// synced only, and only while system Orders runs (Internal::State() is nullptr while it is off)
CO::State* Live(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return nullptr;
	return Orders::Internal::State();
}

CO::UnitId Unit(lua_State* L, int i) { return static_cast<CO::UnitId>(luaL_checkint(L, i)); }

// GuardRepair(builderID) -> unitID|nil   (Lua GG.Ord.guardRepair[b])
int LGuardRepair(lua_State* L) {
	CO::State* s = Live(L);
	if (s == nullptr) return 0;
	const auto slot = s->SlotOf(Unit(L, 1));
	if (slot == Core::DenseIndex::NONE || s->guardRepair[slot] == CO::NO_UNIT) return 0;
	lua_pushnumber(L, s->guardRepair[slot]);
	return 1;
}

// GuardShields() -> { [builderID] = unitID }   (Lua GG.Ord.guardShield)
int LGuardShields(lua_State* L) {
	CO::State* s = Live(L);
	if (s == nullptr) return 0;
	lua_newtable(L);
	const int32_t n = s->units.index.Size();
	for (int32_t slot = 0; slot < n; ++slot) {
		if (s->guardShield[slot] == CO::NO_UNIT) continue;
		lua_pushnumber(L, s->guardShield[slot]);
		lua_rawseti(L, -2, s->units.index.IdOf(slot));
	}
	return 1;
}

// ClearGuardShield(builderID) ->   (Lua GG.Ord.guardShield[b] = nil)
int LClearGuardShield(lua_State* L) {
	CO::State* s = Live(L);
	if (s == nullptr) return 0;
	const auto slot = s->SlotOf(Unit(L, 1));
	if (slot != Core::DenseIndex::NONE) s->guardShield[slot] = CO::NO_UNIT;
	return 0;
}

// Refused(unitID, frame) -> bool   (Lua GG.Ord.Refused: (stripped[u] or -10) >= f - 1)
int LRefused(lua_State* L) {
	CO::State* s = Live(L);
	if (s == nullptr) return 0;
	constexpr CO::Step NEVER = -10;   // DESIGN (the Lua's): stripped[u] or -10
	const auto slot = s->SlotOf(Unit(L, 1));
	const CO::Step at = (slot == Core::DenseIndex::NONE || s->stripped[slot] == CO::NO_STEP) ? NEVER : s->stripped[slot];
	const CO::Step f = static_cast<CO::Step>(luaL_checkint(L, 2));
	lua_pushboolean(L, at >= f - 1);
	return 1;
}

// Failures() -> { { unit=, frame=, why= }, ... }   (Lua GG.Ord.failures; test instrument)
int LFailures(lua_State* L) {
	CO::State* s = Live(L);
	if (s == nullptr) return 0;
	lua_createtable(L, static_cast<int>(s->failures.size()), 0);
	int i = 0;
	for (const CO::Failure& e : s->failures) {
		lua_createtable(L, 0, 3);
		LuaPushNamedNumber(L, "unit", e.unit);
		LuaPushNamedNumber(L, "frame", e.step);
		LuaPushNamedString(L, "why", CO::FailReasonName(e.why));
		lua_rawseti(L, -2, ++i);
	}
	return 1;
}

// HasFerry(transportID) -> bool; FerryMarker(transportID) -> unitID|nil; FerryWaiting(transportID) -> { unitID, ... }
const CO::FerryRoute* Route(lua_State* L, CO::State* s) {
	const auto slot = s->SlotOf(Unit(L, 1));
	if (slot == Core::DenseIndex::NONE || !s->ferry[slot].active) return nullptr;
	return &s->ferry[slot];
}
int LHasFerry(lua_State* L) {
	CO::State* s = Live(L);
	if (s == nullptr) return 0;
	lua_pushboolean(L, Route(L, s) != nullptr);
	return 1;
}
int LFerryMarker(lua_State* L) {
	CO::State* s = Live(L);
	const CO::FerryRoute* r = (s == nullptr) ? nullptr : Route(L, s);
	if (r == nullptr || r->marker == CO::NO_UNIT) return 0;
	lua_pushnumber(L, r->marker);
	return 1;
}
int LFerryWaiting(lua_State* L) {
	CO::State* s = Live(L);
	const CO::FerryRoute* r = (s == nullptr) ? nullptr : Route(L, s);
	if (r == nullptr) return 0;
	lua_createtable(L, static_cast<int>(r->waiting.size()), 0);
	for (size_t i = 0; i < r->waiting.size(); ++i) {
		lua_pushnumber(L, r->waiting[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 1;
}

} // namespace

void PushOrdersBridge(lua_State* L) {
	LuaPushRawNamedCFunc(L, "GuardRepair", LGuardRepair);
	LuaPushRawNamedCFunc(L, "GuardShields", LGuardShields);
	LuaPushRawNamedCFunc(L, "ClearGuardShield", LClearGuardShield);
	LuaPushRawNamedCFunc(L, "Refused", LRefused);
	LuaPushRawNamedCFunc(L, "Failures", LFailures);
	LuaPushRawNamedCFunc(L, "HasFerry", LHasFerry);
	LuaPushRawNamedCFunc(L, "FerryMarker", LFerryMarker);
	LuaPushRawNamedCFunc(L, "FerryWaiting", LFerryWaiting);
}

} // namespace KT1
