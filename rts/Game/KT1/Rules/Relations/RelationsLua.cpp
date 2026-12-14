/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Relations: Spring.KT1.Relations, synced callers only (the tests' views: dev_mch_views.lua; the economy reads Overflow, the silo LaunchPing).
//   Values(t: the values given)  Own()  ShareDelay(steps)  Rules(locked | nil, control | nil, enforce | nil)
//   Offer(a, b)  Accept  Break -> done, why      Reject(a, b)  Never(a, b)      MayOrder(issuer, owner) -> ok, why      Focus(issuer, owner | -1) -> ok, why
//   Overflow(team[, on]) -> on | nil      SetOverflow(team, on) -> ok, why      Disconnected(team[, on]) -> on
//   GiveResource(giver, receiver, 0 | 1, share) -> amount      GiveUnits(giver, receiver, list, mode) -> done, refused, why      Books(team) -> wasted m, e, delivered m, e
//   Ping(team, kind, x, z, f) -> done  LaunchPing(team, x, z, f) -> done  MarkAdd(team, x, z, name) -> id  MarkMove(team, id, x, z)  MarkRename(team, id, name)
//   MarkDelete(team, id)  MarkRenew(team, id)  Marker(team, id) -> x, z, name  OwnerDefeated(team)  Watch()
//   Notes(), Handed() -> { { kind, ... }, ... } | nil

#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Rules/Relations/RelationsRule.h"
#include "Game/Players/Player.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/TeamHandler.h"

namespace KT1 {

namespace RL = Core::Relations;

namespace {

enum Arg { A1 = 1, A2, A3, A4, A5 };

Relations* Self(lua_State* L) {
	Relations* r = CLuaHandle::GetHandleSynced(L) ? Relations::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Relations is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
float Num(lua_State* L, int i) { return luaL_checkfloat(L, i); }
std::string Str(lua_State* L, int i) { return luaL_checkstring(L, i); }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
int Answer(lua_State* L, bool ok, const char* why) {
	lua_pushboolean(L, ok);
	if (why != nullptr) lua_pushstring(L, why);
	else lua_pushnil(L);
	return 2;
}
int Team(lua_State* L, int i) {
	const int t = luaL_checkint(L, i);
	if (!teamHandler.IsValidTeam(t)) luaL_error(L, "KT1.Relations: no team %d", t);
	return t;
}
template<class T> void Take(lua_State* L, const char* key, T& v) {   // of the table on top; absent: as it was
	lua_getfield(L, -1, key);
	if (lua_isnumber(L, -1)) v = static_cast<T>(lua_tofloat(L, -1));
	lua_pop(L, 1);
}
std::vector<int32_t> Ints(lua_State* L, int t) {
	std::vector<int32_t> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_toint(L, -1));
		lua_pop(L, 1);
	}
	return out;
}
void PushInts(lua_State* L, const std::vector<int32_t>& list) {
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushnumber(L, static_cast<float>(list[i]));
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
}

int LValues(lua_State* L) {
	Relations* r = Self(L);
	luaL_checktype(L, A1, LUA_TTABLE);
	lua_settop(L, A1);
	RL::Values& v = r->state.values;
	Take(L, "gift_share", v.giftShare);
	Take(L, "share_delay", v.shareDelay);
	Take(L, "merge_elmos", v.mergeElmos);
	Take(L, "ping_rate", v.pingRate);
	Take(L, "launch_merge", v.launchMerge);
	Take(L, "marker_cap", v.markerCap);
	Take(L, "name_max", v.nameMax);
	return 0;
}
int LOwn(lua_State* L) { Self(L)->OwnValues(); return 0; }   // the game's own values again
int LShareDelay(lua_State* L) { Self(L)->state.values.shareDelay = Num(L, A1); return 0; }
int LRules(lua_State* L) {
	Relations* r = Self(L);
	if (!lua_isnoneornil(L, A1)) r->state.locked = lua_toboolean(L, A1);
	if (!lua_isnoneornil(L, A2)) r->state.control = Str(L, A2);
	if (!lua_isnoneornil(L, A3)) r->state.enforce = lua_toboolean(L, A3);
	return 0;
}
int LOffer(lua_State* L) { bool done; const char* why = Self(L)->Offer(Team(L, A1), Int(L, A2), done); return Answer(L, done, why); }
int LAccept(lua_State* L) { bool done; const char* why = Self(L)->Accept(Team(L, A1), Team(L, A2), done); return Answer(L, done, why); }
int LBreak(lua_State* L) { bool done; const char* why = Self(L)->Break(Team(L, A1), Team(L, A2), done); return Answer(L, done, why); }
int LReject(lua_State* L) { Self(L)->Reject(Team(L, A1), Team(L, A2)); return Yes(L, true); }
int LNever(lua_State* L) { Self(L)->Never(Team(L, A1), Team(L, A2)); return Yes(L, true); }
int LAllied(lua_State* L) { Self(L); return Yes(L, Relations::Allied(Int(L, A1), Int(L, A2))); }
int LMayOrder(lua_State* L) { const char* why = Self(L)->MayOrder(Int(L, A1), Int(L, A2)); return Answer(L, why == nullptr, why); }
int LFocus(lua_State* L) { const char* why = Self(L)->Focus(Int(L, A1), Int(L, A2)); return Answer(L, why == nullptr, why); }
int LSetOverflow(lua_State* L) { const char* why = Self(L)->SetOverflow(Team(L, A1), lua_toboolean(L, A2)); return Answer(L, why == nullptr, why); }
int LOverflow(lua_State* L) {
	Relations* r = Self(L);
	const int t = Int(L, A1);
	if (!lua_isnoneornil(L, A2)) r->state.overflow[t] = lua_toboolean(L, A2);
	const auto it = r->state.overflow.find(t);
	return it != r->state.overflow.end() ? Yes(L, it->second) : 0;
}
int LDisconnected(lua_State* L) {
	Relations* r = Self(L);
	const int t = Int(L, A1);
	if (!lua_isnoneornil(L, A2)) {
		if (lua_toboolean(L, A2)) r->state.disconnected.insert(t);
		else r->state.disconnected.erase(t);
		Doors::TeamParam(t, "mch_disconnected", lua_toboolean(L, A2) ? 1.0f : 0.0f, Doors::PUBLIC);   // 15-084
		CPlayer::UpdateControlledTeams();   // recheck 01-019: the hand-over grants or ends real control
	}
	return Yes(L, r->state.disconnected.count(t) > 0);
}
int LGiveResource(lua_State* L) {
	lua_pushnumber(L, Self(L)->GiveResource(Team(L, A1), Team(L, A2), static_cast<size_t>(Int(L, A3) != 0 ? 1 : 0), luaL_optfloat(L, A4, -1.0f)));   // DESIGN: -1 the default share
	return 1;
}
int LGiveUnits(lua_State* L) {
	std::vector<int32_t> done, refused;
	const char* why = Self(L)->GiveUnits(Team(L, A1), Team(L, A2), Ints(L, A3), Str(L, A4), done, refused);
	PushInts(L, done);
	PushInts(L, refused);
	if (why != nullptr) lua_pushstring(L, why);
	else lua_pushnil(L);
	return 3;   // DESIGN: the values pushed
}
int LBooks(lua_State* L) {
	const Relations* r = Self(L);
	const auto it = r->state.books.find(Int(L, A1));
	if (it == r->state.books.end()) return 0;
	const RL::Books& b = it->second;
	for (const float v : {b.wasted[0], b.wasted[1], b.delivered[0], b.delivered[1]}) lua_pushnumber(L, v);
	return 4;   // DESIGN: the values pushed
}
int LPing(lua_State* L) { return Yes(L, Self(L)->Ping(Int(L, A1), Str(L, A2), Num(L, A3), Num(L, A4), Int(L, A5))); }
int LLaunchPing(lua_State* L) { return Yes(L, Self(L)->LaunchPing(Int(L, A1), Num(L, A2), Num(L, A3), Int(L, A4))); }
int LMarkAdd(lua_State* L) { lua_pushnumber(L, static_cast<float>(Self(L)->MarkAdd(Int(L, A1), Num(L, A2), Num(L, A3), luaL_optstring(L, A4, "")))); return 1; }
int LMarkMove(lua_State* L) { return Yes(L, Self(L)->MarkMove(Int(L, A1), Int(L, A2), Num(L, A3), Num(L, A4))); }
int LMarkRename(lua_State* L) { return Yes(L, Self(L)->MarkRename(Int(L, A1), Int(L, A2), luaL_optstring(L, A3, ""))); }
int LMarkDelete(lua_State* L) { return Yes(L, Self(L)->MarkDelete(Int(L, A1), Int(L, A2))); }
int LMarkRenew(lua_State* L) { return Yes(L, Self(L)->MarkRenew(Int(L, A1), Int(L, A2))); }
int LMarker(lua_State* L) {
	const RL::Marker* m = Self(L)->state.Mark(Int(L, A1), Int(L, A2));
	if (m == nullptr) return 0;
	lua_pushnumber(L, m->x);
	lua_pushnumber(L, m->z);
	lua_pushstring(L, m->name.c_str());
	return 3;   // DESIGN: the values pushed
}
int LOwnerDefeated(lua_State* L) { Self(L)->OwnerDefeated(Int(L, A1)); return 0; }
int LWatch(lua_State* L) { Self(L)->Watch(); return 0; }
int LHanded(lua_State* L) { return Doors::PushNotes(L, Self(L)->handed); }
int LNotes(lua_State* L) { return Doors::PushNotes(L, Self(L)->notes); }

} // namespace

void Relations::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Own", LOwn}, {"ShareDelay", LShareDelay}, {"Rules", LRules}, 
		{"Offer", LOffer}, {"Accept", LAccept}, {"Break", LBreak}, {"Reject", LReject},
		{"Never", LNever}, {"Allied", LAllied}, {"MayOrder", LMayOrder}, {"Focus", LFocus}, {"SetOverflow", LSetOverflow},
		{"Overflow", LOverflow}, {"Disconnected", LDisconnected}, {"GiveResource", LGiveResource}, {"GiveUnits", LGiveUnits},
		{"Books", LBooks}, {"Ping", LPing}, {"LaunchPing", LLaunchPing}, {"MarkAdd", LMarkAdd}, {"MarkMove", LMarkMove},
		{"MarkRename", LMarkRename}, {"MarkDelete", LMarkDelete}, {"MarkRenew", LMarkRenew}, {"Marker", LMarker},
		{"OwnerDefeated", LOwnerDefeated}, {"Watch", LWatch}, 
		{"Handed", LHanded}, {"Notes", LNotes}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
