/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: Spring.KT1.Carry, synced callers only (spc_cargo.lua, spc_staging.lua).
//   Values{ need = 9 numbers, use = 9, naval_interval, low_fuel, repair_steps, speed, accel, turn }   Defs(t)  t[defID] = { ... }
//   cargo:  Fits(t, c)  SelectLoad(t, list) -> taken, left  Used(t) -> s, m, l, slots s, m, l  Full(t)  NoteRefused(t, n, add)
//           Note(t) -> n, frame   Loaded(c, def, t)  Unloaded(c, t)  Store(c, a)  Release(c) -> n  Pend(c, a)  IsCarrier(c)  Free(c)
//           StoredCount(c)  Stored(c) -> list | nil  CarrierOf(a)  CargoAllow(u, def, team, cmd, params) -> bool  AllowLoad(t, c) -> bool
//           PreDamaged(u, damage) -> true: takes none   CargoFrame(f)  CargoDestroyed(u)  SetCargoDies(on)  SetNavalInterval(s)
//   pads:   Size(a)  Capacity(p)  FreeSlots(p)  FitsPad(p, a)  Pick(p)  Occupants(p)  PadOf(a)  SlotOf(a)  Waiting(p)  Emptied(a)
//           Restoring(a)  Needs(a)  Leave(a)  Attach(p, a)  Refuel(c)  RepairRate(c)  SetAutoDock(on)  IdleLandFailures()
//           Created(u, def)  PadsDestroyed(u)  PadsFrame(f)  Damaged(u, d)  Ordered(u, cmd)
//           Fallback(u, def, team, cmd, params) -> remove   Allow(u, def, team, cmd, params, shift) -> 0 yes, 1 no, 2 refuse

#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace CY = Core::Carry;

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

Carry* Self(lua_State* L) {
	Carry* r = CLuaHandle::GetHandleSynced(L) ? Carry::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Carry is off or not asked by synced code");
	return r;
}
int32_t Int(lua_State* L, int i) { return luaL_checkint(L, i); }

