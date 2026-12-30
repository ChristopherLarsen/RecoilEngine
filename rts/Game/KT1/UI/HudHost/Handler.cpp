/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Handler.h"

#include "../Front/FrontData.h"
#include "Glue.h"
#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/HudSelect/Select.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/LuaGate.h"
#include "Game/KT1/Prof/KT1ScopeTimer.h"
#include "HudCoreState.h"
#include "Lua/LuaHandle.h"
#include "SaveState.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string_view>

namespace KT1::HudHandler {
namespace {

namespace M = HudMatch;

// what a call-in does with the widgets' results
enum Mode { ALL, UNIT, UNTIL_TRUE, FIRST, DEV, WHEEL };            // UNIT: none about a known fake; DEV: test widgets only

struct State {
	int widgets = LUA_NOREF, lists = LUA_NOREF, wg = LUA_NOREF, spring = LUA_NOREF, mouseOwner = LUA_NOREF, dev = LUA_NOREF;
	bool commandsChanged = false;
	std::vector<int> selected;                              // sorted, as last told
};
State state;

void Ref(lua_State* L, int ref) { lua_rawgeti(L, LUA_REGISTRYINDEX, ref); }
int Keep(lua_State* L, int index) {
	lua_pushvalue(L, index);
	return luaL_ref(L, LUA_REGISTRYINDEX);
}
void Field(lua_State* L, const char* name) {                // of the value on the top, which it replaces; nil without a table
	if (lua_istable(L, -1)) lua_getfield(L, -1, name);
	else lua_pushnil(L);
	lua_remove(L, -2);                                      // DESIGN: the owner
}
void Global(lua_State* L, std::initializer_list<const char*> path) {
	lua_pushvalue(L, LUA_GLOBALSINDEX);
	for (const char* name: path) Field(L, name);
}
void Own(lua_State* L, int widget, const char* name) {      // rawget
	lua_pushstring(L, name);
	lua_rawget(L, widget);
}

// ---- the widgets ----
void DropLists(lua_State* L) {
	lua_newtable(L);
	lua_rawseti(L, LUA_REGISTRYINDEX, state.lists);
}
int LUpdateCallIns(lua_State* L) {
	DropLists(L);
	return 0;
}
void Remove(lua_State* L, int widget) {
	Ref(L, state.widgets);
	const int list = lua_gettop(L), count = static_cast<int>(lua_objlen(L, list));
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, list, i);
		const bool found = lua_rawequal(L, -1, widget) != 0;
		lua_pop(L, 1);
		if (!found) continue;
		for (int k = i; k <= count; ++k) {
			lua_rawgeti(L, list, k + 1);
			lua_rawseti(L, list, k);
		}
		DropLists(L);
		break;
	}
	lua_settop(L, list - 1);
}
int LRemoveWidget(lua_State* L) {                           // widgetHandler:RemoveWidget(widget)
	lua_settop(L, 2);                                       // DESIGN: the handler and the widget
	Remove(L, 2);                                           // DESIGN: the widget
	return 0;
}
void Adopt(lua_State* L) {                                  // the widget on the top, taken; nil: nothing
	if (lua_istable(L, -1)) {
		const int widget = lua_gettop(L);
		Ref(L, state.widgets);
		lua_pushvalue(L, widget);
		lua_rawseti(L, -2, static_cast<int>(lua_objlen(L, -2)) + 1);
		lua_settop(L, widget);
		DropLists(L);
	}
	lua_pop(L, 1);
}
void Sort(lua_State* L) {                                   // by layer, in the order they came
	Ref(L, state.widgets);
	const int list = lua_gettop(L), count = static_cast<int>(lua_objlen(L, list));
	std::vector<std::pair<float, int>> order;
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, list, i);
		lua_getfield(L, -1, "layer");
		order.emplace_back(static_cast<float>(lua_tonumber(L, -1)), i);
		lua_pop(L, 2);                                      // DESIGN: the layer and the widget
	}
	std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
	lua_newtable(L);
	for (int i = 0; i < count; ++i) {
		lua_rawgeti(L, list, order[i].second);
		lua_rawseti(L, list + 1, i + 1);
	}
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, list + 1, i);
		lua_rawseti(L, list, i);
	}
	lua_settop(L, list - 1);
}
// the widgets that have the call-in, in layer order, on the top: never changed in place, so a widget removed during a call is still
// called once in it
void List(lua_State* L, const char* name) {
	Ref(L, state.lists);
	lua_getfield(L, -1, name);
	if (lua_istable(L, -1)) return lua_remove(L, -2);       // DESIGN: the lists
	lua_pop(L, 1);
	lua_newtable(L);
	const int out = lua_gettop(L);
	Ref(L, state.widgets);
	for (int i = 1; i <= static_cast<int>(lua_objlen(L, out + 1)); ++i) {
		lua_rawgeti(L, out + 1, i);
		Own(L, lua_gettop(L), name);
		const bool has = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (has) lua_rawseti(L, out, static_cast<int>(lua_objlen(L, out)) + 1);
		else lua_pop(L, 1);
	}
	lua_settop(L, out);
	lua_pushvalue(L, out);
	lua_setfield(L, out - 1, name);
	lua_remove(L, out - 1);
}

