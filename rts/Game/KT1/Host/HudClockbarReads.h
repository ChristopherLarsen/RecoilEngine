/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HUD_CLOCKBAR_READS_H
#define KT1_HUD_CLOCKBAR_READS_H

#include "Game/KT1/Core/HudClockbar/Clock.h"

struct lua_State;

namespace KT1 {

std::optional<Core::HudClockbar::Input> ReadHudClockbar(lua_State* L, bool canChangeSpeed);

} // namespace KT1

#endif
