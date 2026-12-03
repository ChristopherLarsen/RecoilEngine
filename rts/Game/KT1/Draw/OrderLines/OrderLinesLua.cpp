/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines: OrderLinesLua.h.

#include "OrderLinesLua.h"

#include <array>

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace OrderLinesLua {
namespace {

namespace OG = Core::OrderGeom;

LuaNumber Num(lua_State* L, int t, const char* k, LuaNumber d) {
	lua_getfield(L, t, k);
	const LuaNumber v = lua_isnumber(L, -1) ? static_cast<LuaNumber>(lua_tonumber(L, -1)) : d;
	lua_pop(L, 1);
	return v;
}
LuaNumber At(lua_State* L, int t, int i, LuaNumber d) {
	lua_rawgeti(L, t, i);
	const LuaNumber v = lua_isnumber(L, -1) ? static_cast<LuaNumber>(lua_tonumber(L, -1)) : d;
	lua_pop(L, 1);
	return v;
}
// { r, g, b } at the top of the stack
bool Rgb3(lua_State* L, std::array<float, 3>& out) {
	if (!lua_istable(L, -1)) return false;
	const int t = lua_gettop(L);
	for (int i = 0; i < 3; ++i) out[i] = At(L, t, i + 1, 0.0f);   // DESIGN: the Lua table layout (indices)
	return true;
}

} // namespace

void ReadAckValues(lua_State* L, int idx, OG::AckValues& v) {
	lua_getfield(L, idx, "scale");
	if (lua_istable(L, -1)) { const int t = lua_gettop(L); v.scaleNear = Num(L, t, "near", v.scaleNear); v.scaleMid = Num(L, t, "mid", v.scaleMid); v.scaleFar = Num(L, t, "far", v.scaleFar); }
	lua_pop(L, 1);
	lua_getfield(L, idx, "move");
	if (lua_istable(L, -1)) {
		const int t = lua_gettop(L);
		v.moveGone = Num(L, t, "gone", v.moveGone);
		v.moveNear = Num(L, t, "near", v.moveNear); v.moveMid = Num(L, t, "mid", v.moveMid); v.moveFar = Num(L, t, "far", v.moveFar);
		lua_getfield(L, t, "rgb");
		if (!Rgb3(L, v.moveRgb)) v.moveRgb = {185, 170, 230};   // DESIGN: the Lua's lavender where the move mark has no colour
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_getfield(L, idx, "kinds");
	if (lua_istable(L, -1)) {
		const int t = lua_gettop(L);
		for (lua_pushnil(L); lua_next(L, t) != 0; lua_pop(L, 1)) {
			if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) continue;
			const OG::AckKind k = OG::AckKindOf(lua_tostring(L, -2));
			if (k == OG::AckKind::None || k == OG::AckKind::Move) continue;
			auto& e = v.kinds[static_cast<size_t>(k)];
			const int kt = lua_gettop(L);
			e.set = true;
			e.mid = Num(L, kt, "mid", 0.0f);
			e.gone = Num(L, kt, "gone", -1.0f);
			lua_getfield(L, kt, "rgb");
			e.hasRgb = Rgb3(L, e.rgb);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, idx, "timeline");
	if (lua_istable(L, -1)) { const int t = lua_gettop(L); v.defaultLife = Num(L, t, "default_life", v.defaultLife); v.endScale = Num(L, t, "end_scale", v.endScale); }
	lua_pop(L, 1);
	lua_getfield(L, idx, "clamp_px");
	if (lua_istable(L, -1)) { const int t = lua_gettop(L); v.clampLo = At(L, t, 1, v.clampLo); v.clampHi = At(L, t, 2, v.clampHi); }   // DESIGN: the Lua table layout (indices)
	lua_pop(L, 1);
	v.chevronWidth = Num(L, idx, "chevron_width", v.chevronWidth);
	v.fog = Num(L, idx, "fog", v.fog);
}

void ReadMarks(lua_State* L, int idx, std::vector<Mark>& list) {
	list.clear();
	const int n = static_cast<int>(lua_objlen(L, idx));
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, idx, i);
		if (lua_istable(L, -1)) {
			const int t = lua_gettop(L);
			Mark m;
			m.x = At(L, t, 1, 0.0f); m.y = At(L, t, 2, 0.0f); m.z = At(L, t, 3, 0.0f);   // DESIGN: the Lua table layout (indices)
			lua_rawgeti(L, t, 4);   // DESIGN: the Lua table layout (indices)
			m.kind = lua_isstring(L, -1) ? OG::AckKindOf(lua_tostring(L, -1)) : OG::AckKind::None;
			lua_pop(L, 1);
			m.alpha = At(L, t, 5, 0.0f); m.scale = At(L, t, 6, 1.0f); m.dx = At(L, t, 7, 0.0f); m.dz = At(L, t, 8, 0.0f);   // DESIGN: the Lua table layout (indices)
			lua_rawgeti(L, t, 9); m.hasDir = lua_toboolean(L, -1); lua_pop(L, 1);   // DESIGN: the Lua table layout (indices)
			lua_rawgeti(L, t, 10); m.inFog = lua_toboolean(L, -1); lua_pop(L, 1);   // DESIGN: the Lua table layout (indices)
			if (m.kind != OG::AckKind::None) list.push_back(m);
		}
		lua_pop(L, 1);
	}
}

} // namespace OrderLinesLua
} // namespace KT1
