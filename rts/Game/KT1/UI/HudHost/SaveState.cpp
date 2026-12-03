/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "SaveState.h"

#include "Glue.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "HudCoreState.h"
#include "Lua/LuaHandle.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <optional>

namespace KT1::SaveState {
namespace {

namespace M = HudMatch;
constexpr const char* LOADED_KEY = "KardashevLoadedSave";   // the save a loaded game came from (the front end's launcher sets it)
constexpr int SETTLE = 2;                                   // DESIGN: frames until the engine no longer resets the camera

struct State {
	int spring = LUA_NOREF, registry = LUA_NOREF, loaded = LUA_NOREF;   // registry: key -> { get, set }; loaded: the file's table
	std::vector<std::string> order;
	std::optional<std::string> pending;                     // the save asked for
	std::optional<std::pair<std::string, std::string>> later;   // the state file when Saves/ did not exist yet: path, text
	std::optional<std::vector<int>> reselect;
	std::optional<int> restoreAt;
};
State state;

void Ref(lua_State* L, int ref) { lua_rawgeti(L, LUA_REGISTRYINDEX, ref); }
void Call(lua_State* L, const char* name, int count, int results) {   // Spring's function
	Ref(L, state.spring);
	lua_getfield(L, -1, name);
	lua_remove(L, -2);                                      // DESIGN: Spring under the function
	lua_insert(L, -count - 1);
	lua_call(L, count, results);
}

// ---- the file: one Lua table ----
void Quote(const std::string& text, std::string& out) {     // string.format("%q")
	out += '"';
	for (const char c: text) {
		if (c == '"' || c == '\\' || c == '\n') out += '\\', out += c;
		else if (c == '\r') out += "\\r";
		else if (c == '\0') out += "\\000";
		else out += c;
	}
	out += '"';
}
struct Key { bool number = false; float n = 0; std::string s; };
std::vector<Key> SortedKeys(lua_State* L, int table) {      // numbers first
	std::vector<Key> out;
	for (lua_pushnil(L); lua_next(L, table) != 0; lua_pop(L, 1)) {
		const int key = lua_gettop(L) - 1;
		if (lua_type(L, key) == LUA_TNUMBER) out.push_back({true, static_cast<float>(lua_tonumber(L, key)), ""});
		else if (lua_type(L, key) == LUA_TSTRING) out.push_back({false, 0.0f, lua_tostring(L, key)});
	}
	std::sort(out.begin(), out.end(), [](const Key& a, const Key& b) {
		if (a.number != b.number) return a.number;
		return a.number ? a.n < b.n : a.s < b.s;
	});
	return out;
}
std::string Digits(float v) {
	constexpr size_t MOST = 48;                             // DESIGN: characters
	if (!std::isfinite(v)) return "0";
	char text[MOST];
	std::snprintf(text, sizeof(text), "%.17g", static_cast<double>(v));   // KT1 lint: allow double printf promotes, as Lua's string.format
	return text;
}
void Write(lua_State* L, int index, std::string& out) {     // NOLINT: recursion over a table the HUD made
	luaL_checkstack(L, LUA_MINSTACK, "saved state");
	switch (lua_type(L, index)) {
		case LUA_TNUMBER: out += Digits(static_cast<float>(lua_tonumber(L, index))); return;
		case LUA_TSTRING: Quote(lua_tostring(L, index), out); return;
		case LUA_TBOOLEAN: out += lua_toboolean(L, index) ? "true" : "false"; return;
		case LUA_TTABLE: break;
		default: out += "nil"; return;
	}
	out += '{';
	for (const auto& k: SortedKeys(L, index)) {
		out += '[';
		if (k.number) out += Digits(k.n);
		else Quote(k.s, out);
		out += "]=";
		if (k.number) lua_pushnumber(L, k.n);
		else lua_pushlstring(L, k.s.data(), k.s.size());
		lua_gettable(L, index);
		Write(L, lua_gettop(L), out);
		lua_pop(L, 1);
		out += ',';
	}
	out += '}';
}
bool Store(const std::string& path, const std::string& text) {
	HudScene::MakeFolder("Saves");                          // a new data folder has none until the engine's first save
	std::ofstream file(dataDirsAccess.LocateFile(path, FileQueryFlags::WRITE), std::ios::binary);
	return file.good() && (file << text << '\n').good();
}

// ---- saving ----
void Capture(lua_State* L) {                                // the state as a table on the top
	const auto selected = M::Selection();
	lua_newtable(L);
	const int table = lua_gettop(L);
	lua_pushinteger(L, M::Frame());
	lua_setfield(L, table, "frame");
	if (const auto me = M::Player(M::MyPlayer())) HudGlue::SetText(L, "player", me->name);
	Call(L, "GetCameraState", 0, 1);
	lua_setfield(L, table, "camera");
	HudGlue::PushIds(L, selected);
	lua_setfield(L, table, "selection");
	Call(L, "IsGUIHidden", 0, 1);
	lua_setfield(L, table, "hidden");
	lua_newtable(L);
	const int widgets = lua_gettop(L);
	Ref(L, state.registry);
	const int registry = lua_gettop(L);
	for (const auto& key: state.order) {
		lua_getfield(L, registry, key.c_str());
		lua_getfield(L, -1, "get");
		if (lua_pcall(L, 0, 1, 0) != 0) {
			LOG("[SAVESTATE] %s: get failed: %s", key.c_str(), lua_tostring(L, -1));
		} else if (!lua_isnil(L, -1)) {
			lua_pushvalue(L, -1);
			lua_setfield(L, widgets, key.c_str());
		}
		lua_settop(L, registry);
	}
	lua_settop(L, widgets);
	lua_setfield(L, table, "widgets");
}
void Save(lua_State* L, const std::string& name) {
	Capture(L);
	std::string text = "return ";
	Write(L, lua_gettop(L), text);
	lua_pop(L, 1);
	const std::string path = "Saves/" + name + ".ui.lua";
	state.reselect = M::Selection();
	if (Store(path, text)) {
		LOG("[SAVESTATE] saved %s at frame %d (%d selected)", name.c_str(), M::Frame(), static_cast<int>(state.reselect->size()));
	} else state.later = {path, text};                      // once the engine has made Saves/ for its save
	HudKit::Panel::RunCommand("save " + name + " -y");
}
int LSave(lua_State* L) {
	const bool named = lua_type(L, 1) == LUA_TSTRING && lua_objlen(L, 1) > 0;
	if (named) state.pending = lua_tostring(L, 1);
	lua_pushboolean(L, named);
	return 1;
}

// ---- what the HUD's parts register ----
void Restore(lua_State* L, const std::string& key) {        // the set function is on the top, taken
	const int set = lua_gettop(L);
	Ref(L, state.loaded);
	if (lua_istable(L, -1)) lua_getfield(L, -1, "widgets");
	if (lua_istable(L, -1)) lua_getfield(L, -1, key.c_str());
	else lua_pushnil(L);
	const bool some = !lua_isnil(L, -1);
	lua_replace(L, set + 1);
	lua_settop(L, set + 1);
	if (!some) return lua_settop(L, set - 1);
	if (lua_pcall(L, 1, 0, 0) == 0) {
		LOG("[SAVESTATE] restored %s", key.c_str());
	} else LOG("[SAVESTATE] %s: set failed: %s", key.c_str(), lua_tostring(L, -1));
	lua_settop(L, set - 1);
}
int LRegister(lua_State* L) {                               // key, get, set
	enum { KEY = 1, GET, SET };                             // DESIGN: places
	lua_settop(L, SET);
	const std::string key = luaL_checkstring(L, KEY);
	if (std::find(state.order.begin(), state.order.end(), key) == state.order.end()) state.order.push_back(key);
	Ref(L, state.registry);
	lua_newtable(L);
	for (const auto& [field, place]: {std::pair{"get", GET}, {"set", SET}}) {
		lua_pushvalue(L, place);
		lua_setfield(L, -2, field);
	}
	lua_setfield(L, -2, key.c_str());
	lua_settop(L, SET);
	if (lua_isfunction(L, SET)) Restore(L, key);
	return 0;
}
int LLoaded(lua_State* L) {
	Ref(L, state.loaded);
	return 1;
}
int LApply(lua_State* L) {                                  // key, table: the save check sets a written state again
	lua_settop(L, 2);                                       // DESIGN: arguments
	Ref(L, state.registry);
	lua_getfield(L, -1, luaL_checkstring(L, 1));
	if (!lua_istable(L, -1)) return 0;
	lua_getfield(L, -1, "set");
	if (!lua_isfunction(L, -1)) return 0;
	lua_pushvalue(L, 2);                                    // DESIGN: the table
	lua_call(L, 1, 0);
	lua_pushboolean(L, true);
	return 1;
}

// ---- loading ----
bool Read(lua_State* L, const std::string& path) {          // its table on the top, in an empty environment
	CFileHandler in(path, SPRING_VFS_RAW);
	std::string text;
	if (!in.FileExists() || !in.LoadStringData(text)) {
		LOG("[SAVESTATE] no interface state beside %s", path.c_str());
		return false;
	}
	if (luaL_loadbuffer(L, text.data(), text.size(), path.c_str()) == 0) {
		lua_newtable(L);
		lua_setfenv(L, -2);
		if (lua_pcall(L, 0, 1, 0) == 0 && lua_istable(L, -1)) return true;
	}
	LOG("[SAVESTATE] unreadable %s", path.c_str());
	lua_pop(L, 1);
	return false;
}
int LInitialize(lua_State* L) {
	std::string path = M::Config(LOADED_KEY);
	if (path.empty()) return 0;
	M::SetConfig(LOADED_KEY, "");
	if (path.ends_with(".ssf")) path.resize(path.size() - std::string(".ssf").size());
	path += ".ui.lua";
	if (!Read(L, path)) return 0;
	const int table = lua_gettop(L);
	lua_getfield(L, table, "frame");
	const int frame = static_cast<int>(lua_tonumber(L, -1));
	if (frame != M::Frame()) {                              // a load that failed, a new game: not that save
		LOG("[SAVESTATE] %s is for frame %d, this game is at frame %d: not restored", path.c_str(), frame, M::Frame());
		return 0;
	}
	state.restoreAt = frame + SETTLE;
	lua_getfield(L, table, "hidden");
	if (lua_toboolean(L, -1)) HudKit::Panel::RunCommand("hideinterface 1");
	lua_settop(L, table);
	lua_pushvalue(L, table);
	state.loaded = luaL_ref(L, LUA_REGISTRYINDEX);
	LOG("[SAVESTATE] loaded %s (saved at frame %d)", path.c_str(), frame);
	return 0;
}
int LUpdate(lua_State* L) {                                 // after the frames of this update; the engine saves before the next one
	if (state.pending) {
		const auto name = *std::exchange(state.pending, std::nullopt);
		Save(L, name);
		return 0;
	}
	if (const auto late = std::exchange(state.later, std::nullopt)) {
		LOG("[SAVESTATE] %s %s", Store(late->first, late->second) ? "saved" : "could not write", late->first.c_str());
	}
	if (const auto units = std::exchange(state.reselect, std::nullopt)) {
		std::vector<int> alive;
		for (const int u: *units) if (HudUnits::Valid(u)) alive.push_back(u);
		HudUnits::Select(L, alive);
	}
	return 0;
}
int LGameFrame(lua_State* L) {                              // the widget, the frame
	if (!state.restoreAt || lua_tonumber(L, 2) < *state.restoreAt) return 0;   // DESIGN: the second argument
	state.restoreAt.reset();
	Ref(L, state.loaded);
	const int loaded = lua_gettop(L);
	lua_getfield(L, loaded, "selection");
	state.reselect = HudGlue::Ids(L, lua_gettop(L));
	lua_getfield(L, loaded, "camera");
	if (lua_istable(L, -1)) {
		lua_pushinteger(L, 0);
		Call(L, "SetCameraState", 2, 0);                    // DESIGN: the state, the seconds
	}
	LOG("[SAVESTATE] camera and %d selected unit(s) set at frame %d", static_cast<int>(state.reselect->size()), M::Frame());
	return 0;
}
int LShutdown(lua_State* L) {
	lua_pushnil(L);
	lua_setglobal(L, "SaveStateSave");
	return 0;
}

} // namespace

int LMake(lua_State* L) {
	lua_settop(L, 2);                                       // DESIGN: WG, Spring
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, 1)) return 0;
	state = {};
	lua_pushvalue(L, 2);                                    // DESIGN: Spring
	state.spring = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	state.registry = luaL_ref(L, LUA_REGISTRYINDEX);
	HudCore::PushTable(L, {{"Save", LSave}, {"Register", LRegister}, {"Loaded", LLoaded}, {"Apply", LApply}});
	lua_setfield(L, 1, "saveState");
	lua_pushcfunction(L, LSave);                            // for gadgets: Script.LuaUI.SaveStateSave(name)
	lua_setglobal(L, "SaveStateSave");
	HudCore::PushTable(L, {{"Initialize", LInitialize}, {"Update", LUpdate}, {"GameFrame", LGameFrame}, {"Shutdown", LShutdown}});
	constexpr int LAYER = -10000;                           // DESIGN: the widget's
	for (const auto& [field, text]: {std::pair{"name", "Save state"}, {"file", "engine/SaveState"}}) {
		lua_pushstring(L, text);
		lua_setfield(L, -2, field);
	}
	lua_pushinteger(L, LAYER);
	lua_setfield(L, -2, "layer");
	return 1;
}

} // namespace KT1::SaveState
