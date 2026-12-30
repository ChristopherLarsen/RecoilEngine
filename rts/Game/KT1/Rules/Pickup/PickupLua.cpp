/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Pickup: its values and its place (the pass "Transport pickup"), and Spring.KT1.Pickup, synced callers only (tests).
//   Values(creep share, strand steps, steps a second, creep steps)  Kinds({ def, reach, walk, def, ... })
//   Allow(u, team, cmd, params, shift, internal, ferry) -> allowed  Loading(t, c) -> runs  Loaded(c, t) -> of a load  Destroyed(u)  Frame(f)
//   Job(t) -> px, pz, gx, gz (nil: no goal yet), n | nil      Way(t, c) -> 0 | 1 walk | 2 stay | nil      Dropped(c) -> why | nil      Attached(c) -> hand-over distance | nil

#include <string>
#include <vector>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Rules/Common/Buttons.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Pickup/PickupRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

Pickup* Self(lua_State* L) {
	Pickup* r = CLuaHandle::GetHandleSynced(L) ? Pickup::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Pickup is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
std::vector<float> Numbers(lua_State* L, int t) {
	std::vector<float> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
	}
	return out;
}

int LValues(lua_State* L) {
	Core::Pickup::Values& v = Self(L)->state.values;
	v.creepShare = luaL_checkfloat(L, A1);
	v.strandSteps = luaL_checkfloat(L, A2);
	v.second = Int(L, A3);
	v.creepEvery = Int(L, A4);
	return 0;
}
int LKinds(lua_State* L) {
	Pickup* r = Self(L);
	const std::vector<float> v = Numbers(L, A1);
	r->state.kinds.clear();
	for (size_t i = 0; i + 2 < v.size(); i += 3) r->state.kinds[static_cast<int32_t>(v[i])] = {v[i + 1], v[i + 2]};   // DESIGN: threes
	return 0;
}
int LAllow(lua_State* L) {
	return Yes(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Int(L, A3), Numbers(L, A4), lua_toboolean(L, A5), lua_toboolean(L, A6), lua_toboolean(L, A6 + 1)));
}
int LLoading(lua_State* L) { return Yes(L, Self(L)->Loading(Int(L, A1), Int(L, A2))); }
int LLoaded(lua_State* L) { return Yes(L, Self(L)->Loaded(Int(L, A1), Int(L, A2))); }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LFrame(lua_State* L) {
	Pickup* r = Self(L);
	ScopedTimer t(hashString("KT1::Pickup"));
	r->Frame(Int(L, A1));
	return 0;
}
int LJob(lua_State* L) {
	const Pickup* r = Self(L);
	const auto it = r->state.jobs.find(Int(L, A1));
	if (it == r->state.jobs.end()) return 0;
	const Core::Pickup::Job& j = it->second;
	lua_pushnumber(L, j.px);
	lua_pushnumber(L, j.pz);
	if (j.hasGoal) lua_pushnumber(L, j.gx); else lua_pushnil(L);
	if (j.hasGoal) lua_pushnumber(L, j.gz); else lua_pushnil(L);
	lua_pushnumber(L, static_cast<float>(j.seq.size()));
	return 5;   // DESIGN: the values pushed
}
int LWay(lua_State* L) {
	Pickup* r = Self(L);
	const auto it = r->state.jobs.find(Int(L, A1));
	const Core::Pickup::Member* m = it != r->state.jobs.end() ? it->second.Of(Int(L, A2)) : nullptr;
	if (m == nullptr) return 0;
	lua_pushnumber(L, static_cast<float>(m->Travel()));
	return 1;
}
int LAttached(lua_State* L) {   // (c) -> the distance at c's hand-over step (elmos) | nil
	const Pickup* r = Self(L);
	const auto it = r->attachDist.find(Int(L, A1));
	if (it == r->attachDist.end()) return 0;
	lua_pushnumber(L, it->second);
	return 1;
}
int LDropped(lua_State* L) {
	const Pickup* r = Self(L);
	const auto it = r->state.dropped.find(Int(L, A1));
	if (it == r->state.dropped.end()) return 0;
	lua_pushstring(L, it->second.c_str());
	return 1;
}

} // namespace

