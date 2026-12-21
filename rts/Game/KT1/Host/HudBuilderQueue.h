/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

// A builder's build work read from its queue and current construction (Core/HudBuild/BuilderQueue.h),
// for the info card's job line and the build-site lines. Unsynced reads only.

#include "Game/KT1/Core/HudBuild/BuilderQueue.h"
#include "HudSites.h"
#include "HudUnitReads.h"

namespace KT1::HudBuilderQueue {

inline Core::HudBuild::BuilderQueue Read(lua_State* L, int unit) {
	constexpr size_t PLACE = 3;            // x, y, z
	std::vector<Core::HudBuild::QueuedBuild> orders;
	for (const auto& o: HudUnits::Orders(L, unit))
		if (o.id < 0 && o.params.size() >= PLACE) orders.push_back({-o.id, o.params[0], o.params[2]});
	std::optional<Core::HudBuild::Construction> now;
	if (const auto building = HudUnits::Building(L, unit))
		if (const auto at = HudSites::Place(L, *building)) now = Core::HudBuild::Construction{HudUnits::Seen(*building).def, at->x, at->z};
	return Core::HudBuild::OrderBuilds(orders, now);
}

} // namespace KT1::HudBuilderQueue
