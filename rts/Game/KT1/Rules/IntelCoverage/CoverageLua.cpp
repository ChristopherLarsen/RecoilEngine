/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule IntelCoverage: Spring.KT1.IntelCoverage, synced callers only (int_coverage.lua).
//   Values(t)  t[name] = number or boolean, every name of Core/IntelCoverage/CoveragePlan.cpp    Defs(t)  t[defID] = { ... }
//   UnitCreated(u, def)  Adopt(u, def)  UnitDestroyed(u)  UnitGiven(u)  Unsettle(u)  FakePlaced(b, j)  FakesGone(j)  SetRadius(u, kind, r)
//   Begin(f) -> nil or { jammer, place, ... }: fakes to make (true) or to remove (false), in this order
//   Run(f, changed) -> nil or { army, unit, from, ... }: from -1: army's dead ghost of unit is dropped; else it takes from's
//   State(a, u) -> "seen" | "contact" | "none" | nil    Also(a, u)    Known(a, fake)    HasArmy(a)
//   Blip(a, u) -> {army, id, state, x, z, defID?} or nil. Contacts disclose no type, source or fake flag.
//   OnBlipDestroyed(a, u, fn) -> registered. One callback per pair, fn(a, u) at the end of coverage; nil cancels.
//   Spoof(u) -> ox, oz    Source(u) -> { [kind] = { r, dr }, vision = { r, landed, under } }    JamReset(u) -> n, at    JamGap(u) -> frame

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRules.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace IC = Core::IntelCoverage;

