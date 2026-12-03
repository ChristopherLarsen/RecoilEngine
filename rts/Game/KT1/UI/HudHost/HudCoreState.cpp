/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudCoreState.h"

#include "Rendering/GlobalRendering.h"

namespace KT1::HudCore {

void PushWg(lua_State* L, std::initializer_list<const char*> path) {
	Ref(L, state->wg);
	for (const char* key: path) {
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return;
		}
		lua_getfield(L, -1, key);
		lua_remove(L, -2);               // DESIGN: the owner under the field
	}
}
bool Flag(lua_State* L, const char* field) {
	Ref(L, state->hud);
	lua_getfield(L, -1, field);
	const bool on = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);                       // DESIGN: the field and hud
	return on;
}
void SetFlag(lua_State* L, const char* field, bool on) {
	Ref(L, state->hud);
	lua_pushboolean(L, on);
	lua_setfield(L, -2, field);
	lua_pop(L, 1);
}
float Number(lua_State* L, const char* field, float def) {
	Ref(L, state->hud);
	lua_getfield(L, -1, field);
	const float value = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : def;
	lua_pop(L, 2);                       // DESIGN: the field and hud
	return value;
}
void SetNumber(lua_State* L, const char* field, float value) {
	Ref(L, state->hud);
	lua_pushnumber(L, value);
	lua_setfield(L, -2, field);
	lua_pop(L, 1);
}
HudKit::Value ProfileValue(lua_State* L, const char* key) {
	Ref(L, state->hud);
	lua_getfield(L, -1, "profile");
	HudKit::Value out;
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, key);
		if (lua_isboolean(L, -1)) out = lua_toboolean(L, -1) != 0;
		else if (lua_type(L, -1) == LUA_TNUMBER) out = static_cast<float>(lua_tonumber(L, -1));
		else if (lua_type(L, -1) == LUA_TSTRING) out = std::string(lua_tostring(L, -1));
		else if (!lua_isnil(L, -1)) out = std::make_shared<HudKit::Table>();
		lua_pop(L, 1);
	}
	lua_pop(L, 2);                       // DESIGN: the profile and hud
	return out;
}
bool ProfileFlag(lua_State* L, const char* key) {
	const auto v = ProfileValue(L, key);
	const auto* b = std::get_if<bool>(&v);
	return b == nullptr ? !std::holds_alternative<std::monostate>(v) : *b;
}
void SetProfile(lua_State* L, const char* key, const HudKit::Value& value) {
	Ref(L, state->hud);
	lua_getfield(L, -1, "profile");
	if (lua_istable(L, -1)) {
		HudKit::PushValue(L, value);
		lua_setfield(L, -2, key);
	}
	lua_pop(L, 2);                       // DESIGN: the profile and hud
}
void Emit(lua_State* L, const char* event, int count) {
	const int base = lua_gettop(L) - count;
	lua_checkstack(L, 2 * count + 8);    // DESIGN: the arguments' copies, hud, the lists and a function
	Ref(L, state->hud);
	lua_getfield(L, -1, "listeners");
	lua_getfield(L, -1, event);
	const int list = lua_gettop(L);
	for (int i = 1; lua_istable(L, list); ++i) {
		lua_rawgeti(L, list, i);
		if (lua_isnil(L, -1)) break;
		for (int a = 1; a <= count; ++a) lua_pushvalue(L, base + a);
		lua_call(L, count, 0);
	}
	lua_settop(L, base);
}
void PushSelection(lua_State* L) {
	Ref(L, state->spring);
	lua_getfield(L, -1, "GetSelectedUnits");
	lua_remove(L, -2);                   // DESIGN: Spring
	lua_call(L, 0, 1);
	if (lua_istable(L, -1)) return;
	lua_pop(L, 1);
	lua_newtable(L);
}
void ShowPart(const std::string& id, bool on) { HudKit::Class(id, "hidden", state->visibility.SetWanted(id, on)); }

float DisplayScale(lua_State* L) {
	const float test = Number(L, "displayScaleTest", 0.0f);
	if (test > 0.0f) return test;        // driver cases
	if (state->displayRead) return state->displayScale;
	const int top = lua_gettop(L);
	PushWg(L, {"display", "lib"});
	const int lib = top + 1;
	if (!lua_istable(L, lib)) {
		lua_settop(L, top);
		return 0.0f;
	}
	state->displayRead = true;
	state->displayScale = 0.0f;
	lua_getfield(L, lib, "Displays");
	if (lua_isfunction(L, -1) && lua_pcall(L, 0, 1, 0) == 0 && lua_toboolean(L, -1)) {
		const int displays = lua_gettop(L);
		lua_getfield(L, lib, "Window");
		lua_pushnil(L);
		lua_pushvalue(L, displays);
		lua_call(L, 2, 1);               // DESIGN: nothing and the displays
		const int window = lua_gettop(L);
		if (lua_istable(L, window)) {
			lua_getfield(L, window, "mode");
			const bool windowed = lua_isstring(L, -1) && std::string_view(lua_tostring(L, -1)) == "windowed";
			lua_getfield(L, lib, "Scale");
			lua_pushvalue(L, window);
			lua_pushvalue(L, displays);
			if (windowed) {
				lua_call(L, 2, 1);       // DESIGN: the window and the displays
				state->displayScale = static_cast<float>(lua_tonumber(L, -1));
			}
		}
	}
	lua_settop(L, top);
	return state->displayScale;
}
Core::HudHost::ScaleInputs ScaleInputs(lua_State* L) {
	Core::HudHost::ScaleInputs in;
	in.vsx = static_cast<float>(globalRendering->viewSizeX);
	in.vsy = static_cast<float>(globalRendering->viewSizeY);
	const auto uiscale = ProfileValue(L, "uiscale");
	if (const auto* f = std::get_if<float>(&uiscale)) in.uiscale = *f;
	in.displayScale = DisplayScale(L);
	in.ecoDp = Number(L, "ecoDp", -1.0f);
	in.layoutC = true;                   // the one in-match layout
	return in;
}

} // namespace KT1::HudCore
