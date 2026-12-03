/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The build panel's Lua side: the grouped keys, the templates, the save and Dev Mode's filter and decoration.

#include "Glue.h"

#include <cstdio>
#include <optional>

namespace KT1::HudGlue {
namespace {

constexpr const char* PANEL = "HudBuild";

struct State {
	int filter = LUA_NOREF, decor = LUA_NOREF;     // functions of other widgets
	std::vector<int> shown;                        // the handles of the templates shown
	std::string packed = "|";                      // the last answer to the save
};
State state;

void Keep(lua_State* L, int& ref) {                // the function on the first place, or none
	luaL_unref(L, LUA_REGISTRYINDEX, ref);
	ref = LUA_NOREF;
	if (!lua_isfunction(L, 1)) return;
	lua_pushvalue(L, 1);
	ref = luaL_ref(L, LUA_REGISTRYINDEX);
}
void PushDef(lua_State* L, int def) {
	lua_getglobal(L, "UnitDefs");
	lua_rawgeti(L, -1, def);
	lua_remove(L, -2);                             // DESIGN: UnitDefs
}

int LKey(lua_State* L) {                           // a kind's key in its group
	lua_settop(L, 1);
	if (!CallWg(L, "hudBuildKeys.KeyFor", 1, 1) || !lua_isstring(L, -1)) lua_pushliteral(L, "");
	return 1;
}
int LDecor(lua_State* L) {                         // a kind's tag, colour, cost
	const int def = static_cast<int>(lua_tonumber(L, 1));
	lua_settop(L, 0);
	if (state.decor == LUA_NOREF) lua_newtable(L);
	else {
		lua_rawgeti(L, LUA_REGISTRYINDEX, state.decor);
		PushDef(L, def);
		lua_call(L, 1, 1);
		if (!lua_istable(L, 1)) {
			lua_settop(L, 0);
			lua_newtable(L);
		}
	}
	for (const char* field: {"tag", "colour", "cost"}) Push(L, Text(L, 1, field));
	return 3;                                      // DESIGN: results
}
void Filter(lua_State* L) {
	const int top = lua_gettop(L);
	if (state.filter == LUA_NOREF) {
		Send(L, PANEL, "filter", 0);
		lua_settop(L, top);
		return;
	}
	std::string ids;
	for (int id = 1; id <= HudUnits::Count(); ++id) {
		if (HudUnits::Find(id) == nullptr) continue;
		lua_rawgeti(L, LUA_REGISTRYINDEX, state.filter);
		lua_pushinteger(L, id);
		lua_call(L, 1, 1);
		if (lua_toboolean(L, -1)) ids += (ids.empty() ? "" : ",") + std::to_string(id);
		lua_settop(L, top);
	}
	Push(L, ids);
	Send(L, PANEL, "filter", 1);
	lua_settop(L, top);
}
void Decorated(lua_State* L) {
	lua_pushboolean(L, state.decor != LUA_NOREF);
	Send(L, PANEL, "decorated", 1);
}
int LSetFilter(lua_State* L) {
	Keep(L, state.filter);
	Filter(L);
	return 0;
}
int LSetDecor(lua_State* L) {
	Keep(L, state.decor);
	Decorated(L);
	return 0;
}
int LHandover(lua_State* L) {
	Filter(L);
	Decorated(L);
	return 0;
}
int LTemplates(lua_State* L) {
	constexpr int FIELDS = 4;                      // DESIGN: handle, label, count, icon of each (BLD-TPL)
	lua_settop(L, 0);
	state.shown.clear();
	lua_pushboolean(L, false);
	if (CallWg(L, "hudTemplates.Rows", 0, 2) && lua_toboolean(L, 2)) {   // DESIGN: the save button and the rows
		lua_pushvalue(L, 2);                       // DESIGN: the save button
		lua_replace(L, 1);
	}
	lua_settop(L, 3);                              // DESIGN: the flag, the save button, the rows
	lua_remove(L, 2);                              // DESIGN: the save button
	const int rows = 2;                            // DESIGN: its place
	const int n = lua_istable(L, rows) ? static_cast<int>(lua_objlen(L, rows)) : 0;
	lua_checkstack(L, n + LUA_MINSTACK);
	lua_pushvalue(L, 1);
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, rows, i);
		if ((i - 1) % FIELDS != 0) continue;
		state.shown.push_back(static_cast<int>(lua_tonumber(L, -1)));
		lua_pop(L, 1);
	}
	Wg(L, "hudNative.panels.HudBuild");
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "asked");
	lua_pop(L, 1);
	Send(L, PANEL, "templates", lua_gettop(L) - rows);
	return 0;
}
int LTemplate(lua_State* L) {                      // row, button
	lua_settop(L, 2);                              // DESIGN: the arguments
	const auto i = static_cast<size_t>(lua_tonumber(L, 1));
	if (i < 1 || i > state.shown.size()) return 0;
	lua_pushinteger(L, state.shown[i - 1]);
	lua_replace(L, 1);
	CallWg(L, "hudTemplates.Use", 2, 0);           // DESIGN: the arguments
	return 0;
}
int LStop(lua_State* L) {
	std::vector<int> producers;
	for (const int u: Selection(L)) {
		const auto* d = HudUnits::Valid(u) ? HudUnits::Find(HudUnits::Seen(u).def) : nullptr;
		if (d != nullptr && d->factory) producers.push_back(u);
	}
	PushIds(L, producers);
	CallWg(L, "hudQueueEdit.Stop", 1, 0);
	return 0;
}
int LDetail(lua_State* L) {                        // kind, with builder
	lua_settop(L, 2);                              // DESIGN: the arguments
	Own(L, "hudBuild");
	if (lua_toboolean(L, 1)) {
		lua_newtable(L);
		PushDef(L, static_cast<int>(lua_tonumber(L, 1)));
		lua_setfield(L, -2, "def");
		lua_pushvalue(L, 2);                       // DESIGN: with builder
		lua_setfield(L, -2, "withBuilder");
	} else lua_pushnil(L);
	lua_setfield(L, -2, "detail");
	return 0;
}

