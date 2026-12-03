/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a pass call-in answered by one of the rule's own Lua functions, as the gadget it replaced called it: the function gets the
// call-in's arguments the gadget handed on, in its order, and its results are the pass's.

#ifndef KT1_HOST_PASS_DOORS_H
#define KT1_HOST_PASS_DOORS_H

#include <initializer_list>
#include <string>
#include <vector>

#include "lib/lua/include/LuaInclude.h"

namespace KT1::PassDoors {

struct Door {
	const char* callin;
	lua_CFunction call;
	std::initializer_list<int> args;   // the call-in's arguments, 0 the first
};

inline int Call(lua_State* L, int first, lua_CFunction call, std::initializer_list<int> args) {
	const int top = lua_gettop(L);
	lua_pushcfunction(L, call);
	for (const int a : args) {
		if (first + a <= top) lua_pushvalue(L, first + a);
		else lua_pushnil(L);
	}
	lua_call(L, static_cast<int>(args.size()), LUA_MULTRET);
	return lua_gettop(L) - top;
}

// the door of the call-in; 0 (no answer) when there is none
inline int Answer(lua_State* L, int first, const std::string& callin, std::initializer_list<Door> doors) {
	for (const Door& d : doors)
		if (callin == d.callin) return Call(L, first, d.call, d.args);
	return 0;
}

inline std::vector<float> Numbers(lua_State* L, int t) {   // a list of numbers
	std::vector<float> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
	}
	return out;
}
inline bool Shift(lua_State* L, int t) {   // an order's options
	if (!lua_istable(L, t)) return false;
	lua_getfield(L, t, "shift");
	const bool on = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return on;
}
inline int Yes(lua_State* L, bool v) {
	lua_pushboolean(L, v);
	return 1;
}

} // namespace KT1::PassDoors

#endif
