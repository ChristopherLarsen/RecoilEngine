/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The inspected units (clicked units that are not mine) are part of the selection everyone reads: Spring.GetSelectedUnits gives
// own units first, then them; every order call drops them, and a selection of them alone refuses with the note (DESIGN,
// PLACEHOLDER until Reference gives the rule). The engine itself cannot hold an enemy in its selection.

#include "Glue.h"

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudStores.h"

#include <algorithm>

namespace KT1::HudGlue {
namespace {

std::vector<int>& inspected = hudInspected;

const std::vector<int>& Inspected() {
	std::erase_if(inspected, [](int u) { return !HudUnits::Valid(u); });
	return inspected;
}
bool Mine(int unit) { return HudUnits::TeamOf(unit) == HudMatch::MyTeam(); }
void Refused(lua_State* L) { Send(L, "HudSelect", "note", 0); }

int LInspected(lua_State* L) {
	PushIds(L, Inspected());
	return 1;
}
int LMirror(lua_State* L) {                        // the native's inspected units
	inspected.clear();
	for (int i = 1; i <= lua_gettop(L); ++i) inspected.push_back(static_cast<int>(lua_tonumber(L, i)));
	return 0;
}
int LExtra(lua_State* L) {                         // lib/frame_facts.lua (Lua-free V01)
	lua_pushboolean(L, !inspected.empty());
	return 1;
}
// WG.hud.<field> = the table on the top
void SetHud(lua_State* L, const char* field) {
	Wg(L, "hud");
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, -2);                      // DESIGN: the table under hud
		lua_setfield(L, -2, field);
	}
}
int LNoteAuto(lua_State* L) {                      // unit, frame
	lua_settop(L, 2);                              // DESIGN: the arguments
	lua_newtable(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "unit");
	lua_pushvalue(L, 2);                           // DESIGN: the frame
	lua_setfield(L, -2, "frame");
	SetHud(L, "autoSelected");
	return 0;
}
int LNoteJump(lua_State* L) {
	lua_settop(L, 1);
	SetHud(L, "lastJump");
	return 0;
}

// ---- Spring's calls; upvalue: the raw function ----

int Raw(lua_State* L, int results) {               // with every argument
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	lua_call(L, lua_gettop(L) - 1, results);
	return lua_gettop(L);
}
int LGetSelected(lua_State* L) {
	Raw(L, 1);
	if (!lua_istable(L, 1)) {
		lua_settop(L, 0);
		lua_newtable(L);
	}
	if (inspected.empty()) return 1;
	auto list = Ids(L, 1);
	const auto& more = Inspected();
	list.insert(list.end(), more.begin(), more.end());
	PushIds(L, list);
	return 1;
}
int LGuardArray(lua_State* L) {                    // units, ...
	auto list = Ids(L, 1);
	const bool some = !list.empty();
	std::erase_if(list, [](int u) { return !Mine(u); });
	if (some && list.empty()) {
		Refused(L);
		return 0;
	}
	PushIds(L, list);
	if (lua_gettop(L) == 1) lua_insert(L, 1);      // no argument was given
	else lua_replace(L, 1);
	return Raw(L, LUA_MULTRET);
}
int LGuardOne(lua_State* L) {                      // unit, ...
	if (HudUnits::TeamOf(static_cast<int>(lua_tonumber(L, 1))) != HudMatch::MyTeam() && !HudMatch::Spectating()) {
		Refused(L);
		return 0;
	}
	return Raw(L, LUA_MULTRET);
}
int LGuardSelected(lua_State* L) {
	if (HudMatch::Selection().empty() && !Inspected().empty()) {
		Refused(L);
		return 0;
	}
	return Raw(L, LUA_MULTRET);
}
void Wrap(lua_State* L, const char* name, lua_CFunction fn) {
	lua_getfield(L, SPRING, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, SPRING, name);
}

// ---- UI-115: the groups survive a save and load; the start of game is not run again after a load (ui_save_state.lua) ----

int LSave(lua_State* L) {
	lua_settop(L, 0);
	const int n = Send(L, "HudSelect", "dump", 0);   // done, the groups
	const int first = lua_gettop(L) - std::max(n, 0) + 1;
	lua_newtable(L);
	const int out = lua_gettop(L);
	for (int i = 0; i < n && i < 2; ++i) {         // DESIGN: two results
		lua_pushvalue(L, first + i);
		lua_setfield(L, out, i == 0 ? "autoDone" : "groups");
	}
	Wg(L, "hud.autoSelected");
	lua_setfield(L, out, "autoSelected");
	return 1;
}
int LLoad(lua_State* L) {
	lua_settop(L, 1);
	lua_getfield(L, 1, "autoSelected");
	SetHud(L, "autoSelected");
	lua_settop(L, 1);
	lua_getfield(L, 1, "autoDone");
	const bool done = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pushboolean(L, done);
	Send(L, "HudSelect", "load", 1);
	lua_settop(L, 1);
	lua_getfield(L, 1, "groups");
	const int groups = lua_gettop(L);
	if (!lua_istable(L, groups)) return 0;
	for (lua_pushnil(L); lua_next(L, groups) != 0; lua_settop(L, groups + 1)) {
		if (lua_type(L, groups + 1) != LUA_TNUMBER || !lua_istable(L, groups + 2)) continue;   // DESIGN: the key and its value
		const auto units = Ids(L, groups + 2);     // DESIGN: the value
		lua_checkstack(L, static_cast<int>(units.size()) + LUA_MINSTACK);
		lua_pushvalue(L, groups + 1);
		for (const int u: units) lua_pushinteger(L, u);
		Send(L, "HudSelect", "loadgroup", static_cast<int>(units.size()) + 1);
	}
	return 0;
}

} // namespace

void Select(lua_State* L) {
	inspected.clear();
	lua_getfield(L, WG, "enemySelect");
	if (!lua_toboolean(L, -1)) {
		lua_pushboolean(L, true);
		lua_setfield(L, WG, "enemySelect");
		lua_pushcfunction(L, LExtra);
		lua_setfield(L, WG, "selectionExtra");
		Wrap(L, "GetSelectedUnits", LGetSelected);
		Wrap(L, "GiveOrderToUnitArray", LGuardArray);
		Wrap(L, "GiveOrderArrayToUnitArray", LGuardArray);
		Wrap(L, "GiveOrderToUnit", LGuardOne);
		Wrap(L, "GiveOrder", LGuardSelected);
	}
	NewTable(L, {{"Inspected", LInspected}, {"Mirror", LMirror}, {"NoteAuto", LNoteAuto}, {"NoteJump", LNoteJump}});
	SetWg(L, "hudSelect");
	SaveState(L, "hud_select", LSave, LLoad);
}

} // namespace KT1::HudGlue
