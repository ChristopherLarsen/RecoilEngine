/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Glue.h"

#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudKit.h"

#include <algorithm>
#include <cctype>

namespace KT1::HudGlue {
namespace {

int wgRef = LUA_NOREF, springRef = LUA_NOREF;     // of the running LuaUI: set by Run before any function here is called

// the Stop tile: one Stop rule for every unit (hud_queueedit.lua)
int LOrdersStop(lua_State* L) {
	PushIds(L, Selection(L));
	Wg(L, "hudQueueEdit");
	const bool some = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (some) {
		CallWg(L, "hudQueueEdit.Stop", 1, 0);
		return 0;
	}
	lua_pushinteger(L, HudUnits::CMD_STOP_ID);
	lua_newtable(L);
	lua_pushinteger(L, 0);
	CallSpring(L, "GiveOrderToUnitArray", 4, 0);   // DESIGN: units, id, parameters, options
	return 0;
}
void Orders(lua_State* L) {
	Own(L, "hudOrders");
	lua_pushcfunction(L, LOrdersStop);
	lua_setfield(L, -2, "Stop");
}

int LKey(lua_State* L) {                           // an action's first key in capitals
	lua_settop(L, 1);
	std::string key;
	if (CallWg(L, "actions.Keys", 1, 1) && lua_istable(L, -1)) {
		lua_rawgeti(L, -1, 1);
		if (lua_isstring(L, -1)) key = lua_tostring(L, -1);
	}
	std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
	Push(L, key);
	return 1;
}
void UnitPanel(lua_State* L) {
	lua_getfield(L, BRIDGE, "asks");
	lua_pushcfunction(L, LKey);
	lua_setfield(L, -2, "key");
}
void UnitPanelBands(lua_State* L) {
	constexpr int SEGMENTS = 18;                   // DESIGN: tools/ui/hudstyle/gen_hud_skin.py, the read-out bands' segments
	lua_pushinteger(L, SEGMENTS);
	Send(L, "HudUnitPanel", "segments", 1);
}

int LDetailTarget(lua_State* L) {                  // the hovered unit, else the first selected
	lua_settop(L, 0);
	if (CallWg(L, "hudCursor.Hover", 0, 2) && lua_isstring(L, 1) && lua_toboolean(L, 2) && std::string(lua_tostring(L, 1)) == "unit") return 1;   // DESIGN: kind and id
	const auto selected = Selection(L);
	if (selected.empty()) return 0;
	lua_pushinteger(L, selected.front());
	return 1;
}
void UnitDetail(lua_State* L) {
	NewTable(L, {{"Target", LDetailTarget}});
	SetWg(L, "hudUnitDetail");
}

// captions: every voice line the sound manager plays arrives with its text and length
int LVoice(lua_State* L) {
	lua_settop(L, 1);
	const bool some = lua_istable(L, 1);
	for (const char* field: {"speaker", "text", "seconds"}) {
		if (some) lua_getfield(L, 1, field);
		else lua_pushnil(L);
	}
	if (lua_isnumber(L, -1)) lua_pushnumber(L, lua_tonumber(L, -1));
	else lua_pushnil(L);
	lua_remove(L, -2);                             // DESIGN: the raw seconds
	Send(L, "HudAccess", "voice", 3);              // DESIGN: speaker, text, seconds
	return 0;
}
int LListen(lua_State* L) {                        // upvalue: registered
	if (lua_toboolean(L, lua_upvalueindex(1))) return 0;
	Wg(L, "sound.OnVoice");
	if (!lua_isfunction(L, -1)) return 0;
	lua_pushboolean(L, true);
	lua_replace(L, lua_upvalueindex(1));
	lua_pushcfunction(L, LVoice);
	lua_call(L, 1, 0);
	return 0;
}
void Access(lua_State* L) {
	lua_newtable(L);
	lua_pushboolean(L, false);
	lua_pushcclosure(L, LListen, 1);
	lua_setfield(L, -2, "Listen");
	SetWg(L, "hudAccess");
}

} // namespace

void Wg(lua_State* L, const char* path) {
	lua_rawgeti(L, LUA_REGISTRYINDEX, wgRef);
	const std::string_view all(path);
	for (size_t from = 0; from <= all.size();) {
		const auto dot = std::min(all.find('.', from), all.size());
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return;
		}
		lua_pushlstring(L, path + from, dot - from);
		lua_gettable(L, -2);
		lua_remove(L, -2);                         // DESIGN: the owner under the value
		from = dot + 1;
	}
}
void Spring(lua_State* L, const char* name) {
	lua_rawgeti(L, LUA_REGISTRYINDEX, springRef);
	lua_getfield(L, -1, name);
	lua_remove(L, -2);                             // DESIGN: Spring under the function
}
bool CallWg(lua_State* L, const char* path, int count, int results) {
	lua_checkstack(L, LUA_MINSTACK);
	Wg(L, path);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, count + 1);
		return false;
	}
	lua_insert(L, -count - 1);
	lua_call(L, count, results);
	return true;
}
void CallSpring(lua_State* L, const char* name, int count, int results) {
	lua_checkstack(L, LUA_MINSTACK);
	Spring(L, name);
	lua_insert(L, -count - 1);
	lua_call(L, count, results);
}
int Send(lua_State* L, const char* panel, const char* event, int count) {
	const int results = HudDriver::Send(L, panel, event, count);
	const bool on = results > 0 && lua_toboolean(L, -results);
	return on ? results - 1 : -1;
}
int NewTable(lua_State* L, Functions list) {
	lua_newtable(L);
	for (const auto& [name, fn]: list) {
		lua_pushcfunction(L, fn);
		lua_setfield(L, -2, name);
	}
	return lua_gettop(L);
}
void SetWg(lua_State* L, const char* name) {
	lua_rawgeti(L, LUA_REGISTRYINDEX, wgRef);
	lua_insert(L, -2);                             // DESIGN: WG under the table
	lua_setfield(L, -2, name);
	lua_pop(L, 1);
}
void Own(lua_State* L, const char* name) {
	Wg(L, name);
	if (lua_istable(L, -1)) return;
	lua_pop(L, 1);
	lua_newtable(L);
	lua_pushvalue(L, -1);
	SetWg(L, name);
}
std::vector<int> Ids(lua_State* L, int table) {
	std::vector<int> out;
	for (int i = 1; lua_istable(L, table); ++i) {
		lua_rawgeti(L, table, i);
		if (!lua_isnumber(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		out.push_back(static_cast<int>(lua_tonumber(L, -1)));
		lua_pop(L, 1);
	}
	return out;
}
void PushIds(lua_State* L, const std::vector<int>& ids) {
	lua_createtable(L, static_cast<int>(ids.size()), 0);
	for (size_t i = 0; i < ids.size(); ++i) {
		lua_pushinteger(L, ids[i]);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
}
std::vector<int> Selection(lua_State* L) {
	if (!CallWg(L, "hud.Selection", 0, 1)) return {};
	auto out = Ids(L, lua_gettop(L));
	lua_pop(L, 1);
	return out;
}
void Push(lua_State* L, const std::string& text) { lua_pushlstring(L, text.data(), text.size()); }
void Push(lua_State* L, const Data::Node& n) {
	using Kind = Data::Node::Kind;
	lua_checkstack(L, LUA_MINSTACK);
	switch (n.kind) {
		case Kind::Null: lua_pushnil(L); break;
		case Kind::Bool: lua_pushboolean(L, n.boolean); break;
		case Kind::Number: {
			float v = 0.0f;
			Data::ReadNumber(n.text, v);
			lua_pushnumber(L, v);
			break;
		}
		case Kind::String: Push(L, n.text); break;
		case Kind::List:
		case Kind::Object:
			lua_newtable(L);
			for (size_t i = 0; i < n.items.size(); ++i) {
				Push(L, n.items[i]);
				if (n.kind == Kind::List) lua_rawseti(L, -2, static_cast<int>(i) + 1);
				else lua_setfield(L, -2, n.keys[i].c_str());
			}
			break;
	}
}
std::string Text(lua_State* L, int table, const char* field) {
	lua_getfield(L, table, field);
	const std::string out = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	return out;
}
void SetText(lua_State* L, const char* field, const std::string& text) {
	if (text.empty()) lua_pushnil(L);
	else Push(L, text);
	lua_setfield(L, -2, field);
}
void SaveState(lua_State* L, const char* name, lua_CFunction save, lua_CFunction load) {
	lua_pushstring(L, name);
	lua_pushcfunction(L, save);
	lua_pushcfunction(L, load);
	CallWg(L, "saveState.Register", 3, 0);         // DESIGN: the name and the two functions
}

// the tutorial's step survives a save and load (ui_save_state.lua)
int LTutorialSave(lua_State* L) {
	lua_settop(L, 0);
	if (Send(L, "HudTutorial", "save", 0) < 1) lua_newtable(L);
	return 1;
}
int LTutorialLoad(lua_State* L) {
	lua_settop(L, 1);
	Send(L, "HudTutorial", "load", 1);
	return 0;
}
void Tutorial(lua_State* L) { SaveState(L, "tut_ui", LTutorialSave, LTutorialLoad); }

// harness clips (clip_at): another widget's "quitforce" waits until the clip is written
int LCaptureSend(lua_State* L) {                   // upvalue: Spring.SendCommands
	const int count = lua_gettop(L);
	for (int i = 1; i <= count; ++i) {
		if (lua_type(L, i) != LUA_TSTRING || !Core::HudKit::Lower(lua_tostring(L, i)).starts_with("quit")) continue;
		const int n = Send(L, "HudCapture", "quit", 0);
		const bool held = n > 0 && lua_toboolean(L, -1) != 0;
		lua_settop(L, count);
		if (held) return 0;
		break;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	lua_call(L, count, 0);
	return 0;
}
void Capture(lua_State* L) {
	lua_getfield(L, SPRING, "SendCommands");
	lua_pushcclosure(L, LCaptureSend, 1);
	lua_setfield(L, SPRING, "SendCommands");
}

bool Run(lua_State* L, const std::string& door) {
	using Fn = void (*)(lua_State*);
	static constexpr std::pair<const char*, Fn> ALL[] = {
		{"orders", Orders}, {"unitpanel", UnitPanel}, {"unitpanelbands", UnitPanelBands}, {"unitdetail", UnitDetail}, {"access", Access},
		{"select", Select}, {"build", Build}, {"chat", Chat}, {"infocard", InfoCard}, {"templates", Templates}, {"templatelists", TemplateLists},
		{"placement", Placement}, {"tutorial", Tutorial}, {"capturequit", Capture},
		{"economy", Economy}, {"session", Session}, {"score", Score}, {"specbar", Specbar}, {"help", UnitValues}, {"buildtables", BuildTables},
		{"rangefilters", RangeFilters}, {"rangelooks", RangeLooks}, {"buildkeys", BuildKeys}, {"buildkeytables", BuildKeyTables},
		{"sound", Sound}, {"strategic", Strategic}, {"options", Options}, {"optionrows", OptionRows}, {"orderlines", OrderLines},
		{"confirm", Confirm}, {"commandunit", CommandUnit}, {"minimapalerts", MinimapAlerts}, {"formation", Formation}, {"view", View}, {"camera", Camera},
		{"frontgame", FrontGame}, {"frontmenu", FrontMenu}};
	const auto found = std::find_if(std::begin(ALL), std::end(ALL), [&](const auto& f) { return door == f.first; });
	if (found == std::end(ALL)) return false;
	const int top = lua_gettop(L);                 // the bridge, WG and Spring are on the top: a door function's 1, 2 and 3
	lua_checkstack(L, LUA_MINSTACK);
	const auto keep = [&](int& ref, int place) {   // once a LuaUI; a reference of an ended one is another value here
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
		const bool known = lua_rawequal(L, -1, top - SPRING + place) != 0;
		lua_pop(L, 1);
		if (known) return;
		lua_pushvalue(L, top - SPRING + place);
		ref = luaL_ref(L, LUA_REGISTRYINDEX);
	};
	keep(wgRef, WG);
	keep(springRef, SPRING);
	lua_pushlightuserdata(L, reinterpret_cast<void*>(found->second));
	lua_pushcclosure(L, [](lua_State* l) {
		reinterpret_cast<Fn>(lua_touserdata(l, lua_upvalueindex(1)))(l);
		return 0;
	}, 1);
	lua_insert(L, top - SPRING + 1);
	lua_call(L, SPRING, 0);
	return true;
}

} // namespace KT1::HudGlue
