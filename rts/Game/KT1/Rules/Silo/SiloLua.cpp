/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Silo: Spring.KT1.Silo, synced callers only (the AI, development and tests).
//   Values(t): a test's      Launch(u, x, y, z[, target]) -> launched
//   Redirected() -> { unit, missile, x, z, fromX, fromZ, toX, toZ, ... }, Ended() -> { kind, dead, owner, ... }: of this step
//   Get(u) -> store, prog, auto, def    Set(u, "store" | "prog" | "auto", v)    Missiles() -> ids    Interceptors() -> ids
//   PickRedirect(x, z, offset) -> x, z, angle (the redirect draw, SPC-011-G)
//   Missile(id, field)  Icpt(id, field) -> a number or boolean (field names of spc_silo.lua's records)   Shot(id) -> x, z, sx, sz, by, ally

#include <string>
#include <vector>

#include "Game/KT1/Rules/Silo/SiloRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/SpringMath.h"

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
		Num(L, "turn_rate"), Num(L, "queued_delay"), Num(L, "strategic_lift")};
	return 0;
}

int LLaunch(lua_State* L) {
	Silo* r = Self(L);
	Silo::Launched o;
	lua_pushboolean(L, r->Launch(Int(L, A1), luaL_checkfloat(L, A2), luaL_checkfloat(L, A3), luaL_checkfloat(L, A4), luaL_optint(L, A5, -1), o));   // DESIGN: -1 no target unit
	Silo::Ping(o);
	return 1;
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
	else if (key == "auto") {
		it->second.automatic = lua_isnumber(L, A3) ? luaL_checkfloat(L, A3) != 0 : lua_toboolean(L, A3);
		r->ShowSwitch(it->first);
		return 0;
	} else {
		if (key == "readyAt") it->second.readyAt = luaL_checkint(L, A3);
		return 0;
	}
	// Paused and full stores skip the periodic build update.
	r->Publish(it->first);
	return 0;
}
int LRedirected(lua_State* L) {   // of this step
	std::vector<float> red;
	for (const Silo::Redirected& x : Self(L)->redirected)
		red.insert(red.end(), {static_cast<float>(x.unit), static_cast<float>(x.missile), x.x, x.z, x.fromX, x.fromZ, x.toX, x.toZ});
	PushList(L, red);
	return 1;
}
int LEnded(lua_State* L) {        // of this step
	std::vector<float> end;
	for (const Silo::Ended& x : Self(L)->ended)
		end.insert(end.end(), {static_cast<float>(x.kind), static_cast<float>(x.dead), static_cast<float>(x.owner)});
	PushList(L, end);
	return 1;
}
int LPickRedirect(lua_State* L) {   // (x, z, offset) -> x, z, angle: the redirect draw (SPC-011-G); advances the synced generator
	Silo* r = Self(L);
	const float x = luaL_checkfloat(L, A1), z = luaL_checkfloat(L, A2), off = luaL_checkfloat(L, A3);
	const float a = r->RedirectAngle();
	lua_pushnumber(L, x + off * math::cos(a));
	lua_pushnumber(L, z + off * math::sin(a));
	lua_pushnumber(L, a);
	return 3;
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
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Launch", LLaunch}, {"Redirected", LRedirected}, {"Ended", LEnded}, {"Get", LGet},
		{"Set", LSet}, {"Missiles", LMissiles}, {"Interceptors", LInterceptors}, {"Missile", LMissile}, {"Shot", LShot}, {"Icpt", LIcpt}, {"PickRedirect", LPickRedirect}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
