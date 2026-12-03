/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: Spring.KT1.Abilities, synced callers only (spc_abilities.lua, unit_cmd_upgrades.lua).
//   Defs(t)  t[defID] = { ... }   Values(t)   Sets({ names, sets })   Notes() -> { { kind, ... }, ... } | nil
//   Created(u, def)  Finished(u, def)  Given(u, team)  Destroyed(u)  HandOver(u)  HandOverEnd()  Frame(f)
//   Allow(u, def, cmd, params) -> 0 yes | 1 no | 2 refuse     Fallback(u, site) -> remove, made, before, after
//   SetUpgrades(u, n)  SetRebuild(u, on)  SetRate(u, rate)  Carrier(u) -> a carrier?, upgrades, toggle, spawned     Drones(u) -> list | nil     Station(u) -> want, job
//   UpgradeCreated(u, def, team)  UpgradeDestroyed(u)  UpgradesFrame(f, fixed)  AllowUpgrade(u, cmd) -> as Allow
//   Now(u, name's place, remove)  Upgraded(u) -> rate, task kind, progress, name, work | nil     Slot(u, 1 to 3) -> a name's place | 0    Installed(u, place)

#include <string>
#include <vector>

#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace {

enum Arg { A1 = 1, A2, A3, A4 };

Abilities* Self(lua_State* L) {
	Abilities* r = CLuaHandle::GetHandleSynced(L) ? Abilities::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Abilities is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
std::optional<float> Get(lua_State* L, const char* key) {   // of the table on top
	lua_getfield(L, -1, key);
	std::optional<float> v;
	if (lua_isnumber(L, -1)) v = lua_tofloat(L, -1);
	lua_pop(L, 1);
	return v;
}
float Num(lua_State* L, const char* key, float otherwise = 0) { return Get(L, key).value_or(otherwise); }
int32_t Whole(lua_State* L, const char* key, int32_t otherwise = 0) { return static_cast<int32_t>(Num(L, key, static_cast<float>(otherwise))); }
bool Flag(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	const bool v = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return v;
}
std::optional<AB::Kind> ReadKind(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	std::optional<AB::Kind> out;
	if (lua_istable(L, -1)) out = AB::Kind{Num(L, "work"), Num(L, "mass"), Num(L, "energy")};
	lua_pop(L, 1);
	return out;
}
template<class F> void Each(lua_State* L, int index, F body) {   // the list's items, each on top in turn
	const int n = static_cast<int>(lua_objlen(L, index));
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, index, i);
		body(i);
		lua_pop(L, 1);
	}
}

int LDefs(lua_State* L) {
	Abilities* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	const int n = unitDefHandler->NumUnitDefs();
	r->state.defs.assign(static_cast<size_t>(n) + 1, {});
	for (int id = 1; id <= n; ++id) {
		lua_rawgeti(L, A1, id);
		if (lua_istable(L, -1)) {
			AB::Def& d = r->state.defs[static_cast<size_t>(id)];
			d.shareM = Get(L, "share_m"); d.shareE = Get(L, "share_e");
			d.reach = Get(L, "reach"); d.exact = Flag(L, "exact");
			d.kind = ReadKind(L, "kind");
			d.drones = Whole(L, "drones");
			d.carrier = Flag(L, "carrier"); d.toggle = Flag(L, "toggle");
			d.removeUpgrade = Flag(L, "remove_upgrade"); d.fixedTime = Flag(L, "fixed_time");
			d.count = Whole(L, "count", -1); d.unit = Whole(L, "unit");   // DESIGN: -1 no count
			d.fixed = Num(L, "fixed"); d.retask = Num(L, "retask");
			d.upgrades = Whole(L, "upgrades");
		}
		lua_pop(L, 1);
	}
	return 0;
}

int LValues(lua_State* L) {
	Abilities* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	lua_settop(L, A1);
	AB::Values v;
	v.regen = Num(L, "regen"); v.gunDamage = Num(L, "gun_damage"); v.gunRange = Num(L, "gun_range"); v.shotRange = Num(L, "shot_range");
	v.buildRate = Num(L, "build_rate");
	v.removeWork = Num(L, "remove_work"); v.removeMass = Num(L, "remove_mass"); v.removeEnergy = Num(L, "remove_energy");
	v.flat = Num(L, "flat"); v.kE = Num(L, "k_e"); v.exponent = Num(L, "exponent"); v.capE = Num(L, "cap_e");
	v.delay = Num(L, "delay"); v.kT = Num(L, "k_t"); v.capT = Num(L, "cap_t");
	v.arrivalRadius = Num(L, "arrival_radius"); v.arrivalDamage = Num(L, "arrival_damage");
	constexpr const char* ROLE_KEYS[] = {"ENG2", "ENG3", "REPAIR", "GUN", "RES", "TELE", "DRONE1", "DRONE2"};
	for (size_t i = 0; i < v.roles.size(); ++i) v.roles[i] = Whole(L, ROLE_KEYS[i]);
	v.drone = ReadKind(L, "drone");
	r->state.values = v;
	r->state.droneDef = Whole(L, "drone_def");
	return 0;
}

AB::Upgrade ReadUpgrade(lua_State* L) {
	AB::Upgrade u;
	u.name = Whole(L, "name"); u.slot = Whole(L, "slot"); u.drone = Flag(L, "drone");
	u.work = Num(L, "work"); u.mass = Num(L, "mass"); u.energy = Num(L, "energy");
	u.healthAdd = Num(L, "health_add"); u.regenAdd = Num(L, "regen_add"); u.damageAdd = Num(L, "damage_add");
	u.massAdd = Num(L, "mass_add"); u.energyAdd = Num(L, "energy_add");
	u.rate = Get(L, "rate"); u.rangeUp = Get(L, "range_up");
	u.requires_ = Whole(L, "requires");
	lua_getfield(L, -1, "removes");
	if (lua_istable(L, -1)) Each(L, lua_gettop(L), [&](int) { u.removes.push_back(lua_toint(L, -1)); });
	lua_pop(L, 1);
	return u;
}