namespace {

IntelCoverage* Self(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? IntelCoverage::Find() : nullptr; }

int32_t Unit(lua_State* L, int i) {
	const int u = luaL_checkint(L, i);
	if (u < 0 || static_cast<size_t>(u) >= unitHandler.MaxUnits()) luaL_error(L, "KT1.IntelCoverage: no unit id %d", u);
	return u;
}

float Number(lua_State* L, int t, const char* key, float otherwise) {
	lua_getfield(L, t, key);
	const float v = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : otherwise;
	lua_pop(L, 1);
	return v;
}
bool Flag(lua_State* L, int t, const char* key) {
	lua_getfield(L, t, key);
	const bool v = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return v;
}

int LValues(lua_State* L) {
	IntelCoverage* r = Self(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	if (r == nullptr) return 0;
	IC::Values v;
	for (size_t i = 0; i < IC::VALUES; ++i) {
		lua_getfield(L, 1, IC::ValueName(i));
		if (lua_isnumber(L, -1)) v.v[i] = lua_tofloat(L, -1);
		else if (lua_isboolean(L, -1)) v.v[i] = lua_toboolean(L, -1) ? 1.0f : 0.0f;
		else luaL_error(L, "KT1.IntelCoverage.Values: no value %s", IC::ValueName(i));
		lua_pop(L, 1);
	}
	r->SetValues(v);
	return 0;
}

int LDefs(lua_State* L) {
	IntelCoverage* r = Self(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	if (r == nullptr) return 0;
	std::vector<IC::Def> defs(unitDefHandler->NumUnitDefs() + 1);
	for (size_t id = 1; id < defs.size(); ++id) {
		lua_rawgeti(L, 1, static_cast<int>(id));
		if (lua_istable(L, -1)) {
			const int t = lua_gettop(L);
			IC::Def& d = defs[id];
			d.floater = Flag(L, t, "floater"); d.canMove = Flag(L, t, "canMove"); d.onoff = Flag(L, t, "onoff"); d.cloak = Flag(L, t, "cloak");
			d.mayCloak = Flag(L, t, "mayCloak"); d.air = Flag(L, t, "air"); d.hover = Flag(L, t, "hover"); d.radarStealth = Flag(L, t, "radarStealth");
			d.jamRadius = Number(L, t, "jamRadius", 0);
			d.fakes = static_cast<int32_t>(Number(L, t, "fakes", 0));
			d.spoofs = Flag(L, t, "spoofs"); d.spoofAsJammer = Flag(L, t, "spoofAsJammer");
			d.spoof = Number(L, t, "spoof", IC::NONE);
			d.react = std::max(0.0f, Number(L, t, "react", 0.0f));   // PARITY:12-057 seconds, the def's ReactivateTime; 0 none
			for (size_t k = 0; k < IC::KINDS; ++k) d.r[k] = Number(L, t, IC::KIND_NAME[k], 0);
		}
		lua_pop(L, 1);
	}
	r->SetDefs(std::move(defs));
	return 0;
}

int LUnitCreated(lua_State* L) { if (IntelCoverage* r = Self(L)) r->UnitCreated(Unit(L, 1), luaL_checkint(L, 2)); return 0; }
int LAdopt(lua_State* L) {   // a unit made before the gadget; one the rule has is left alone
	IntelCoverage* r = Self(L);
	const int32_t u = Unit(L, 1);
	if (r != nullptr && r->state.book.SlotOf(u) == 0 && r->state.sources.count(u) == 0) r->UnitCreated(u, luaL_checkint(L, 2));
	return 0;
}
int LUnitDestroyed(lua_State* L) { if (IntelCoverage* r = Self(L)) r->UnitDestroyed(Unit(L, 1)); return 0; }
int LUnitGiven(lua_State* L) { if (IntelCoverage* r = Self(L)) r->UnitGiven(Unit(L, 1)); return 0; }
int LUnsettle(lua_State* L) { if (IntelCoverage* r = Self(L)) r->Unsettle(Unit(L, 1)); return 0; }
int LFakePlaced(lua_State* L) { if (IntelCoverage* r = Self(L)) r->FakePlaced(Unit(L, 1), Unit(L, 2)); return 0; }
int LFakesGone(lua_State* L) { if (IntelCoverage* r = Self(L)) r->FakesGone(Unit(L, 1)); return 0; }

int LSetRadius(lua_State* L) {
	IntelCoverage* r = Self(L);
	const int32_t u = Unit(L, 1);
	const std::string kind = luaL_checkstring(L, 2);
	for (size_t k = 0; r != nullptr && k < IC::KINDS; ++k)
		if (kind == IC::KIND_NAME[k]) r->SetRadius(u, static_cast<IC::Kind>(k), luaL_optfloat(L, 3, 0));
	return 0;
}

int LBegin(lua_State* L) {
	IntelCoverage* r = Self(L);
	if (r == nullptr) return 0;
	const ScopedTimer timer(hashString(r->TimerName().c_str()));
	const auto& actions = r->Begin(luaL_checkint(L, 1));
	if (actions.empty()) return 0;
	lua_newtable(L);
	int n = 0;
	for (const auto& a : actions) {
		lua_pushnumber(L, a.unit); lua_rawseti(L, -2, ++n);
		lua_pushboolean(L, a.place); lua_rawseti(L, -2, ++n);
	}
	return 1;
}

int LRun(lua_State* L) {
	IntelCoverage* r = Self(L);
	if (r == nullptr) return 0;
	const ScopedTimer timer(hashString(r->TimerName().c_str()));
	const auto& notes = r->Run(luaL_checkint(L, 1), lua_toboolean(L, 2));
	if (notes.empty()) {
		if (!r->blipWatches.empty()) r->FlushBlips();
		return 0;
	}
	lua_newtable(L);
	int n = 0;
	for (const auto& x : notes)
		for (const int32_t v : {x.army, x.unit, x.share ? x.from : IC::NONE}) { lua_pushnumber(L, v); lua_rawseti(L, -2, ++n); }
	if (!r->blipWatches.empty()) r->FlushBlips();
	return 1;
}

int LState(lua_State* L) {
	const char* name = Self(L) != nullptr ? IntelCoverageApi::StateName(luaL_checkint(L, 1), luaL_checkint(L, 2)) : nullptr;
	if (name == nullptr) return 0;
	lua_pushstring(L, name);
	return 1;
}
int LHasArmy(lua_State* L) { lua_pushboolean(L, Self(L) != nullptr && IntelCoverageApi::HasArmy(luaL_checkint(L, 1))); return 1; }

const IC::Army* ArmyAt(lua_State* L) {
	const IntelCoverage* r = Self(L);
	if (r == nullptr) return nullptr;
	const auto it = r->state.armies.find(luaL_checkint(L, 1));
	return it != r->state.armies.end() ? &it->second : nullptr;
}
int LAlso(lua_State* L) {
	const IC::Army* a = ArmyAt(L);
	if (a == nullptr || a->also.count(luaL_checkint(L, 2)) == 0) return 0;
	lua_pushboolean(L, true);
	return 1;
}
int LKnown(lua_State* L) {
	const IC::Army* a = ArmyAt(L);
	if (a == nullptr || a->known.count(luaL_checkint(L, 2)) == 0) return 0;
	lua_pushboolean(L, true);
	return 1;
}

int LSpoof(lua_State* L) {
	const IntelCoverage* r = Self(L);
	if (r == nullptr) return 0;
	const auto it = r->state.spoof.find(luaL_checkint(L, 1));
	if (it == r->state.spoof.end()) return 0;
	lua_pushnumber(L, it->second[0]);
	lua_pushnumber(L, it->second[1]);
	return 2;
}

int LJamReset(lua_State* L) {
	const IntelCoverage* r = Self(L);
	if (r == nullptr) return 0;
	const auto it = r->state.jamReset.find(luaL_checkint(L, 1));
	if (it == r->state.jamReset.end()) return 0;
	lua_pushnumber(L, it->second.n);
	lua_pushnumber(L, it->second.at);
	return 2;
}
int LJamGap(lua_State* L) {
	const IntelCoverage* r = Self(L);
	if (r == nullptr) return 0;
	const auto it = r->state.jamGap.find(luaL_checkint(L, 1));
	if (it == r->state.jamGap.end()) return 0;
	lua_pushnumber(L, it->second);
	return 1;
}

int LSource(lua_State* L) {
	const IntelCoverage* r = Self(L);
	if (r == nullptr) return 0;
	const auto it = r->state.sources.find(luaL_checkint(L, 1));
	if (it == r->state.sources.end()) return 0;
	const IC::Source& s = it->second;
	lua_newtable(L);
	for (size_t k = 0; k < IC::KINDS; ++k) {
		if (!s.has[k]) continue;
		lua_newtable(L);
		lua_pushnumber(L, s.r[k]); lua_setfield(L, -2, "r");
		if (k >= IC::FIELD0 && s.field[k - IC::FIELD0].live) { lua_pushnumber(L, s.field[k - IC::FIELD0].dr); lua_setfield(L, -2, "dr"); }
		if (k == IC::VISION && s.landed != IC::NONE) { lua_pushboolean(L, s.landed == 1); lua_setfield(L, -2, "landed"); }
		if (k == IC::VISION && s.under != IC::NONE) { lua_pushboolean(L, s.under == 1); lua_setfield(L, -2, "under"); }
		lua_setfield(L, -2, IC::KIND_NAME[k]);
	}
	return 1;
}

using Kind = IC::BlipKind;
constexpr const char* WATCHES = "KT1.IntelCoverage.blipCallbacks";

const Core::IntelMemory::Record* Snapshot(int army, int id) {
	const auto* records = IntelMemoryApi::Records(army);
	if (records == nullptr) return nullptr;
	const auto it = records->find(id);
	return it == records->end() ? nullptr : &it->second;
}

Kind BlipView(const IntelCoverage& r, int army, int id) {
	const auto it = r.state.armies.find(army);
	const auto seen = it == r.state.armies.end() ? IC::Seen::Nothing : it->second.Of(id);
	return IC::BlipOf(seen, Snapshot(army, id) != nullptr);
}

int LBlip(lua_State* L) {
	const IntelCoverage* r = Self(L);
	const int army = luaL_checkint(L, 1), id = Unit(L, 2);
	if (r == nullptr || !teamHandler.IsValidAllyTeam(army)) return 0;
	if (!CLuaHandle::GetHandleFullRead(L) && CLuaHandle::GetHandleReadAllyTeam(L) != army) return 0;
	const Kind kind = BlipView(*r, army, id);
	if (kind == Kind::Absent) return 0;
	float x, z;
	int def = -1;
	if (kind == Kind::Remembered) {
		const auto& record = *Snapshot(army, id);
		x = record.x; z = record.z; def = record.def;
	} else {
		const CUnit* unit = unitHandler.GetUnit(id);
		if (unit == nullptr) return 0;
		if (kind == Kind::Sight) {
			x = unit->pos.x; z = unit->pos.z; def = unit->unitDef->id;
		} else if (r->state.values.On(IC::V::ContactSnap)) {
			const auto pos = r->ContactPosition(id, unit->pos.x, unit->pos.z);
			x = pos[0]; z = pos[1];
		} else {
			const float3 pos = unit->GetErrorPos(army);
			x = pos.x; z = pos.z;
		}
	}
	lua_newtable(L);
	lua_pushinteger(L, army); lua_setfield(L, -2, "army");
	lua_pushinteger(L, id); lua_setfield(L, -2, "id");
	lua_pushstring(L, kind == Kind::Sight ? "seen" : kind == Kind::Contact ? "contact" : "remembered");
	lua_setfield(L, -2, "state");
	lua_pushnumber(L, x); lua_setfield(L, -2, "x");
	lua_pushnumber(L, z); lua_setfield(L, -2, "z");
	if (def >= 0) { lua_pushinteger(L, def); lua_setfield(L, -2, "defID"); }
	return 1;
}

int LOnBlipDestroyed(lua_State* L) {
	IntelCoverage* r = Self(L);
	const auto* handle = CLuaHandle::GetHandle(L);
	if (r == nullptr || handle == nullptr || handle->GetName() != "LuaRules"
		|| !CLuaHandle::GetHandleFullRead(L) || !CLuaHandle::GetHandleFullCtrl(L)) return 0;
	const int army = luaL_checkint(L, 1), id = Unit(L, 2);
	if (!teamHandler.IsValidAllyTeam(army)) return 0;
	const bool watch = !lua_isnoneornil(L, 3);
	if (watch) luaL_checktype(L, 3, LUA_TFUNCTION);
	lua_getfield(L, LUA_REGISTRYINDEX, WATCHES);
	if (!lua_istable(L, -1)) {
		r->blipWatches.clear();   // a reloaded VM cannot use references from the old one
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_REGISTRYINDEX, WATCHES);
	}
	const IC::BlipKey key{army, id};
	auto& watches = r->blipWatches;
	if (const auto it = watches.find(key); it != watches.end()) {
		luaL_unref(L, -1, it->second.ref);
		watches.erase(it);
	}
	if (watch && BlipView(*r, army, id) != Kind::Absent) {
		lua_pushvalue(L, 3);
		watches.emplace(key, IC::BlipWatch{luaL_ref(L, -2)});
	}
	lua_pushboolean(L, watches.count(key) != 0);
	return 1;
}

int LBlips(lua_State* L) {   // { [jammer] = { its fakes } }
	const IntelCoverage* r = Self(L);
	lua_newtable(L);
	if (r == nullptr) return 1;
	for (const auto& [jammer, fakes] : r->state.blips) {
		lua_createtable(L, static_cast<int>(fakes.size()), 0);
		for (size_t i = 0; i < fakes.size(); ++i) {
			lua_pushinteger(L, fakes[i]);
			lua_rawseti(L, -2, static_cast<int>(i) + 1);
		}
		lua_rawseti(L, -2, jammer);
	}
	return 1;
}

} // namespace

void IntelCoverage::BlipSourceGone(int unit) {
	// Preserve the edge if the engine reuses this id before the next coverage pass.
	for (auto& [key, watch] : blipWatches)
		if (key.second == unit && Snapshot(key.first, unit) == nullptr) watch.gone = true;
}

void IntelCoverage::FlushBlips() {
	lua_State* L = luaRules != nullptr ? luaRules->syncedLuaHandle.GetLuaState() : nullptr;
	if (L == nullptr) { blipWatches.clear(); return; }
	const int top = lua_gettop(L);
	lua_getfield(L, LUA_REGISTRYINDEX, WATCHES);
	if (!lua_istable(L, -1)) { blipWatches.clear(); lua_settop(L, top); return; }
	const auto ready = IC::RetireBlips(blipWatches, [this](int army, int id) { return BlipView(*this, army, id); });
	for (const auto& [key, ref] : ready) {
		lua_rawgeti(L, -1, ref);
		luaL_unref(L, -2, ref);
		lua_pushinteger(L, key.first);
		lua_pushinteger(L, key.second);
		if (lua_pcall(L, 2, 0, 0) != 0) {
			const char* error = lua_tostring(L, -1);
			LOG_L(L_ERROR, "[KT1] OnBlipDestroyed(%d, %d): %s", key.first, key.second, error ? error : "callback failed");
			lua_pop(L, 1);
		}
	}
	lua_settop(L, top);
}

void IntelCoverage::PushLua(lua_State* L) {
	const std::pair<const char*, lua_CFunction> calls[] = {{"Values", LValues}, {"Defs", LDefs}, {"UnitCreated", LUnitCreated}, {"Adopt", LAdopt},
		{"UnitDestroyed", LUnitDestroyed}, {"UnitGiven", LUnitGiven}, {"Unsettle", LUnsettle}, {"FakePlaced", LFakePlaced}, {"FakesGone", LFakesGone},
		{"SetRadius", LSetRadius}, {"Begin", LBegin}, {"Run", LRun}, {"State", LState}, {"HasArmy", LHasArmy}, {"Also", LAlso}, {"Known", LKnown},
		{"Spoof", LSpoof}, {"JamReset", LJamReset}, {"JamGap", LJamGap}, {"Source", LSource}, {"Blips", LBlips},
		{"Blip", LBlip}, {"OnBlipDestroyed", LOnBlipDestroyed}};
	for (const auto& [name, fn] : calls) LuaPushRawNamedCFunc(L, name, fn);
}

} // namespace KT1