// ---- the remembered category per producer kind and the tier choice come back after a load (ui_save_state.lua) ----

// "tier|unit:type=tier;..."
int LSave(lua_State* L) {
	lua_settop(L, 0);
	if (Send(L, PANEL, "save", 0) > 0 && lua_isstring(L, -1)) state.packed = lua_tostring(L, -1);
	lua_newtable(L);
	const int out = lua_gettop(L);
	const auto bar = state.packed.find('|');
	if (bar == std::string::npos) return 1;
	SetText(L, "tierChoice", state.packed.substr(0, bar));
	lua_newtable(L);
	const int kinds = out + 1;
	for (size_t at = bar + 1; at < state.packed.size();) {
		const auto end = std::min(state.packed.find(';', at), state.packed.size());
		const auto row = state.packed.substr(at, end - at);
		at = end + 1;
		const auto colon = row.find(':'), equals = row.find('=');
		if (colon == std::string::npos || equals == std::string::npos || equals < colon) continue;
		const int unit = std::atoi(row.c_str());
		lua_rawgeti(L, kinds, unit);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_rawseti(L, kinds, unit);
		}
		SetText(L, row.substr(colon + 1, equals - colon - 1).c_str(), row.substr(equals + 1));
		lua_pop(L, 1);
	}
	lua_setfield(L, out, "cmdTier");
	return 1;
}
int LLoad(lua_State* L) {
	lua_settop(L, 1);
	std::string packed = Text(L, 1, "tierChoice") + "|";
	lua_getfield(L, 1, "cmdTier");
	const int kinds = lua_gettop(L);
	if (lua_istable(L, kinds))
		for (lua_pushnil(L); lua_next(L, kinds) != 0; lua_settop(L, kinds + 1)) {
			const int types = kinds + 2;           // DESIGN: the value after the key
			if (!lua_isnumber(L, kinds + 1) || !lua_istable(L, types)) continue;
			const int unit = static_cast<int>(lua_tonumber(L, kinds + 1));
			for (lua_pushnil(L); lua_next(L, types) != 0; lua_pop(L, 1)) {
				if (lua_type(L, -2) != LUA_TSTRING || !lua_isstring(L, -1)) continue;   // DESIGN: the key
				lua_pushvalue(L, -1);
				packed += std::to_string(unit) + ":" + lua_tostring(L, -3) + "=" + lua_tostring(L, -1) + ";";   // DESIGN: the key under the value and its copy
				lua_pop(L, 1);
			}
		}
	lua_settop(L, 0);
	Push(L, packed);
	Send(L, PANEL, "load", 1);
	return 0;
}

// ---- the placement ----