// ---- calls ----
void Failed(lua_State* L, int widget, const char* name, const std::string& error) {
	const int top = lua_gettop(L);
	const auto who = HudGlue::Text(L, widget, "name");
	Ref(L, state.spring);
	lua_getfield(L, -1, "Log");
	lua_pushstring(L, "LuaUI");
	Global(L, {"LOG", "ERROR"});
	HudGlue::Push(L, "widget " + who + ": error in " + name + ": " + error + "; widget removed");
	lua_call(L, 3, 0);                                      // DESIGN: section, level, text
	Own(L, widget, "Shutdown");
	if (lua_isfunction(L, -1) && std::string_view(name) != "Shutdown") {
		lua_pushvalue(L, widget);
		lua_pcall(L, 1, 0, 0);
	}
	lua_settop(L, top);
	Remove(L, widget);
}
// "HUD::<widget>::<call-in>" for the profiler; the reports split at spaces, so a name has none
std::string TimerName(lua_State* L, int widget, const char* name) {
	auto text = "HUD::" + HudGlue::Text(L, widget, "name") + "::" + name;
	std::replace(text.begin(), text.end(), ' ', '_');
	return text;
}
// the widget's own method with the arguments from `first`, `count` of them: one result on the top; false (nothing): none or it failed
bool Call(lua_State* L, int widget, const char* name, int first, int count) {
	luaL_checkstack(L, count + LUA_MINSTACK, "widget call");
	Own(L, widget, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, widget);
	for (int i = 0; i < count; ++i) lua_pushvalue(L, first + i);
	int failed = 0;
	{
		Prof::ScopeTimer timer;
		if (Prof::Recording()) timer.Start(TimerName(L, widget, name).c_str());
		failed = lua_pcall(L, count + 1, 1, 0);
	}
	if (failed == 0) return true;
	const char* text = lua_tostring(L, -1);
	const std::string error = text == nullptr ? "(no text)" : text;
	lua_pop(L, 1);
	Failed(L, widget, name, error);
	return false;
}
// to each widget of the call-in until `stop` takes a result, which stays on the top: the widget's place then, else 0
template<typename Stop> int Each(lua_State* L, const char* name, int count, bool devOnly, Stop stop) {
	List(L, name);
	const int list = lua_gettop(L), size = static_cast<int>(lua_objlen(L, list));
	for (int i = 1; i <= size; ++i) {
		lua_rawgeti(L, list, i);
		const int widget = lua_gettop(L);
		if (devOnly) {
			lua_getfield(L, widget, "dev");
			const bool dev = lua_toboolean(L, -1) != 0;
			lua_settop(L, dev ? widget : list);
			if (!dev) continue;
		}
		if (Call(L, widget, name, 1, count) && stop()) return widget;
		lua_settop(L, list);
	}
	return 0;
}
const auto NEVER = [] { return false; };