void Pickup::LoadConfig(const LuaTable& t) {
	state.values.creepShare = t.GetFloat("creep_share", 0);
	state.values.strandSteps = t.GetFloat("strand_time", 0) * static_cast<float>(GAME_SPEED);
	state.values.second = GAME_SPEED;
	state.values.creepEvery = Core::Rate::Every(t.GetFloat("creep_every_s", 1));
	const LuaTable k = t.SubTable("kinds");
	for (int i = 1; i <= k.GetLength(); ++i) {
		const LuaTable one = k.SubTable(i);
		configKinds[one.GetString("code", "")] = {one.GetFloat("reach", 0), one.GetFloat("walk", 0), one.GetFloat("board", one.GetFloat("reach", 0))};
	}
}

void Pickup::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Transport pickup", 1, {"GameFrame", "AllowCommand", "CommandFallback", "UnitCreated", "UnitLoaded", "UnitDestroyed", "UnitGiven"}});
}

void Pickup::RunPass(const std::string&, int frame) {
	const ScopedTimer t(hashString("KT1::Pickup"));
	Frame(frame);
}

OrderAnswer Pickup::PassAllow(const std::string&, const OrderAsk& ask) {
	if (HoldAdded(ask.unit, ask.order, ask.params)) return OrderAnswer::No;
	const bool ferry = ask.Id() == CMD_LOAD_UNITS && Orders::HasFerry(Doors::Now(), ask.unit);
	return OrderSays(Allow(ask.unit, ask.team, ask.Id(), ask.params, ask.Shift(), ask.Internal(), ferry));
}

bool Pickup::PassGone(const std::string& name, const UnitGone& gone) {
	Destroyed(gone.unit);
	return true;
}

int Pickup::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	constexpr int TEAM = 2, CMD = 3, PARAMS = 4, TRANSPORT = 3;   // DESIGN: the call-ins' arguments after the unit
	const int unit = luaL_checkint(L, first);
	if (callin == "AllowCommand") {
		const Command c = PlacedAsk::ReadCommand(L, first);
		std::vector<float> params;
		for (unsigned i = 0; i < c.GetNumParams(); ++i) params.push_back(c.GetParam(i));
		if (HoldAdded(unit, c, params)) { lua_pushboolean(L, false); return 1; }
		const bool ferry = c.GetID() == CMD_LOAD_UNITS && Orders::HasFerry(Doors::Now(), unit);
		lua_pushboolean(L, Allow(unit, luaL_checkint(L, first + TEAM), c.GetID(), params, (c.GetOpts() & SHIFT_KEY) != 0, c.IsInternalOrder(), ferry));
		return 1;
	}
	if (callin == "CommandFallback") {
		if (luaL_checkint(L, first + CMD) != Core::Orders::CUSTOM_PICKUP) return 0;
		int32_t cargo = Doors::NO_UNIT;
		if (lua_istable(L, first + PARAMS)) {
			lua_rawgeti(L, first + PARAMS, 1);
			if (lua_isnumber(L, -1)) cargo = lua_toint(L, -1);
			lua_pop(L, 1);
		}
		lua_pushboolean(L, true);
		lua_pushboolean(L, !Loading(unit, cargo));
		return 2;   // DESIGN: used, finished
	}
	if (callin == "UnitCreated") {
		CUnit* u = Doors::Unit(unit);
		if (u == nullptr || KindOf(u) == nullptr || Buttons::Find(*u, Core::Orders::CUSTOM_PICKUP) >= 0) return 0;
		SCommandDescription d = Buttons::Make(Core::Orders::CUSTOM_PICKUP, CMDTYPE_ICON_UNIT, "Pickup", "");
		d.hidden = true;
		Buttons::Add(*u, std::move(d));
	} else if (callin == "UnitLoaded") {
		Loaded(unit, luaL_checkint(L, first + TRANSPORT));
	} else if (callin == "UnitDestroyed" || callin == "UnitGiven") {
		Destroyed(unit, callin == "UnitGiven");
	}
	return 0;
}

void Pickup::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Kinds", LKinds}, {"Allow", LAllow}, {"Loading", LLoading}, {"Loaded", LLoaded}, {"Destroyed", LDestroyed}, {"Frame", LFrame}, {"Job", LJob}, {"Way", LWay}, {"Dropped", LDropped}, {"Attached", LAttached}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