int LSets(lua_State* L) {   // ({ names = { text }, sets = { { upgrade, ... }, ... } }): the first set is the command unit's
	Abilities* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	lua_settop(L, A1);
	r->state.names.clear();
	r->state.sets.clear();
	lua_getfield(L, A1, "names");
	Each(L, lua_gettop(L), [&](int) { r->state.names.emplace_back(lua_tostring(L, -1)); });
	lua_getfield(L, A1, "sets");
	Each(L, lua_gettop(L), [&](int) {
		r->state.sets.emplace_back();
		Each(L, lua_gettop(L), [&](int) {
			const AB::Upgrade u = ReadUpgrade(L);
			r->state.sets.back()[u.name] = u;
		});
	});
	return 0;
}

std::vector<float> Numbers(lua_State* L, int t) {
	std::vector<float> out;
	if (lua_istable(L, t)) Each(L, t, [&](int) { out.push_back(lua_tofloat(L, -1)); });
	return out;
}

int LNotes(lua_State* L) { return Doors::PushNotes(L, Self(L)->notes); }
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1), Int(L, A2)); return 0; }
int LFinished(lua_State* L) { Self(L)->Finished(Int(L, A1), Int(L, A2)); return 0; }
int LGiven(lua_State* L) { Self(L)->Given(Int(L, A1), Int(L, A2)); return 0; }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LHandOver(lua_State* L) { Self(L)->HandOver(Int(L, A1)); return 0; }
int LHandOverEnd(lua_State* L) { Self(L)->state.handing.reset(); return 0; }
int LFrame(lua_State* L) {
	Abilities* r = Self(L);
	ScopedTimer t(hashString("KT1::Abilities"));
	r->Frame(Int(L, A1));
	return 0;
}
int LAllow(lua_State* L) {
	lua_pushnumber(L, static_cast<float>(Self(L)->Allow(Int(L, A1), Int(L, A2), Int(L, A3), Numbers(L, A4))));
	return 1;
}
int LFallback(lua_State* L) {
	bool remove = true;
	float before = 0, after = 0;
	const bool made = Self(L)->Fallback(Int(L, A1), luaL_optfloat(L, A2, -1.0f), remove, before, after);   // DESIGN: -1 no target
	lua_pushboolean(L, remove);
	lua_pushboolean(L, made);
	lua_pushnumber(L, before);
	lua_pushnumber(L, after);
	return 4;   // DESIGN: the values pushed
}
int LSetUpgrades(lua_State* L) { Self(L)->SetUpgrades(Int(L, A1), Int(L, A2)); return 0; }
int LSetRebuild(lua_State* L) { Self(L)->SetRebuild(Int(L, A1), lua_toboolean(L, A2)); return 0; }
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
int LUpgradeCreated(lua_State* L) { Self(L)->UpgradeCreated(Int(L, A1), Int(L, A2), Int(L, A3)); return 0; }
int LUpgradeDestroyed(lua_State* L) { Self(L)->UpgradeDestroyed(Int(L, A1)); return 0; }
int LUpgradesFrame(lua_State* L) {
	Abilities* r = Self(L);
	ScopedTimer t(hashString("KT1::Abilities"));
	std::map<int32_t, float> fixed;
	if (lua_istable(L, A2))
		for (lua_pushnil(L); lua_next(L, A2) != 0; lua_pop(L, 1))
			if (lua_isnumber(L, -2) && lua_isnumber(L, -1)) fixed[lua_toint(L, -2)] = lua_tofloat(L, -1);
	r->UpgradesFrame(Int(L, A1), fixed);
	return 0;
}
int LAllowUpgrade(lua_State* L) { lua_pushnumber(L, static_cast<float>(Self(L)->AllowUpgrade(Int(L, A1), Int(L, A2)))); return 1; }
int LNow(lua_State* L) { Self(L)->Now(Int(L, A1), Int(L, A2), lua_toboolean(L, A3)); return 0; }
int LUpgraded(lua_State* L) {
	const Abilities* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	if (it == r->state.units.end()) return 0;
	lua_pushnumber(L, it->second.rate);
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
int LInstalled(lua_State* L) {
	const Abilities* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	lua_pushboolean(L, it != r->state.units.end() && it->second.installed.count(Int(L, A2)) > 0);
	return 1;
}

} // namespace

void Abilities::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Defs", LDefs}, {"Values", LValues}, {"Sets", LSets}, {"Notes", LNotes}, {"Created", LCreated},
		{"Finished", LFinished}, {"Given", LGiven}, {"Destroyed", LDestroyed}, {"HandOver", LHandOver}, {"HandOverEnd", LHandOverEnd},
		{"Frame", LFrame}, {"Allow", LAllow}, {"Fallback", LFallback}, {"SetUpgrades", LSetUpgrades}, {"SetRebuild", LSetRebuild},
		{"Carrier", LCarrier}, {"SetRate", LSetRate}, {"Drones", LDrones}, {"Station", LStation}, {"UpgradeCreated", LUpgradeCreated},
		{"UpgradeDestroyed", LUpgradeDestroyed}, {"UpgradesFrame", LUpgradesFrame}, {"AllowUpgrade", LAllowUpgrade}, {"Now", LNow},
		{"Upgraded", LUpgraded}, {"Slot", LSlot}, {"Installed", LInstalled}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