int LArmStamp(lua_State* L) {                      // { entries = { { defID, dx, dz, facing }, ... } } or nil
	lua_settop(L, 1);
	const bool some = !lua_isnil(L, 1);
	int n = 0;
	if (lua_istable(L, 1)) {
		lua_getfield(L, 1, "entries");
		const int entries = lua_gettop(L);
		for (int i = 1; lua_istable(L, entries); ++i) {
			lua_checkstack(L, LUA_MINSTACK);
			lua_rawgeti(L, entries, i);
			const int e = lua_gettop(L);
			if (!lua_istable(L, e)) {
				lua_pop(L, 1);
				break;
			}
			for (const char* field: {"defID", "dx", "dz", "facing"}) {
				lua_getfield(L, e, field);
				lua_pushnumber(L, lua_tonumber(L, -1));
				lua_remove(L, -2);                 // DESIGN: the raw value
				++n;
			}
			lua_remove(L, e);
		}
	}
	Send(L, "HudPlacement", "armstamp", n);
	lua_pushboolean(L, some);
	return 1;
}
int LShown(lua_State* L) {
	constexpr int FIELDS = 5;                      // DESIGN: kind, facing, x, z, refused
	lua_settop(L, 0);
	if (Send(L, "HudPlacement", "shown", 0) < 1 || !lua_istable(L, -1)) return 0;
	const int flat = lua_gettop(L), n = static_cast<int>(lua_objlen(L, flat));
	lua_newtable(L);
	const int out = lua_gettop(L);
	for (const char* field: {"neighbours", "reach", "entries"}) {
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, out, field);
	}
	const int entries = lua_gettop(L);
	for (int i = 0; i + FIELDS <= n; i += FIELDS) {
		lua_newtable(L);
		int k = i;
		for (const char* field: {"defID", "facing", "x", "z"}) {
			lua_rawgeti(L, flat, ++k);
			lua_setfield(L, -2, field);
		}
		lua_newtable(L);
		lua_rawgeti(L, flat, ++k);
		const bool refused = lua_tonumber(L, -1) == 1;
		lua_pop(L, 1);
		lua_pushstring(L, refused ? "refused" : "valid");
		lua_setfield(L, -2, "state");
		lua_setfield(L, -2, "style");
		lua_rawseti(L, entries, i / FIELDS + 1);
	}
	lua_settop(L, out);
	return 1;
}
int LHover(lua_State* L) {
	lua_settop(L, 0);
	const int n = Send(L, "HudPlacement", "hover", 0);
	if (n < 1 || lua_isnil(L, -n)) return 0;
	const int first = lua_gettop(L) - n + 1;
	lua_newtable(L);
	for (int i = 0; i < n && i < 3; ++i) {         // DESIGN: x, y, z
		lua_pushvalue(L, first + i);
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}
int LOverMap(lua_State* L) {                       // the overview map's press is the engine's (UI-GAP-005 R2)
	lua_settop(L, 0);
	CallSpring(L, "GetMouseState", 0, LUA_MULTRET);
	if (!CallWg(L, "hudMinimapInput.Inside", lua_gettop(L), 1)) lua_pushboolean(L, false);
	return 1;
}

} // namespace

void Build(lua_State* L) {
	state = {};
	lua_getfield(L, BRIDGE, "asks");
	for (const auto& [kind, fn]: {std::pair<const char*, lua_CFunction>{"key", LKey}, {"decor", LDecor}}) {
		lua_pushcfunction(L, fn);
		lua_setfield(L, -2, kind);
	}
	NewTable(L, {{"Templates", LTemplates}, {"Template", LTemplate}, {"Stop", LStop}, {"Detail", LDetail}, {"Handover", LHandover}});
	SetWg(L, "hudBuildData");
	Own(L, "hudBuild");
	for (const auto& [field, fn]: {std::pair<const char*, lua_CFunction>{"SetOptionFilter", LSetFilter}, {"SetOptionDecor", LSetDecor}}) {
		lua_pushcfunction(L, fn);
		lua_setfield(L, -2, field);
	}
	SaveState(L, "hud_build", LSave, LLoad);
}

void Placement(lua_State* L) {
	NewTable(L, {{"ArmStamp", LArmStamp}, {"Shown", LShown}, {"Hover", LHover}, {"OverMap", LOverMap}});
	lua_pushvalue(L, BRIDGE);                      // gfx_build_grid.lua hands over the adjacency partners
	lua_setfield(L, -2, "native");
	SetWg(L, "hudPlacement");
}

} // namespace KT1::HudGlue
