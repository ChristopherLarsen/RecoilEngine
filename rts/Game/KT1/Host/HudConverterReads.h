/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HUD_CONVERTER_READS_H
#define KT1_HUD_CONVERTER_READS_H

#include "Game/KT1/Core/HudConverter/Panel.h"

struct lua_State;

namespace KT1 {

struct ViewedHudConverters {
	Core::HudConverter::Readout counts;
	bool spectating;
};

void TrackHudConverter(Core::HudConverter::Tracker& tracker, int id, int defID, int team);
std::optional<ViewedHudConverters> ReadHudConverters(lua_State* L, Core::HudConverter::Tracker& tracker);

} // namespace KT1

#endif
