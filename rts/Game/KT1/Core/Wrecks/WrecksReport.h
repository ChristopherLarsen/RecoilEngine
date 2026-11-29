/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the values the check compares and the trace records, defined once. No engine include.
//
// give(column, id, index, count, value): the keys of Host/CheckColumns.h, and of the Lua twin's
// Spring.KT1.Check.Answer("Wrecks", column, id, index, count, value) in eco_wrecks.lua's stub:
//   a single value      index 0, count 0
//   an array            index 0 to N-1, count 0
//   a list              (id, 0, 1) with its length, then (id, index, 0) per element
// The family's columns (WrecksColumns.h): pending_step, wreck_value, wreck_feature (on mode only: in check mode the Lua
// makes the feature and only it knows the id), wreck_none and wreck_resources. The others are the rest of what the Lua
// decides and hands to the engine. id: the unit, or the feature for wreck_resources, pose_turn and damage.
#ifndef KT1_CORE_WRECKS_REPORT_H
#define KT1_CORE_WRECKS_REPORT_H

#include <array>

#include "Types.h"

namespace KT1::Core::Wrecks {

namespace Detail {

template<class G> void One(G&& give, const char* column, int id, float value) { give(column, id, 0, 0, value); }

template<class G, class... V> void Several(G&& give, const char* column, int id, V... values) {
	int index = 0;
	(give(column, id, index++, 0, static_cast<float>(values)), ...);
}

} // namespace Detail

// the wreck as it lies decided: its value (mass, energy, health), what it was before the water factor, and its place
template<class G> void ReportWreck(const Wreck& w, G&& give) {
	Detail::Several(give, "wreck_value", w.unit, w.metal, w.energy, w.health);
	Detail::Several(give, "dry", w.unit, w.dryMetal, w.dryEnergy);
	Detail::Several(give, "place", w.unit, w.x, w.z, w.water ? 1.0f : 0.0f, w.overkill, static_cast<float>(w.heading));
}

// a death: why no wreck, or the wreck decided and, when it waits, its step
template<class G> void ReportDeath(int unit, const Result& r, G&& give) {
	Detail::One(give, "wreck_none", unit, static_cast<float>(r.outcome));
	if (r.outcome != Outcome::Pending && r.outcome != Outcome::Held) return;
	ReportWreck(r.wreck, give);
	if (r.outcome == Outcome::Pending) Detail::One(give, "pending_step", unit, static_cast<float>(r.wreck.at));
}

// a held wreck released: placed anew, with its step
template<class G> void ReportRelease(const Wreck& w, G&& give) {
	ReportWreck(w, give);
	Detail::One(give, "pending_step", w.unit, static_cast<float>(w.at));
}

template<class G> void ReportHit(int unit, const Hit& hit, G&& give) {
	if (hit.set) Detail::Several(give, "hit", unit, hit.before, hit.damage);
}

template<class G> void ReportCreation(const Creation& c, G&& give) {
	Detail::Several(give, "create", c.unit, static_cast<float>(c.def), c.x, c.y, c.z, static_cast<float>(c.heading));
}

// the health set (and the maximum), and the mass and energy set (and their maxima)
template<class G> void ReportFinish(const Wreck& w, G&& give) {
	Detail::Several(give, "set", w.unit, w.health, w.metal, w.energy);
}

// a damaged wreck's resources, as given to the engine
template<class G> void ReportResources(int feature, float metal, float energy, float maxMetal, float maxEnergy, G&& give) {
	const std::array<float, 4> values{metal, energy, maxMetal, maxEnergy};
	give("wreck_resources", feature, 0, 1, static_cast<float>(values.size()));
	for (size_t i = 0; i < values.size(); ++i) give("wreck_resources", feature, static_cast<int>(i), 0, values[i]);
}

} // namespace KT1::Core::Wrecks

#endif