std::optional<float> Get(lua_State* L, const char* key) {   // of the table on top
	lua_getfield(L, -1, key);
	std::optional<float> v;
	if (lua_isnumber(L, -1)) v = lua_tofloat(L, -1);
	lua_pop(L, 1);
	return v;
}
float Num(lua_State* L, const char* key) { return Get(L, key).value_or(0.0f); }
bool Flag(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	const bool v = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return v;
}
std::vector<float> Numbers(lua_State* L, int t) {
	std::vector<float> out;
	if (!lua_istable(L, t)) return out;
	const int n = static_cast<int>(lua_objlen(L, t));
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
	}
	return out;
}
std::vector<float> List(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	std::vector<float> v = Numbers(L, lua_gettop(L));
	lua_pop(L, 1);
	return v;
}
int Push(lua_State* L, float v) { lua_pushnumber(L, v); return 1; }
int Push(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
int PushIds(lua_State* L, const std::vector<int32_t>& list) {
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, static_cast<float>(list[i]));
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int PushIds(lua_State* L, const std::map<int32_t, std::vector<int32_t>>& m, int32_t key) {
	const auto it = m.find(key);
	return it != m.end() ? PushIds(L, it->second) : 0;
}
int PushId(lua_State* L, const std::map<int32_t, int32_t>& m, int32_t key) {
	const auto it = m.find(key);
	return it != m.end() ? Push(L, static_cast<float>(it->second)) : 0;
}

void Rows(const std::vector<float>& in, std::array<Core::Cargo::Room, Core::Cargo::CLASSES>& out) {
	size_t i = 0;
	for (Core::Cargo::Room& row : out) {
		for (float& x : row) {
			if (i < in.size()) x = in[i];
			++i;
		}
	}
}

int LValues(lua_State* L) {
	Carry* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	lua_settop(L, A1);
	Rows(List(L, "need"), r->state.room.need);
	Rows(List(L, "use"), r->state.room.use);
	if (const auto v = Get(L, "naval_interval")) r->state.navalInterval = *v;
	r->state.lowFuel = Num(L, "low_fuel");
	r->state.repairSteps = Num(L, "repair_steps");
	r->state.empty = {Num(L, "speed"), Num(L, "accel"), Num(L, "turn")};
	FuelApi::SetLowDefault(r->state.lowFuel);
	FuelApi::Drive();
	return 0;
}

CY::Def ReadDef(lua_State* L) {   // of the table on top
	CY::Def d;
	const std::vector<float> slots = List(L, "slots");
	d.hasSlots = slots.size() == d.slots.size();
	if (d.hasSlots) std::copy(slots.begin(), slots.end(), d.slots.begin());
	d.unloadInterval = Get(L, "unload_interval");
	d.storage = Get(L, "storage");
	d.naval = Flag(L, "naval");
	d.loadRate = Get(L, "load_rate");
	d.size = static_cast<int32_t>(Get(L, "size").value_or(0.0f)) - 1;   // DESIGN: 1 small, 2 medium, 3 large; none: no size
	d.spacing = List(L, "spacing");
	d.loadTime = List(L, "load_time");
	if (d.loadTime.size() < 2) d.loadTime.clear();   // DESIGN: two points
	d.padSlots = Get(L, "pad_slots");
	d.refuel = Get(L, "refuel");
	d.repairAmount = Num(L, "repair_amount");
	d.repairEnergy = Num(L, "repair_energy");
	d.fuelCap = Num(L, "fuel_cap");
	d.canDock = Flag(L, "dock");
	d.canCall = Flag(L, "call");
	d.canTransport = Flag(L, "transport");
	d.winged = Flag(L, "winged");
	d.padSize = Get(L, "pad_size");
	d.rise90 = Get(L, "rise90");
	d.climbRate = Get(L, "climb_rate");
	d.combatTurn = Get(L, "combat_turn");
	d.idleLand = Get(L, "idle_land");
	return d;
}

int LDefs(lua_State* L) {
	Carry* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	const int n = unitDefHandler->NumUnitDefs();
	r->state.defs.assign(static_cast<size_t>(n) + 1, {});
	for (int id = 1; id <= n; ++id) {
		lua_rawgeti(L, A1, id);
		if (lua_istable(L, -1)) r->state.defs[static_cast<size_t>(id)] = ReadDef(L);
		lua_pop(L, 1);
	}
	return 0;
}

CUnit& Must(lua_State* L, int i) {
	CUnit* u = CarryWorld::Unit(Int(L, i));
	if (u == nullptr) luaL_error(L, "KT1.Carry: no unit %d", Int(L, i));
	return *u;
}

int LFits(lua_State* L) { const Carry* r = Self(L); return Push(L, r->FitsCargo(Must(L, A1), Must(L, A2))); }
int LSelectLoad(lua_State* L) {
	const Carry* r = Self(L);
	std::vector<int32_t> cands, taken, left;
	for (const float c : Numbers(L, A2)) cands.push_back(static_cast<int32_t>(c));
	r->SelectLoad(Int(L, A1), cands, taken, left);
	return PushIds(L, taken) + PushIds(L, left);
}
int LUsed(lua_State* L) {
	const Carry* r = Self(L);
	const Core::Cargo::Transport t = r->View(Must(L, A1));
	if (!t.hasSlots) return 0;
	for (const float x : Core::Cargo::Used(t, r->state.room)) lua_pushnumber(L, x);
	for (const float x : t.slots) lua_pushnumber(L, x);
	return Core::Cargo::CLASSES + Core::Cargo::CLASSES;
}
int LFull(lua_State* L) { const Carry* r = Self(L); return Push(L, r->Full(Must(L, A1))); }
int LNoteRefused(lua_State* L) { Self(L)->NoteRefused(Int(L, A1), Int(L, A2), lua_toboolean(L, A3)); return 0; }
int LNote(lua_State* L) {
	const Carry* r = Self(L);
	const auto it = r->state.notes.find(Int(L, A1));
	if (it == r->state.notes.end()) return 0;
	return Push(L, static_cast<float>(it->second.n)) + Push(L, static_cast<float>(it->second.frame));
}
int LLoaded(lua_State* L) { Self(L)->Loaded(Int(L, A1), Int(L, A2), Int(L, A3)); return 0; }
int LUnloaded(lua_State* L) { Self(L)->Unloaded(Int(L, A1), Int(L, A2)); return 0; }
int LStore(lua_State* L) { Self(L)->Store(Int(L, A1), Int(L, A2)); return 0; }
int LRelease(lua_State* L) { return Push(L, static_cast<float>(Self(L)->Release(Int(L, A1)))); }
int LPend(lua_State* L) { Self(L)->Pend(Int(L, A1), Int(L, A2)); return 0; }
int LIsCarrier(lua_State* L) { return Push(L, Self(L)->IsCarrier(Int(L, A1))); }
int LFree(lua_State* L) { return Push(L, Self(L)->FreePlaces(Int(L, A1))); }
int LStoredCount(lua_State* L) { return Push(L, static_cast<float>(Self(L)->state.StoredCount(Int(L, A1)))); }
int LStored(lua_State* L) { return PushIds(L, Self(L)->state.stored, Int(L, A1)); }
int LCarrierOf(lua_State* L) { return PushId(L, Self(L)->state.carrierOf, Int(L, A1)); }
Carry::OrderIn OrderOf(lua_State* L) {
	Carry::OrderIn o{Int(L, A1), Int(L, A2), Int(L, A3), Int(L, A4), Numbers(L, A5), false};
	o.shift = lua_toboolean(L, A6);
	return o;
}
int LCargoAllow(lua_State* L) { Carry* r = Self(L); return Push(L, r->AllowCargoOrder(OrderOf(L))); }
int LAllowLoad(lua_State* L) { return Push(L, Self(L)->AllowLoad(Int(L, A1), Int(L, A2))); }
int LPreDamaged(lua_State* L) { return Push(L, Self(L)->PreDamaged(Int(L, A1), luaL_checkfloat(L, A2))); }
int LCargoFrame(lua_State* L) {
	ScopedTimer t(hashString("KT1::Carry"));
	Self(L)->CargoFrame(Int(L, A1));
	return 0;
}
int LCargoDestroyed(lua_State* L) { Self(L)->CargoDestroyed(Int(L, A1)); return 0; }
int LSetCargoDies(lua_State* L) { Self(L)->state.cargoDies = lua_toboolean(L, A1); return 0; }
int LSetNavalInterval(lua_State* L) { Self(L)->state.navalInterval = luaL_checkfloat(L, A1); return 0; }

int LSize(lua_State* L) { return Push(L, Self(L)->Size(Int(L, A1))); }
int LCapacity(lua_State* L) { return Push(L, Self(L)->Capacity(Int(L, A1))); }
int LFreeSlots(lua_State* L) { return Push(L, Self(L)->FreeSlots(Int(L, A1))); }
int LFitsPad(lua_State* L) { return Push(L, Self(L)->Fits(Int(L, A1), Int(L, A2))); }
int LPick(lua_State* L) {
	const int32_t a = Self(L)->PickWaiting(Int(L, A1));
	return a >= 0 ? Push(L, static_cast<float>(a)) : 0;
}
int LOccupants(lua_State* L) { return PushIds(L, Self(L)->state.occupants, Int(L, A1)); }
int LWaiting(lua_State* L) { return PushIds(L, Self(L)->state.waiting, Int(L, A1)); }
int LPadOf(lua_State* L) { return PushId(L, Self(L)->state.padOf, Int(L, A1)); }
int LSlotOf(lua_State* L) { return PushId(L, Self(L)->state.slotOf, Int(L, A1)); }
int LEmptied(lua_State* L) {   // the values from before the penalty, by move type key; nothing: not penalised
	const Carry* r = Self(L);
	const auto it = r->state.emptied.find(Int(L, A1));
	if (it == r->state.emptied.end()) return 0;
	lua_createtable(L, 0, static_cast<int>(it->second.size()));
	for (size_t k = 0; k < it->second.size(); ++k) {
		if (!it->second[k]) continue;
		lua_pushnumber(L, *it->second[k]);
		lua_setfield(L, -2, Carry::MoveKey(k));
	}
	return 1;
}
int LRestoring(lua_State* L) { return Push(L, Self(L)->state.restoring.count(Int(L, A1)) != 0); }
int LNeeds(lua_State* L) { return Push(L, Self(L)->Needs(Int(L, A1))); }
int LLeave(lua_State* L) { Self(L)->Leave(Int(L, A1)); return 0; }
int LAttach(lua_State* L) { Self(L)->Attach(Int(L, A1), Int(L, A2)); return 0; }
int LRefuel(lua_State* L) { return Push(L, Self(L)->CarrierRefuel(Int(L, A1))); }
int LRepairRate(lua_State* L) { return Push(L, Self(L)->CarrierRepairRate(Int(L, A1))); }
int LSetAutoDock(lua_State* L) { Self(L)->state.autoDock = lua_toboolean(L, A1); return 0; }
int LIdleLandFailures(lua_State* L) { return Push(L, static_cast<float>(Self(L)->state.idleLandFailures)); }
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1), Int(L, A2)); return 0; }
int LPadsDestroyed(lua_State* L) { Self(L)->PadsDestroyed(Int(L, A1)); return 0; }
int LPadsFrame(lua_State* L) {
	ScopedTimer t(hashString("KT1::Carry"));
	Self(L)->PadsFrame(Int(L, A1));
	return 0;
}
int LDamaged(lua_State* L) { Self(L)->Damaged(Int(L, A1), luaL_checkfloat(L, A2)); return 0; }
int LOrdered(lua_State* L) { Self(L)->Ordered(Int(L, A1), Int(L, A2)); return 0; }
int LFallback(lua_State* L) {
	Carry* r = Self(L);
	bool remove = false;
	r->Fallback(OrderOf(L), remove);
	return Push(L, remove);
}
int LAllow(lua_State* L) {
	Carry* r = Self(L);
	return Push(L, static_cast<float>(static_cast<int>(r->AllowOrder(OrderOf(L)))));
}

} // namespace

