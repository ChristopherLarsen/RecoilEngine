/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: an order as the pass host asks the rules about it without Lua (kt1orderask, Core/Move/SpeedChoices.h). It holds what the
// AllowCommand and UnitCommand call-ins push, read once: the order's id, options and parameters, never its tag or timeout.

#ifndef KT1_HOST_ORDER_ASK_H
#define KT1_HOST_ORDER_ASK_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/CommandAI/Command.h"
#include "System/SpringMath.h"

namespace KT1 {

struct OrderAsk {
	int32_t unit = 0, def = 0, team = 0;
	::Command order;
	std::vector<float> params;
	int32_t player = -1;     // DESIGN: -1 no player
	bool fromSynced = false, fromLua = false;

	// whether this order goes without Lua. One with a number that is none (a bad packet) takes the old way, where reading it is an error and the pass has no say
	static bool Direct(const ::Command& c) {
		if (Core::Move::matchSpeed.orderAsk == 0) return false;
		for (unsigned i = 0; i < c.GetNumParams(); ++i)
			if (!math::isfinite(c.GetParam(i))) return false;
		return true;
	}
	// the call-ins' arguments of the same order, for a pass asked through Lua
	static void Push(lua_State* L, const CUnit* u, const ::Command& c, int player, bool fromSynced, bool fromLua) {
		LuaUtils::PushUnitAndCommand(L, u, c);
		lua_pushnumber(L, player);
		lua_pushboolean(L, fromSynced);
		lua_pushboolean(L, fromLua);
	}
	struct Unit { int32_t id, def, team; };
	static OrderAsk Of(const Unit& u, const ::Command& c, int32_t player, bool fromSynced, bool fromLua) {
		OrderAsk ask{u.id, u.def, u.team, ::Command(c.GetID(), c.GetOpts()), {}, player, fromSynced, fromLua};
		ask.params.reserve(c.GetNumParams());
		for (unsigned i = 0; i < c.GetNumParams(); ++i) {
			ask.params.push_back(c.GetParam(i));
			ask.order.PushParam(c.GetParam(i));
		}
		return ask;
	}

	int32_t Id() const { return order.GetID(); }
	bool Shift() const { return (order.GetOpts() & SHIFT_KEY) != 0; }
	bool Internal() const { return order.IsInternalOrder(); }
};

} // namespace KT1

#endif