int LForward(lua_State* L) {                                // upvalues: the call-in's name, its mode
	const char* name = lua_tostring(L, lua_upvalueindex(1));
	const auto mode = static_cast<Mode>(lua_tointeger(L, lua_upvalueindex(2)));
	const int count = lua_gettop(L);
	if (mode == UNIT && count > 0 && HudUnits::KnownFake(static_cast<int>(lua_tonumber(L, 1)))) return 0;
	if (mode == UNTIL_TRUE || mode == WHEEL) {
		if (mode == WHEEL && Core::HudHost::EmptyWheel(lua_type(L, 2) == LUA_TNUMBER, lua_tonumber(L, 2))) {
			lua_pushboolean(L, true);  // consume before chat, map, startup glide and native fallback
			return 1;
		}
		const bool taken = Each(L, name, count, false, [&] { return lua_toboolean(L, -1) != 0; }) != 0;
		if (!taken) lua_pushboolean(L, false);
		return 1;
	}
	if (mode == FIRST) return Each(L, name, count, false, [&] { return !lua_isnil(L, -1); }) == 0 ? 0 : 1;
	Each(L, name, count, mode == DEV, NEVER);
	return 0;
}
void SetForward(lua_State* L, const char* name, Mode mode) {
	lua_pushstring(L, name);
	lua_pushinteger(L, mode);
	lua_pushcclosure(L, LForward, 2);                       // DESIGN: upvalues
	lua_setglobal(L, name);
}

// the engine has no selection call-in: SelectionChanged(selected) is raised here, once per real change, before the frame's Updates.
// A fake the engine selected (of the own army) is dropped at once.
void Selection(lua_State* L) {
	const int top = lua_gettop(L);
	Ref(L, state.spring);
	Field(L, "GetSelectedUnits");
	lua_call(L, 0, 1);
	auto now = HudGlue::Ids(L, lua_gettop(L));
	const auto all = now.size();
	std::erase_if(now, [](int id) { return !HudUnits::Valid(id) || HudUnits::KnownFake(id); });
	lua_settop(L, top);
	if (now.size() != all) HudUnits::Select(L, now);
	if (Core::HudSelect::SelectionWaits(HudUnits::PressHeld(), HudUnits::Mouse().left)) return;   // told next frame, as HudSelect left it
	auto sorted = now;
	std::sort(sorted.begin(), sorted.end());
	if (sorted == state.selected) return;
	state.selected = std::move(sorted);
	HudGlue::PushIds(L, now);
	lua_insert(L, 1);                                       // as the forwarded argument
	Each(L, "SelectionChanged", 1, false, NEVER);
	lua_remove(L, 1);
	lua_settop(L, top);
}
int LUpdate(lua_State* L) {
	const int count = lua_gettop(L);
	Selection(L);
	// Deliver after the engine finishes rebuilding the command indices, never
	// re-enter Lua from LayoutIcons (which can itself be called by a widget).
	if (state.commandsChanged) {
		state.commandsChanged = false;
		Each(L, "CommandsChanged", 0, false, NEVER);
	}
	Each(L, "Update", count, false, NEVER);
	return 0;
}
int LKeyPress(lua_State* L) {                               // key, modifiers, ...: a panel's door names "keyMods.shift" to take it
	const int count = lua_gettop(L);
	if (count > 1) {
		Ref(L, state.wg);
		lua_pushvalue(L, 2);                                // DESIGN: the modifiers
		lua_setfield(L, -2, "keyMods");
		lua_settop(L, count);
	}
	const bool taken = Each(L, "KeyPress", count, false, [&] { return lua_toboolean(L, -1) != 0; }) != 0;
	lua_pushboolean(L, taken);
	return 1;
}
int LAllowQuit(lua_State* L) {                              // any widget answering false holds a window close
	lua_settop(L, 0);
	bool allow = true;
	Each(L, "AllowQuit", 0, false, [&] {
		if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) allow = false;
		return false;
	});
	lua_pushboolean(L, allow);
	return 1;
}
// the widget that takes a press also gets the moves and the release that follow it
void SetOwner(lua_State* L, int widget) {                   // 0: none
	if (widget == 0) lua_pushnil(L);
	else lua_pushvalue(L, widget);
	lua_rawseti(L, LUA_REGISTRYINDEX, state.mouseOwner);
}
int LMousePress(lua_State* L) {
	const int count = lua_gettop(L);
	const int widget = Each(L, "MousePress", count, false, [&] { return lua_toboolean(L, -1) != 0; });
	if (widget != 0) SetOwner(L, widget);
	lua_pushboolean(L, widget != 0);
	return 1;
}
int LMouseMove(lua_State* L) {
	const int count = lua_gettop(L);
	Ref(L, state.mouseOwner);
	return lua_istable(L, -1) && Call(L, count + 1, "MouseMove", 1, count) ? 1 : 0;
}
int LMouseRelease(lua_State* L) {
	const int count = lua_gettop(L);
	Ref(L, state.mouseOwner);
	SetOwner(L, 0);
	if (lua_istable(L, count + 1) && Call(L, count + 1, "MouseRelease", 1, count) && !lua_isnil(L, -1)) return 1;
	lua_pushinteger(L, -1);                                 // DESIGN: no order
	return 1;
}
int LShutdown(lua_State* L) {
	lua_settop(L, 0);
	Each(L, "Shutdown", 0, false, NEVER);
	return 0;
}