void Carry::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Defs", LDefs}, {"Fits", LFits}, {"SelectLoad", LSelectLoad}, {"Used", LUsed},
		{"Full", LFull}, {"NoteRefused", LNoteRefused}, {"Note", LNote}, {"Loaded", LLoaded}, {"Unloaded", LUnloaded}, {"Store", LStore},
		{"Release", LRelease}, {"Pend", LPend}, {"IsCarrier", LIsCarrier}, {"Free", LFree}, {"StoredCount", LStoredCount}, {"Stored", LStored},
		{"CarrierOf", LCarrierOf}, {"CargoAllow", LCargoAllow}, {"AllowLoad", LAllowLoad}, {"PreDamaged", LPreDamaged},
		{"CargoFrame", LCargoFrame}, {"CargoDestroyed", LCargoDestroyed}, {"SetCargoDies", LSetCargoDies},
		{"SetNavalInterval", LSetNavalInterval}, {"Size", LSize}, {"Capacity", LCapacity}, {"FreeSlots", LFreeSlots}, {"FitsPad", LFitsPad},
		{"Pick", LPick}, {"Occupants", LOccupants}, {"Waiting", LWaiting}, {"PadOf", LPadOf}, {"SlotOf", LSlotOf}, {"Emptied", LEmptied},
		{"Restoring", LRestoring}, {"Needs", LNeeds}, {"Leave", LLeave}, {"Attach", LAttach}, {"Refuel", LRefuel},
		{"RepairRate", LRepairRate}, {"SetAutoDock", LSetAutoDock}, {"IdleLandFailures", LIdleLandFailures}, {"Created", LCreated},
		{"PadsDestroyed", LPadsDestroyed}, {"PadsFrame", LPadsFrame}, {"Damaged", LDamaged}, {"Ordered", LOrdered},
		{"Fallback", LFallback}, {"Allow", LAllow}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
