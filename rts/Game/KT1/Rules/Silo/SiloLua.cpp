/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Silo: Spring.KT1.Silo, synced callers only (spc_silo.lua).
//   Values(t)  Defs(t)  t[defID] = { ... }    Created(u, def) -> a silo?   Destroyed(u)   Publish(u)
//   Allow(u, def, cmd, params, shift) -> answer, done, x, y, z, ping, team   (SiloRule.h: 0 yes to 6)
//   Fallback(u, cmd, params, tag) -> remove, refuse, done, x, y, z, ping, team     Launch(u, x, y, z) -> false | true, ping, team
//   Frame(f) -> redirected { unit, missile, x, z, fromX, fromZ, toX, toZ, ... } | nil, ended { kind, dead, owner, ... } | nil, whether any flies
//   Get(u) -> store, prog, auto, def    Set(u, "store" | "prog" | "auto", v)    Missiles() -> ids    Interceptors() -> ids
//   Missile(id, field)  Icpt(id, field) -> a number or boolean (field names of spc_silo.lua's records)   Shot(id) -> x, z, sx, sz, by, ally

#include <string>
#include <vector>

#include "Game/KT1/Rules/Silo/SiloRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace SI = Core::Silo;

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5 };

Silo* Self(lua_State* L) {
	Silo* r = CLuaHandle::GetHandleSynced(L) ? Silo::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Silo is off or not asked by synced code");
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
float Num(lua_State* L, const char* key, float otherwise = 0) { return Get(L, key).value_or(otherwise); }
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
void PushList(lua_State* L, const std::vector<float>& list) {
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, list[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
}
int PushIds(lua_State* L, const std::vector<int32_t>& ids) {
	PushList(L, std::vector<float>(ids.begin(), ids.end()));
	return 1;
}

int LValues(lua_State* L) {
	Silo* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	lua_settop(L, A1);
	SI::Values& v = r->state.values;
	v = {Num(L, "tactical_delay"), Num(L, "strategic_delay"), Num(L, "tactical_speed"), Num(L, "strategic_speed"), Num(L, "time_factor"),
		Num(L, "spread"), Num(L, "margin"), Num(L, "interceptable_after"), Num(L, "hit_radius"), Num(L, "accel"), Num(L, "speed_max"),
		Num(L, "turn_rate"), Num(L, "queued_delay")};
	return 0;
}

SI::Zone ReadZone(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	SI::Zone z;
	if (lua_istable(L, -1)) z = {Get(L, "r"), Get(L, "d"), static_cast<int32_t>(Num(L, "steps", 1)), Num(L, "spread")};
	lua_pop(L, 1);
	return z;
}

SI::Def ReadDef(lua_State* L) {
	SI::Def d;
	d.silo = Flag(L, "silo");
	d.kind = static_cast<int32_t>(Num(L, "kind_code"));
	d.max = Num(L, "max"); d.start = Num(L, "start");
	d.manual = Flag(L, "manual"); d.mobile = Flag(L, "mobile"); d.friendly = Flag(L, "friendly");
	d.rmin = Num(L, "rmin"); d.rmax = Num(L, "rmax"); d.damage = Num(L, "damage"); d.radius = Num(L, "radius");
	d.work = Num(L, "work"); d.mass = Num(L, "mass"); d.energy = Num(L, "energy"); d.rate = Num(L, "rate");
	d.firePeriod = Num(L, "firePeriod");
	d.inner = ReadZone(L, "inner");
	d.outer = ReadZone(L, "outer");
	d.buildTime = Get(L, "buildTime");
	d.charge = Get(L, "charge");
	lua_getfield(L, -1, "icpt");
	if (lua_istable(L, -1)) d.icpt = {Get(L, "accel"), Get(L, "speed"), Get(L, "turn"), Flag(L, "lead")};
	lua_pop(L, 1);
	d.redirectRange = Get(L, "redirect_range");
	d.redirectPeriod = Num(L, "redirect_period"); d.redirectOffset = Num(L, "redirect_offset");
	d.redirectTactical = Flag(L, "redirect_tactical"); d.redirectStrategic = Flag(L, "redirect_strategic");
	d.abmRange = Get(L, "abm_range");
	d.abmPeriod = static_cast<int32_t>(Num(L, "abm_period", 1)); d.abmSpeed = Num(L, "abm_speed");
	return d;
}

int LDefs(lua_State* L) {
	Silo* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	const int n = unitDefHandler->NumUnitDefs();
	r->state.defs.assign(static_cast<size_t>(n) + 1, {});
	for (int id = 1; id <= n; ++id) {
		lua_rawgeti(L, A1, id);
		if (lua_istable(L, -1)) r->state.defs[static_cast<size_t>(id)] = ReadDef(L);
		lua_pop(L, 1);
	}
	r->DefsRead();
	return 0;
}

int LCreated(lua_State* L) { lua_pushboolean(L, Self(L)->Created(Int(L, A1), Int(L, A2))); return 1; }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LPublish(lua_State* L) { Self(L)->Publish(Int(L, A1)); return 0; }

int PushLaunched(lua_State* L, const Silo::Launched& o) {
	lua_pushboolean(L, o.done);
	lua_pushnumber(L, o.x);
	lua_pushnumber(L, o.y);
	lua_pushnumber(L, o.z);
	lua_pushboolean(L, o.ping);
	lua_pushnumber(L, static_cast<float>(o.team));
	return 6;   // DESIGN: the values pushed
}
int LAllow(lua_State* L) {
	Silo* r = Self(L);
	Silo::Launched o;
	const int32_t answer = r->Allow(Int(L, A1), Int(L, A2), Int(L, A3), Numbers(L, A4), lua_toboolean(L, A5), o);
	lua_pushnumber(L, static_cast<float>(answer));
	return 1 + PushLaunched(L, o);
}
int LFallback(lua_State* L) {
	Silo* r = Self(L);
	Silo::Launched o;
	bool remove = false;
	int32_t refuse = 0;
	r->Fallback(Int(L, A1), Int(L, A2), Numbers(L, A3), Int(L, A4), remove, refuse, o);
	lua_pushboolean(L, remove);
	lua_pushnumber(L, static_cast<float>(refuse));
	return 2 + PushLaunched(L, o);   // DESIGN: the values pushed
}
int LLaunch(lua_State* L) {
	Silo* r = Self(L);
	Silo::Launched o;
	lua_pushboolean(L, r->Launch(Int(L, A1), luaL_checkfloat(L, A2), luaL_checkfloat(L, A3), luaL_checkfloat(L, A4), luaL_optint(L, A5, -1), o));   // DESIGN: -1 no target unit
	lua_pushboolean(L, o.ping);
	lua_pushnumber(L, static_cast<float>(o.team));
	return 3;   // DESIGN: the values pushed
}

int LFrame(lua_State* L) {
	Silo* r = Self(L);
	ScopedTimer t(hashString("KT1::Silo"));
	r->Frame(Int(L, A1));
	std::vector<float> red, end;
	for (const Silo::Redirected& x : r->redirected)
		red.insert(red.end(), {static_cast<float>(x.unit), static_cast<float>(x.missile), x.x, x.z, x.fromX, x.fromZ, x.toX, x.toZ});
	for (const Silo::Ended& x : r->ended)
		end.insert(end.end(), {static_cast<float>(x.kind), static_cast<float>(x.dead), static_cast<float>(x.owner)});
	if (red.empty()) lua_pushnil(L);
	else PushList(L, red);
	if (end.empty()) lua_pushnil(L);
	else PushList(L, end);
	lua_pushboolean(L, !r->state.all.empty() || !r->state.allIcpt.empty());
	return 3;   // DESIGN: the values pushed
}

int LGet(lua_State* L) {
	const Silo* r = Self(L);
	const auto it = r->state.silos.find(Int(L, A1));
	if (it == r->state.silos.end()) return 0;
	lua_pushnumber(L, it->second.store);
	lua_pushnumber(L, it->second.prog);
	lua_pushboolean(L, it->second.automatic);
	lua_pushnumber(L, static_cast<float>(it->second.def));
	return 4;   // DESIGN: the values pushed
}
int LSet(lua_State* L) {
	Silo* r = Self(L);
	const auto it = r->state.silos.find(Int(L, A1));
	const std::string key = luaL_checkstring(L, A2);
	if (it == r->state.silos.end()) return 0;
	if (key == "store") it->second.store = luaL_checkfloat(L, A3);
	else if (key == "prog") it->second.prog = luaL_checkfloat(L, A3);
	else if (key == "auto") it->second.automatic = lua_toboolean(L, A3);
	else if (key == "readyAt") it->second.readyAt = luaL_checkint(L, A3);
	return 0;
}
int LMissiles(lua_State* L) { return PushIds(L, Self(L)->state.missiles); }
int LInterceptors(lua_State* L) { return PushIds(L, Self(L)->state.interceptors); }

int Push(lua_State* L, float v) { lua_pushnumber(L, v); return 1; }
int Push(lua_State* L, int32_t v) { lua_pushnumber(L, static_cast<float>(v)); return 1; }

int LMissile(lua_State* L) {
	const Silo* r = Self(L);
	const auto it = r->state.all.find(Int(L, A1));
	if (it == r->state.all.end()) return 0;
	const SI::Missile& m = it->second;
	const std::string k = luaL_checkstring(L, A2);
	if (k == "kind") return Push(L, m.kind);
	if (k == "dead") return m.dead != 0 ? Push(L, m.dead) : 0;
	if (k == "owner") return Push(L, m.owner);
	if (k == "team") return Push(L, m.team);
	if (k == "ally") return Push(L, m.ally);
	if (k == "def") return Push(L, m.def);
	if (k == "x") return Push(L, m.x);
	if (k == "y") return Push(L, m.y);
	if (k == "z") return Push(L, m.z);
	if (k == "sx") return Push(L, m.sx);
	if (k == "sz") return Push(L, m.sz);
	if (k == "dist") return Push(L, m.dist);
	if (k == "gx") return m.hasG ? Push(L, m.gx) : 0;
	if (k == "gz") return m.hasG ? Push(L, m.gz) : 0;
	if (k == "orderFrame") return Push(L, m.orderFrame);
	if (k == "launchFrame") return Push(L, m.launchFrame);
	if (k == "hitFrame") return Push(L, m.hitFrame);
	if (k == "deadFrame") return m.dead != 0 ? Push(L, m.deadFrame) : 0;
	if (k == "target") return m.target >= 0 ? Push(L, m.target) : 0;
	if (k == "icptX") return m.icptFrame != 0 ? Push(L, m.icptX) : 0;
	if (k == "icptZ") return m.icptFrame != 0 ? Push(L, m.icptZ) : 0;
	if (k == "icpt") return m.icpt != 0 ? Push(L, m.icpt) : 0;
	if (k == "redirected" && m.redirected) { lua_pushboolean(L, true); return 1; }
	return 0;
}
int LShot(lua_State* L) {
	const Silo* r = Self(L);
	const auto it = r->state.all.find(Int(L, A1));
	if (it == r->state.all.end() || !it->second.shot) return 0;
	const SI::Shot& s = *it->second.shot;
	for (const float v : {s.x, s.z, s.sx, s.sz, static_cast<float>(s.by), static_cast<float>(s.ally)}) lua_pushnumber(L, v);
	return 6;   // DESIGN: the values pushed
}
int LIcpt(lua_State* L) {
	const Silo* r = Self(L);
	const auto it = r->state.allIcpt.find(Int(L, A1));
	if (it == r->state.allIcpt.end()) return 0;
	const SI::Icpt& i = it->second;
	const std::string k = luaL_checkstring(L, A2);
	if (k == "by") return Push(L, i.by);
	if (k == "team") return Push(L, i.team);
	if (k == "ally") return Push(L, i.ally);
	if (k == "target") return Push(L, i.target);
	if (k == "launchFrame") return Push(L, i.launchFrame);
	if (k == "lastFrame") return Push(L, i.lastFrame);
	if (k == "result") return i.result != 0 ? Push(L, i.result) : 0;
	if (k == "x") return Push(L, i.x);
	if (k == "z") return Push(L, i.z);
	if (k == "sx") return Push(L, i.sx);
	if (k == "sz") return Push(L, i.sz);
	if (k == "hx") return Push(L, i.hx);
	if (k == "hz") return Push(L, i.hz);
	if (k == "speed") return Push(L, i.speed);
	return 0;
}

} // namespace

void Silo::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Defs", LDefs}, {"Created", LCreated}, {"Destroyed", LDestroyed},
		{"Publish", LPublish}, {"Allow", LAllow}, {"Fallback", LFallback}, {"Launch", LLaunch}, {"Frame", LFrame}, {"Get", LGet},
		{"Set", LSet}, {"Missiles", LMissiles}, {"Interceptors", LInterceptors}, {"Missile", LMissile}, {"Shot", LShot}, {"Icpt", LIcpt}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
