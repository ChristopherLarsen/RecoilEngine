/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Plants core: its saved state (PlantsState.h). No engine include.

#include "Game/KT1/Core/Plants/PlantsState.h"

namespace KT1::Core::Plants {

void State::Save(Registry::Writer& w) const {
	for (const std::vector<int32_t>& ev : events) {
		w.U32(static_cast<uint32_t>(ev.size()));
		for (const int32_t v : ev) w.I32(v);
	}
}

bool State::Load(Registry::Reader& r, size_t maxUnits, size_t maxFeatures) {
	for (std::vector<int32_t>& ev : events) ev.clear();
	for (std::vector<int32_t>& ev : events) {
		const uint32_t n = r.U32();
		if (!r.Ok() || n > MAX_EVENTS || n % 2 != 0 || !r.Fits(n, 4)) return false;   // DESIGN: one event is 2 numbers of 4 bytes
		ev.resize(n);
		for (uint32_t i = 0; i < n; i += 2) {   // DESIGN: an event is 2 ids (unit, feature)
			const int32_t unit = r.I32(), feature = r.I32();
			if (!r.Ok() || unit < 0 || static_cast<size_t>(unit) >= maxUnits || feature < 0 || static_cast<size_t>(feature) >= maxFeatures) return false;
			ev[i] = unit;
			ev[i + 1] = feature;
		}
	}
	return r.Ok();
}

} // namespace KT1::Core::Plants
