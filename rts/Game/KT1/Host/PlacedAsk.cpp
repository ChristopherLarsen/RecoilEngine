/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: see PlacedAsk.h.

#include "PlacedAsk.h"

#include <cstdint>

#include "LuaInclude.h"

namespace KT1::PlacedAsk {

::Command ReadCommand(lua_State* L, int first) {
	const int id = luaL_checkint(L, first + 3);
	luaL_checktype(L, first + 4, LUA_TTABLE);
	luaL_checktype(L, first + 5, LUA_TTABLE);
	lua_getfield(L, first + 5, "coded");
	const auto options = static_cast<std::uint8_t>(luaL_checkint(L, -1));
	lua_pop(L, 1);
	::Command command(id, options);
	const int n = static_cast<int>(lua_objlen(L, first + 4));
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, first + 4, i);
		// unchecked: an order not given by Lua may hold a NaN, and an error here would answer yes for every gadget after
		command.PushParam(static_cast<float>(lua_tonumber(L, -1)));
		lua_pop(L, 1);
	}
	return command;
}

} // namespace KT1::PlacedAsk
