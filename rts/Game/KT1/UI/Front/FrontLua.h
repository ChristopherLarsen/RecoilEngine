/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: values to and from Lua.

#ifndef KT1_UI_FRONT_LUA_H
#define KT1_UI_FRONT_LUA_H

#include "Game/KT1/Core/Front/LuaText.h"

struct lua_State;

namespace KT1::Front {

std::string LuaText(lua_State* L, int i);
Core::Front::Value ReadLua(lua_State* L, int i, int depth = 0);
void PushLua(lua_State* L, const Core::Front::Value& v);

} // namespace KT1::Front

#endif
