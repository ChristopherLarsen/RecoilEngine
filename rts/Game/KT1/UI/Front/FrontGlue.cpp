/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What the front panels need of LuaUI (the "lua" doors, UI/HudHost/Glue.h; code/LuaUI/frontend/lib/front_glue.lua before):
//   WG.frontDo   focus(on), save(name), and for the session screens Hook(), for the menu confirmed()
//   WG.fe.Confirm(title, text, label, fn)   the front end's question, for the quit (UI/Input/InputQuit.cpp)

#include "Game/KT1/UI/HudHost/Glue.h"

namespace KT1::HudGlue {
namespace {

int yes = LUA_NOREF;                               // of the question that is open

int LBlur(lua_State* L) {                          // upvalue: the panel
	Send(L, lua_tostring(L, lua_upvalueindex(1)), "blur", 0);
	return 0;
}
int LFocus(lua_State* L) {                         // a text field has the keyboard, or lost it; upvalue: the panel
	if (lua_toboolean(L, 1)) {
		lua_newtable(L);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushcclosure(L, LBlur, 1);
		lua_setfield(L, -2, "cancel");
	} else lua_pushnil(L);
	SetWg(L, "textFocus");
	return 0;
}
int LSave(lua_State* L) {                          // with the interface's state beside the save (camera, selection, widget state)
	lua_settop(L, 1);
	lua_pushvalue(L, 1);
	if (CallWg(L, "saveState.Save", 1, 1) && lua_toboolean(L, -1)) return 0;
	lua_settop(L, 1);
	Push(L, "save " + std::string(luaL_checkstring(L, 1)) + " -y");
	CallSpring(L, "SendCommands", 1, 0);
	return 0;
}
int LRaise(lua_State* L) {                         // upvalue: the event
	lua_settop(L, 0);
	Send(L, "FrontGame", lua_tostring(L, lua_upvalueindex(1)), 0);
	return 0;
}
int LHook(lua_State* L) {                          // F10 and the HUD's Menu button, quick save, quick load and the match info, after the HUD's own
	for (const auto& [action, event]: {std::pair{"menu", "menuaction"}, {"quicksave", "quicksave"}, {"quickload", "quickload"},
		{"matchinfo", "matchinfo"}}) {
		lua_pushstring(L, action);
		lua_pushstring(L, event);
		lua_pushcclosure(L, LRaise, 1);
		CallWg(L, "actions.Register", 2, 0);       // DESIGN: the action and the function
	}
	return 0;
}
void Forget(lua_State* L) {
	luaL_unref(L, LUA_REGISTRYINDEX, yes);
	yes = LUA_NOREF;
}
int LConfirm(lua_State* L) {                       // title, text, the button's, the function of a Yes
	constexpr int ARGS = 4, SHOWN = 3;             // DESIGN: arguments, those shown
	lua_settop(L, ARGS);
	Forget(L);
	yes = luaL_ref(L, LUA_REGISTRYINDEX);
	Send(L, "FrontMenu", "confirm", SHOWN);
	return 0;
}
int LConfirmed(lua_State* L) {
	lua_rawgeti(L, LUA_REGISTRYINDEX, yes);
	Forget(L);
	if (lua_isfunction(L, -1)) lua_call(L, 0, 0);
	return 0;
}
int Do(lua_State* L, const char* panel) {          // WG.frontDo, its place
	const int table = NewTable(L, {{"save", LSave}});
	lua_pushstring(L, panel);
	lua_pushcclosure(L, LFocus, 1);
	lua_setfield(L, table, "focus");
	return table;
}

} // namespace

void FrontGame(lua_State* L) {
	const int table = Do(L, "FrontGame");
	lua_pushcfunction(L, LHook);
	lua_setfield(L, table, "Hook");
	SetWg(L, "frontDo");
}
void FrontMenu(lua_State* L) {
	const int table = Do(L, "FrontMenu");
	lua_pushcfunction(L, LConfirmed);
	lua_setfield(L, table, "confirmed");
	SetWg(L, "frontDo");
	Own(L, "fe");
	lua_pushcfunction(L, LConfirm);
	lua_setfield(L, -2, "Confirm");
}

} // namespace KT1::HudGlue