// ---- the start ----
constexpr const char* DRAW[] = {"DrawScreen", "DrawScreenEffects", "DrawScreenPost", "DrawGenesis", "DrawWorld", "DrawWorldPreUnit", "DrawPreDecals", "DrawInMiniMap"};

std::set<std::string> Words(const std::string& list) {
	std::set<std::string> out;
	std::string word;
	for (const char c: list + " ") {
		if (c != ',' && std::isspace(static_cast<unsigned char>(c)) == 0) word += c;
		else if (!word.empty()) out.insert(std::exchange(word, {}));
	}
	return out;
}
// test only: mod option luaui_only (widget file names, comma-separated) keeps just those; the terrain look test keeps the icons
std::optional<std::set<std::string>> Only() {
	auto list = M::ModOption("luaui_only");
	if (list.empty() && M::ModOption("map_look") == "1") list = "kt1_icons_bridge";
	if (list.empty()) return std::nullopt;
	auto out = Words(list);
	if (out.erase("icon_lex") != 0) out.insert("kt1_icons_bridge");   // the old name in run manifests
	return out;
}
void PushOnly(lua_State* L, const std::optional<std::set<std::string>>& only) {
	if (!only) return lua_pushnil(L);
	lua_newtable(L);
	for (const auto& name: *only) {
		lua_pushboolean(L, true);
		lua_setfield(L, -2, name.c_str());
	}
}
void Fonts(lua_State* L) {                                  // the engine's sans font (GPL with font exception), every family's fallback
	const int top = lua_gettop(L);
	Global(L, {"RmlUi", "LoadFontFace"});
	if (lua_isfunction(L, -1)) {
		lua_pushstring(L, "fonts/FreeSansBold.otf");        // PLACEHOLDER (UI-BUILD-NOTES 6): the art pass chooses
		lua_pushboolean(L, true);
		lua_call(L, 2, 0);                                  // DESIGN: the file, a fallback
	}
	Global(L, {"RmlUi", "SetMouseCursorAlias"});
	if (lua_isfunction(L, -1)) {
		lua_pushstring(L, "default");
		lua_pushstring(L, "cursornormal");
		lua_call(L, 2, 0);                                  // DESIGN: the alias, the cursor
	}
	lua_settop(L, top);
}
void Stamp(lua_State* L) {                                  // what names the build in a crash report's infolog (tools/release/build_stamp.py reads it)
	const int top = lua_gettop(L);
	Global(L, {"Engine", "versionFull"});
	const std::string engine = lua_isstring(L, -1) ? lua_tostring(L, -1) : "?";
	lua_settop(L, top);
	const auto build = Front::Facts::Build();
	auto game = build.describe.empty() ? std::string("unknown") : build.describe;
	std::erase_if(game, [](unsigned char c) { return std::isspace(c) != 0; });
	LOG("[BUILD] game=%s engine=%s", game.c_str(), engine.c_str());
	if (build.pin.empty() || build.pin == engine) return;
	LOG("[BUILD] WARNING this engine (%s) is not the one the package was made for (%s)", engine.c_str(), build.pin.c_str());
}
void Globals(lua_State* L) {
	lua_pushstring(L, "LuaUI/");
	lua_setglobal(L, "LUAUI_DIRNAME");
	lua_newtable(L);
	state.wg = Keep(L, -1);
	lua_setglobal(L, "WG");
	lua_getglobal(L, "Spring");
	state.spring = Keep(L, -1);
	lua_pop(L, 1);
	lua_newtable(L);
	state.widgets = Keep(L, -1);
	lua_newtable(L);
	state.lists = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	state.mouseOwner = luaL_ref(L, LUA_REGISTRYINDEX);
	SetOwner(L, 0);
	HudCore::PushTable(L, {{"RemoveWidget", LRemoveWidget}, {"UpdateCallIns", LUpdateCallIns}});
	lua_insert(L, -2);                                      // DESIGN: the handler under the widgets
	lua_setfield(L, -2, "widgets");
	lua_setglobal(L, "widgetHandler");
}
void Dev(lua_State* L) {                                    // the development build's part, when it is there
	constexpr const char* FILE = "LuaUI/dev_main.lua";
	state.dev = LUA_NOREF;
	if (M::ModOption("luaui_lite") == "1" || !HudUnits::FileExists(FILE)) return;
	if (LuaGate::Decide().hudNative) { LOG("[KT1] LuaUI: %s not loaded (kt1_hud_native, player's game)", FILE); return; }
	Global(L, {"VFS", "Include"});
	lua_pushstring(L, FILE);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		LOG_L(L_ERROR, "[LuaUI] %s: %s", FILE, lua_tostring(L, -1));
	} else if (lua_istable(L, -1)) state.dev = Keep(L, -1);
	lua_pop(L, 1);
}
void Stand(lua_State* L, std::initializer_list<const char*> maker) {   // the stand-in widget Spring.KT1.<maker>(WG, Spring) makes
	const int top = lua_gettop(L);
	Ref(L, state.spring);
	Field(L, "KT1");
	for (const char* name: maker) Field(L, name);
	if (lua_isfunction(L, -1)) {
		Ref(L, state.wg);
		Ref(L, state.spring);
		lua_call(L, 2, 1);                                  // DESIGN: WG, Spring
		Adopt(L);
	} else {
		std::string name = "Spring.KT1";
		for (const char* part: maker) name += std::string(".") + part;
		LOG_L(L_ERROR, "[HUD] %s is missing: this engine has no such part of the HUD", name.c_str());
	}
	lua_settop(L, top);
}
void AdoptAll(lua_State* L) {                               // the list on the top, taken
	const int list = lua_gettop(L);
	for (int i = 1; lua_istable(L, list) && i <= static_cast<int>(lua_objlen(L, list)); ++i) {
		lua_rawgeti(L, list, i);
		Adopt(L);
	}
	lua_settop(L, list - 1);
}
void Widgets(lua_State* L) {
	constexpr const char* DATA = "LuaUI/lib/hud_native_data.lua";   // until the last "lua" door is native
	const auto only = Only();
	const auto wanted = [&](const char* name) { return !only || only->contains(name); };
	const int top = lua_gettop(L);
	Ref(L, state.spring);
	Field(L, "KT1");
	Field(L, "HudInput");
	Field(L, "T");
	Ref(L, state.wg);
	lua_insert(L, -2);                                      // DESIGN: WG under the text lookup
	lua_setfield(L, -2, "T");
	lua_settop(L, top);
	if (wanted("ui_input")) Stand(L, {"HudInput", "Actions"});
	if (wanted("hud_quit")) Stand(L, {"HudInput", "Quit"});
	if (wanted("hud_core")) Stand(L, {"HudHost", "Core"});
	if (wanted("kt1_icons_bridge")) Stand(L, {"HudHost", "Icons"});
	if (wanted("ui_save_state")) Stand(L, {"HudHost", "SaveState"});
	if (state.dev != LUA_NOREF) {
		Ref(L, state.dev);
		Field(L, "Load");
		PushOnly(L, only);
		lua_call(L, 1, 1);
		AdoptAll(L);
	}
	Ref(L, state.spring);
	Field(L, "KT1");
	Field(L, "HudHost");
	Field(L, "Widgets");
	if (lua_isfunction(L, -1)) {
		Ref(L, state.wg);
		Ref(L, state.spring);
		if (HudUnits::FileExists(DATA) && !LuaGate::Decide().hudNative) {   // kt1_hud_native: never read (the file left the game 2026-12-03)
			Global(L, {"VFS", "Include"});
			lua_pushstring(L, DATA);
			lua_call(L, 1, 1);
		} else lua_newtable(L);
		PushOnly(L, only);
		lua_call(L, 4, 1);                                  // DESIGN: WG, Spring, the data, the set
		AdoptAll(L);
	}
	lua_settop(L, top);
}
void Initialize(lua_State* L) {
	Sort(L);
	lua_settop(L, 0);
	Each(L, "Initialize", 0, false, NEVER);
	lua_settop(L, 0);
	Ref(L, state.widgets);
	LOG("[LuaUI] %d widget(s) active", static_cast<int>(lua_objlen(L, 1)));
	lua_settop(L, 0);
}
// a headless engine draws nothing anyone sees: the draw call-ins then reach only test widgets (some drive their logic from DrawScreen),
// and one that none of them has is not defined at all. Mod option headless_draw=1 keeps them all.
void Headless(lua_State* L) {
	Global(L, {"gl", "CreateShader"});
	const bool seen = !lua_isnil(L, -1) || M::ModOption("headless_draw") == "1";
	lua_settop(L, 0);
	if (seen) return;
	std::string kept;
	for (const char* name: DRAW) {
		bool any = false;
		List(L, name);
		for (int i = 1; i <= static_cast<int>(lua_objlen(L, 1)) && !any; ++i) {
			lua_rawgeti(L, 1, i);
			lua_getfield(L, -1, "dev");
			any = lua_toboolean(L, -1) != 0;
			lua_settop(L, 1);
		}
		lua_settop(L, 0);
		if (any) {
			SetForward(L, name, DEV);
			kept += (kept.empty() ? "" : " ") + std::string(name);
			continue;
		}
		lua_pushnil(L);
		lua_setglobal(L, name);
	}
	LOG("[HEADLESS] LuaUI draw call-ins off (dev_* widgets keep: %s)", kept.empty() ? "none" : kept.c_str());
}
void CallIns(lua_State* L) {
	for (const char* name: DRAW) SetForward(L, name, ALL);
	for (const char* name: {"GameFrame", "ViewResize", "GameStart", "GameOver", "GamePaused", "TeamDied", "TeamChanged", "PlayerChanged", "PlayerAdded", "PlayerRemoved",
		"FeatureCreated", "FeatureDestroyed", "CommandsChanged", "SelectionChanged", "RecvLuaMsg", "AddConsoleLine", "MapDrawCmd"}) SetForward(L, name, ALL);
	for (const char* name: {"UnitCreated", "UnitFinished", "UnitFromFactory", "UnitDestroyed", "UnitIdle", "UnitCommand", "UnitCmdDone", "UnitDamaged", "UnitGiven", "UnitTaken",
		"UnitEnteredLos", "UnitLeftLos", "UnitEnteredRadar", "UnitLeftRadar", "UnitLoaded", "UnitUnloaded", "UnitExperience"}) SetForward(L, name, UNIT);
	for (const char* name: {"KeyRelease", "TextInput", "CommandNotify", "IsAbove"}) SetForward(L, name, UNTIL_TRUE);
	SetForward(L, "MouseWheel", WHEEL);
	SetForward(L, "DefaultCommand", FIRST);
	for (const auto& [name, fn]: {std::pair<const char*, lua_CFunction>{"Update", LUpdate}, {"KeyPress", LKeyPress}, {"AllowQuit", LAllowQuit}, {"MousePress", LMousePress},
		{"MouseMove", LMouseMove}, {"MouseRelease", LMouseRelease}, {"Shutdown", LShutdown}}) {
		lua_pushcfunction(L, fn);
		lua_setglobal(L, name);
	}
}

} // namespace

void CommandsChanged() { state.commandsChanged = true; }

int LMain(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return 0;
	lua_settop(L, 0);
	state = {};
	Globals(L);
	Fonts(L);
	Stamp(L);
	Dev(L);
	lua_settop(L, 0);
	Widgets(L);
	Initialize(L);
	CallIns(L);
	Headless(L);
	if (state.dev != LUA_NOREF) {
		Ref(L, state.dev);
		Field(L, "Finish");
		if (lua_isfunction(L, -1)) lua_call(L, 0, 0);
	}
	return 0;
}

} // namespace KT1::HudHandler
