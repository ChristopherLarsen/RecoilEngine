/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the rule's own table, Spring.KT1.FxEvents: what the Lua gadgets report in check mode. Every call is for
// synced Lua and does nothing unless the system runs in check mode.
//
//   Sent(message, ...)            a message the gadget sent with SendToUnsynced, with the same name and arguments
//   Input(what, ...)              what only the Lua knows, given to the shadow system before the Lua acts on it:
//       "fx_depth_intercept", x, y, z [, fromX, fromY, fromZ]      "fxev_tele", kind (1 .. 3), unitID, x0, z0, x1, z1, value
//       "fxev_crash", unitID      "fxev_rem", unitID, x, y, z      "fxev_sac", engineerID, siteID, x, y, z, before, after
//       "placed", featureID                                        "push", featureID, vx, vz, up, spin (per Lua frame)
//   Impulse(featureID, vx, up, vz)   a push the Lua gave a wreck      ImpulseGone(featureID)      ImpulseClear()

#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"

#include <array>
#include <string_view>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1::Fx {
namespace {

using Core::Fx::FxEnv;

constexpr int MOST_ARGS = 8;   // DESIGN: the numbers a report holds
using Args = std::array<float, MOST_ARGS>;

System* Self(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Shadow() : nullptr; }

// the numbers from stack index 2 on; a script tree's name as its number, a missing value as 0
int Read(lua_State* L, Args& a) {
	a = {};
	int n = 0;
	for (int i = 1 + 1; i <= lua_gettop(L) && n < MOST_ARGS; ++i, ++n) {
		if (lua_type(L, i) == LUA_TSTRING)
			a[n] = static_cast<float>(Core::Fx::ParseScriptTree(lua_tostring(L, i)));
		else if (lua_isnumber(L, i))
			a[n] = lua_tofloat(L, i);
	}
	return n;
}

int LSent(lua_State* L) {
	System* s = Self(L);
	if (s == nullptr) return 0;
	const char* message = luaL_checkstring(L, 1);
	Args a;
	const int n = Read(L, a);
	s->check.Lua(message, std::span<const float>(a.data(), static_cast<size_t>(n)));
	return 0;
}

int32_t I(float v) { return static_cast<int32_t>(v); }

// x, y, z [, fromX, fromY, fromZ] from stack index 2: the shooter is known when fromX is a number
void Intercept(lua_State* L, System& s, const Args& a) {
	enum { X, Y, Z, FX, FY, FZ };
	constexpr int FIRST = 2;   // DESIGN: the stack index of x
	const Core::Fx::Vec3 at = {a[X], a[Y], a[Z]};
	const bool known = lua_isnumber(L, FIRST + FX);
	const Core::Fx::Vec3 from = {a[FX], lua_isnumber(L, FIRST + FY) ? a[FY] : at.y,
		lua_isnumber(L, FIRST + FZ) ? a[FZ] : at.z};
	s.Run([&](const FxEnv& env) { Core::Fx::Intercept(env, at, known ? &from : nullptr); });
}

void Teleport(System& s, const Args& a) {
	enum { KIND, UNIT, X0, Z0, X1, Z1, VALUE };
	Core::Fx::Teleport e;
	e.kind = static_cast<Core::Fx::TeleportKind>(I(a[KIND]));
	e.unit = I(a[UNIT]);
	e.from = {a[X0], 0.0f, a[Z0]};
	e.to = {a[X1], 0.0f, a[Z1]};
	e.value = a[VALUE];
	s.Run([&](const FxEnv& env) { Core::Fx::RelayTeleport(env, e); });
}

void Sacrifice(System& s, const Args& a) {
	enum { ENGINEER, SITE, X, Y, Z, BEFORE, AFTER };
	Core::Fx::Sacrifice e;
	e.engineer = I(a[ENGINEER]);
	e.site = I(a[SITE]);
	e.pos = {a[X], a[Y], a[Z]};
	e.before = a[BEFORE];
	e.after = a[AFTER];
	s.Run([&](const FxEnv& env) { Core::Fx::RelaySacrifice(env, e); });
}

void Push(System& s, const Args& a) {
	enum { FEATURE, VX, VZ, UP, SPIN };
	const int32_t sps = Core::Rate::StepsPerSecond();
	const auto per = [&](int i) { return Core::Fx::StepOfLuaFrame(a[i], sps); };
	Core::Fx::PushWreck(s.state.wrecks, s.config.wreck, I(a[FEATURE]), per(VX), per(VZ), per(UP), per(SPIN));
}

void Remnant(System& s, const Args& a) {
	enum { UNIT, X, Y, Z };
	s.Run([&](const FxEnv& env) { Core::Fx::RelayRemnant(env, I(a[UNIT]), {a[X], a[Y], a[Z]}); });
}

int LInput(lua_State* L) {
	System* s = Self(L);
	if (s == nullptr) return 0;
	const std::string_view what = luaL_checkstring(L, 1);
	Args a;
	Read(L, a);
	if (what == "fx_depth_intercept") {
		Intercept(L, *s, a);
	} else if (what == "fxev_tele") {
		Teleport(*s, a);
	} else if (what == "fxev_crash") {
		s->Run([&](const FxEnv& env) { Core::Fx::RelayCrash(env, I(a[0])); });
	} else if (what == "fxev_rem") {
		Remnant(*s, a);
	} else if (what == "fxev_sac") {
		Sacrifice(*s, a);
	} else if (what == "placed") {
		Core::Fx::PlaceWreck(s->state.wrecks, s->config.wreck, I(a[0]), s->world);
	} else if (what == "push") {
		Push(*s, a);
	}
	return 0;
}

int LImpulse(lua_State* L) {
	enum { FEATURE = 1, VX, UP, VZ };
	System* s = Self(L);
	if (s == nullptr) return 0;
	const int32_t sps = Core::Rate::StepsPerSecond();
	const auto per = [&](int i) { return Core::Fx::StepOfLuaFrame(luaL_checkfloat(L, i), sps); };
	s->check.LuaImpulse(luaL_checkint(L, FEATURE), per(VX), per(UP), per(VZ));
	return 0;
}

int LImpulseGone(lua_State* L) {
	System* s = Self(L);
	if (s != nullptr) s->check.LuaImpulseGone(luaL_checkint(L, 1));
	return 0;
}

int LImpulseClear(lua_State* L) {
	System* s = Self(L);
	if (s != nullptr) s->check.LuaImpulseClear();
	return 0;
}

} // namespace

void PushCheckTable(lua_State* L) {
	LuaPushRawNamedCFunc(L, "Sent", LSent);
	LuaPushRawNamedCFunc(L, "Input", LInput);
	LuaPushRawNamedCFunc(L, "Impulse", LImpulse);
	LuaPushRawNamedCFunc(L, "ImpulseGone", LImpulseGone);
	LuaPushRawNamedCFunc(L, "ImpulseClear", LImpulseClear);
}

} // namespace KT1::Fx
