/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines: reading the tables hud_orderlines hands over (ack_mark.lua's V, the frame's marks).

#ifndef KT1_DRAW_ORDERLINES_LUA_H
#define KT1_DRAW_ORDERLINES_LUA_H

#include <vector>

#include "Game/KT1/Core/OrderGeom/AckMark.h"

struct lua_State;

namespace KT1 {
namespace OrderLinesLua {

using Core::OrderGeom::LuaNumber;

// one acknowledgement mark of the frame: { x, y, z, kind, alpha, scale, dx, dz, hasDir, inFog }
struct Mark {
	LuaNumber x = 0, y = 0, z = 0, alpha = 0, scale = 1, dx = 0, dz = 0;
	Core::OrderGeom::AckKind kind = Core::OrderGeom::AckKind::None;
	bool hasDir = false, inFog = false;
};

// ack_mark.lua V at stack index idx (a table) into v: scale, move, kinds, clamp_px, chevron_width, fog
void ReadAckValues(lua_State* L, int idx, Core::OrderGeom::AckValues& v);
// the marks list at stack index idx; marks of no known kind are left out
void ReadMarks(lua_State* L, int idx, std::vector<Mark>& out);

} // namespace OrderLinesLua
} // namespace KT1

#endif
