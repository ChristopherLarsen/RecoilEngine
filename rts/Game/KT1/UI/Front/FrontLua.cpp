/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontLua.h"

#include "lib/lua/include/LuaInclude.h"

namespace KT1::Front {

using Core::Front::Value;
constexpr int DEEPEST = 16;                   // DESIGN: a profile table nests a few levels

std::string LuaText(lua_State* L, int i) {
	size_t size = 0;
	const char* text = lua_isstring(L, i) ? lua_tolstring(L, i, &size) : nullptr;
	return text == nullptr ? std::string() : std::string(text, size);
}
Value ReadLua(lua_State* L, int i, int depth) {
	if (i < 0) i = lua_gettop(L) + i + 1;
	switch (lua_type(L, i)) {
		case LUA_TBOOLEAN: return Value(lua_toboolean(L, i) != 0);
		case LUA_TNUMBER: return Value::Float(static_cast<float>(lua_tonumber(L, i)));
		case LUA_TSTRING: return Value(LuaText(L, i));
		case LUA_TTABLE: break;
		default: return Value();
	}
	Value out = Value::Table();
	if (depth > DEEPEST || !lua_checkstack(L, 4)) return out;   // DESIGN: a key, a value and their copies
	for (lua_pushnil(L); lua_next(L, i) != 0; lua_pop(L, 1)) {
		const int kind = lua_type(L, -2);   // DESIGN: lua_next leaves the key here
		const Value key = kind == LUA_TNUMBER ? Value::Float(static_cast<float>(lua_tonumber(L, -2))) : kind == LUA_TSTRING ? Value(LuaText(L, -2)) : Value();   // DESIGN: the key
		if (!key.IsNil()) out.Set(key, ReadLua(L, -1, depth + 1));
	}
	return out;
}
void PushLua(lua_State* L, const Value& v) {
	switch (v.kind) {
		case Value::Kind::Nil: lua_pushnil(L); return;
		case Value::Kind::Bool: lua_pushboolean(L, v.b); return;
		case Value::Kind::Number: lua_pushnumber(L, v.n); return;
		case Value::Kind::String: lua_pushlstring(L, v.s.data(), v.s.size()); return;
		case Value::Kind::Table: break;
	}
	lua_checkstack(L, 4);   // DESIGN: a table, a key and a value
	lua_createtable(L, 0, static_cast<int>(v.entries.size()));
	for (const auto& [key, value]: v.entries) {
		PushLua(L, key);
		PushLua(L, value);
		lua_rawset(L, -3);   // DESIGN: the table is under them
	}
}

} // namespace KT1::Front
