/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: Spring.KT1.Fx.Silo(missiles, interceptors, redirects): the silo rules' own Lua records (spc_silo.lua)
// read into the relay's inputs. Each record carries a `key` number (a missile's; never reused); a redirect and an
// interceptor name their missile by its record (or by missileKey / targetKey).

#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"

#include <cstring>
#include <vector>

#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::Fx {
namespace {

// the table at the stack's top is the record read from
bool Has(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	const bool given = !lua_isnil(L, -1) && !(lua_isboolean(L, -1) && lua_toboolean(L, -1) == 0);
	lua_pop(L, 1);
	return given;
}

float Num(lua_State* L, const char* key, float otherwise) {
	lua_getfield(L, -1, key);
	const float v = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : otherwise;
	lua_pop(L, 1);
	return v;
}

int32_t Int(lua_State* L, const char* key, int32_t otherwise) {
	lua_getfield(L, -1, key);
	const int32_t v = lua_isnumber(L, -1) ? static_cast<int32_t>(lua_toint(L, -1)) : otherwise;
	lua_pop(L, 1);
	return v;
}

// runs fn with the sub table `key` on top; false: it is none
template<class F> bool Sub(lua_State* L, const char* key, F&& fn) {
	lua_getfield(L, -1, key);
	const bool table = lua_istable(L, -1);
	if (table) fn();
	lua_pop(L, 1);
	return table;
}

// nil: flying; "hit"; "shot down"; anything else: ended
Core::Fx::MissileEnd End(lua_State* L, const char* key) {
	lua_getfield(L, -1, key);
	Core::Fx::MissileEnd end = Core::Fx::MissileEnd::Flying;
	if (lua_toboolean(L, -1) != 0) {
		end = Core::Fx::MissileEnd::Ended;
		if (lua_type(L, -1) == LUA_TSTRING) {
			const char* s = lua_tostring(L, -1);
			if (std::strcmp(s, "hit") == 0) end = Core::Fx::MissileEnd::Hit;
			else if (std::strcmp(s, "shot down") == 0) end = Core::Fx::MissileEnd::ShotDown;
		}
	}
	lua_pop(L, 1);
	return end;
}

// fn() for every record of the array at `index`, in its order
template<class F> void EachRecord(lua_State* L, int index, F&& fn) {
	if (!lua_istable(L, index)) return;
	for (int i = 1;; ++i) {
		lua_rawgeti(L, index, i);
		const bool table = lua_istable(L, -1);
		if (table) fn();
		lua_pop(L, 1);
		if (!table) return;
	}
}

// the interception and the outer damage zone of a missile record
void ReadDefence(lua_State* L, Core::Fx::MissileIn& m) {
	Sub(L, "intercept", [&]() {
		m.interceptStep = Int(L, "frame", 0);
		const CUnit* by = unitHandler.GetUnit(Int(L, "by", -1));
		if (by == nullptr) return;
		m.defenceUnit = by->id;
		m.defenceX = by->pos.x;
		m.defenceZ = by->pos.z;
		m.defenceAlly = by->allyteam;
	});
	Sub(L, "spec", [&]() {
		Sub(L, "outer", [&]() {
			m.outerRadiusUnits = Num(L, "r", 0.0f);
			m.outerSteps = Int(L, "steps", 1);
			m.outerSpreadS = Num(L, "spread", 0.0f);
		});
	});
	Sub(L, "shot", [&]() {
		m.hasShot = 1;
		m.shotX = Num(L, "x", 0.0f);
		m.shotZ = Num(L, "z", 0.0f);
		m.shotFromX = Num(L, "sx", 0.0f);
		m.shotFromZ = Num(L, "sz", 0.0f);
	});
}

Core::Fx::MissileIn ReadMissile(lua_State* L) {
	Core::Fx::MissileIn m;
	m.key = Int(L, "key", 0);
	lua_getfield(L, -1, "kind");
	m.strategic = (lua_type(L, -1) == LUA_TSTRING && std::strcmp(lua_tostring(L, -1), "strategic") == 0) ? 1 : 0;
	lua_pop(L, 1);
	m.end = End(L, "dead");
	m.redirected = Has(L, "redirected") ? 1 : 0;
	m.team = Int(L, "team", 0);
	m.allyTeam = Int(L, "ally", 0);
	m.owner = Int(L, "owner", 0);
	m.sx = Num(L, "sx", 0.0f);
	m.sz = Num(L, "sz", 0.0f);
	m.x = Num(L, "x", 0.0f);
	m.z = Num(L, "z", 0.0f);
	m.hasPos = Has(L, "gx") ? 1 : 0;
	m.gx = Num(L, "gx", 0.0f);
	m.gz = Num(L, "gz", 0.0f);
	// the Lua sends 0 for a missing step of a strategic launch and reads the current one for a tactical flight
	const int32_t missing = (m.strategic != 0) ? 0 : gs->frameNum;
	m.orderStep = Int(L, "orderFrame", 0);
	m.launchStep = Int(L, "launchFrame", missing);
	m.hitStep = Int(L, "hitFrame", missing);
	m.endStep = Int(L, "deadFrame", 0);
	m.hasInterceptPos = (Has(L, "icptX") || Has(L, "icptZ")) ? 1 : 0;
	m.interceptX = Num(L, "icptX", m.x);
	m.interceptZ = Num(L, "icptZ", m.z);
	ReadDefence(L, m);
	return m;
}

// the key of the missile a record names: its record `table`, else the number `number`
int32_t MissileKey(lua_State* L, const char* table, const char* number) {
	int32_t key = Int(L, number, 0);
	Sub(L, table, [&]() { key = Int(L, "key", key); });
	return key;
}

Core::Fx::InterceptorIn ReadInterceptor(lua_State* L) {
	Core::Fx::InterceptorIn i;
	i.id = Int(L, "id", 0);
	i.targetKey = MissileKey(L, "target", "targetKey");
	i.allyTeam = Int(L, "ally", -1);
	i.sx = Num(L, "sx", 0.0f);
	i.sz = Num(L, "sz", 0.0f);
	i.x = Num(L, "x", 0.0f);
	i.z = Num(L, "z", 0.0f);
	i.launchStep = Int(L, "launchFrame", 0);
	i.lastStep = Int(L, "lastFrame", 0);
	i.end = End(L, "result");
	return i;
}

Core::Fx::RedirectIn ReadRedirect(lua_State* L) {
	Core::Fx::RedirectIn r;
	r.missileKey = MissileKey(L, "missile", "missileKey");
	r.redirectorUnit = Int(L, "unit", -1);
	r.x = Num(L, "x", 0.0f);
	r.z = Num(L, "z", 0.0f);
	r.fromX = Num(L, "fromX", 0.0f);
	r.fromZ = Num(L, "fromZ", 0.0f);
	r.toX = Num(L, "toX", 0.0f);
	r.toZ = Num(L, "toZ", 0.0f);
	return r;
}

} // namespace

int LuaSilo(lua_State* L) {
	enum { MISSILES = 1, INTERCEPTORS, REDIRECTS };
	if (!CLuaHandle::GetHandleSynced(L) || Live() == nullptr) return 0;
	std::vector<Core::Fx::MissileIn> missiles;
	std::vector<Core::Fx::InterceptorIn> interceptors;
	std::vector<Core::Fx::RedirectIn> redirects;
	EachRecord(L, MISSILES, [&]() { missiles.push_back(ReadMissile(L)); });
	EachRecord(L, INTERCEPTORS, [&]() { interceptors.push_back(ReadInterceptor(L)); });
	EachRecord(L, REDIRECTS, [&]() { redirects.push_back(ReadRedirect(L)); });
	ReportSilo(missiles, interceptors, redirects);
	return 0;
}

} // namespace KT1::Fx
