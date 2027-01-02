/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: Spring.KT1.Abilities, synced callers only (development and tests).
//   SetUpgrades(u, n)  SetRebuild(u, on)  SetRate(u, rate)  Carrier(u) -> a carrier?, upgrades, toggle, spawned     Drones(u) -> list | nil     Station(u) -> want, job
//   Fixed(team, seconds | nil)  Names() -> { text }  Now(u, name's place, remove)  Upgraded(u) -> rate, task kind, progress, name, work | nil
//   Slot(u, 1 to 3) -> a name's place | 0    Installed(u, place)

#include <string>
#include <vector>

#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace {

enum Arg { A1 = 1, A2, A3 };

Abilities* Self(lua_State* L) {
	Abilities* r = CLuaHandle::GetHandleSynced(L) ? Abilities::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Abilities is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
int LSetUpgrades(lua_State* L) {
	Abilities* r = Self(L);
	r->SetUpgrades(Int(L, A1), Int(L, A2));
	r->Flush();
	return 0;
}
int LSetRebuild(lua_State* L) {
	Abilities* r = Self(L);
	r->SetRebuild(Int(L, A1), lua_toboolean(L, A2));
	r->Flush();
	return 0;
}
int LCarrier(lua_State* L) {
	const Abilities* r = Self(L);
	const auto it = r->state.carriers.find(Int(L, A1));
	if (it == r->state.carriers.end()) return 0;
	lua_pushboolean(L, true);
	lua_pushnumber(L, static_cast<float>(it->second.upgrades));
	lua_pushboolean(L, it->second.toggle);
	lua_pushnumber(L, static_cast<float>(it->second.spawned));
	return 4;   // DESIGN: the values pushed
}
int LSetRate(lua_State* L) {   // (u, rate): a test's carrier rate
	Abilities* r = Self(L);
	const auto it = r->state.carriers.find(Int(L, A1));
	if (it != r->state.carriers.end()) it->second.rate = luaL_checkfloat(L, A2);
	return 0;
}
int LDrones(lua_State* L) {
	const Abilities* r = Self(L);
	const auto s = r->state.stations.find(Int(L, A1));
	const auto c = r->state.carriers.find(Int(L, A1));
	if (s == r->state.stations.end() && c == r->state.carriers.end()) return 0;
	const std::vector<int32_t>& list = s != r->state.stations.end() ? s->second.drones : c->second.drones;
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, static_cast<float>(list[i]));
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int LStation(lua_State* L) {
	const Abilities* r = Self(L);
	const auto s = r->state.stations.find(Int(L, A1));
	if (s == r->state.stations.end()) return 0;
	lua_pushnumber(L, static_cast<float>(s->second.want));
	if (s->second.job) lua_pushnumber(L, *s->second.job);
	else lua_pushnil(L);
	return 2;   // DESIGN: the values pushed
}
int LPad(lua_State* L) {   // (u): a teleport pad's charge, how many of its lights are on and the disc's radius; none: no pad
	const Abilities* r = Self(L);
	const auto it = r->state.pads.find(Int(L, A1));
	const auto lit = r->padLights.find(Int(L, A1));
	if (it == r->state.pads.end()) return 0;
	lua_pushnumber(L, it->second.task ? it->second.task->progress : 0.0f);
	lua_pushnumber(L, static_cast<float>(lit != r->padLights.end() ? lit->second : 0));
	lua_pushnumber(L, it->second.radius);
	return 3;   // DESIGN: the values pushed
}
int LFixed(lua_State* L) {   // (team, seconds | nil): a development build's build time
	Abilities* r = Self(L);
	if (lua_isnumber(L, A2)) r->fixed[Int(L, A1)] = lua_tofloat(L, A2);
	else r->fixed.erase(Int(L, A1));
	return 0;
}
int LNow(lua_State* L) {
	Abilities* r = Self(L);
	r->Now(Int(L, A1), Int(L, A2), lua_toboolean(L, A3));
	r->Flush();
	return 0;
}
int LUpgraded(lua_State* L) {
	const Abilities* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	if (it == r->state.units.end()) return 0;
	lua_pushnumber(L, Economy::Rate(Doors::Now(), it->first, it->second.rate));
	if (!it->second.task) return 1;
	lua_pushnumber(L, static_cast<float>(it->second.task->kind));
	lua_pushnumber(L, it->second.task->progress);
	lua_pushnumber(L, static_cast<float>(it->second.task->name));
	lua_pushnumber(L, it->second.task->work);
	return 5;   // DESIGN: the values pushed
}
int LSlot(lua_State* L) {
	const Abilities* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	const int k = Int(L, A2);
	if (it == r->state.units.end() || k < 1 || k > AB::SLOTS) return 0;
	lua_pushnumber(L, static_cast<float>(it->second.slots[static_cast<size_t>(k) - 1]));
	return 1;
}
int LNames(lua_State* L) {   // the upgrades' names, in their places
	const Abilities* r = Self(L);
	lua_createtable(L, static_cast<int>(r->state.names.size()), 0);
	for (size_t i = 0; i < r->state.names.size(); ++i) {
		lua_pushstring(L, r->state.names[i].c_str());
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}
int LInstalled(lua_State* L) {
	const Abilities* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	lua_pushboolean(L, it != r->state.units.end() && it->second.installed.count(Int(L, A2)) > 0);
	return 1;
}

} // namespace

void Abilities::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"SetUpgrades", LSetUpgrades}, {"SetRebuild", LSetRebuild}, {"Carrier", LCarrier}, {"SetRate", LSetRate},
		{"Drones", LDrones}, {"Station", LStation}, {"Fixed", LFixed}, {"Pad", LPad}, {"Now", LNow}, {"Upgraded", LUpgraded}, {"Slot", LSlot},
		{"Installed", LInstalled}, {"Names", LNames}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
