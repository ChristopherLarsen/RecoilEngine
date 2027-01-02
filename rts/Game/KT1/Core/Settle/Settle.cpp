/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Settle core: see Settle.h.

#include "Settle.h"

namespace KT1::Core::Settle {

bool State::Step(int32_t unit, const Input& in, int32_t step, int32_t waitSteps) {
	const auto [it, first] = units.try_emplace(unit);
	Unit& u = it->second;
	const float dx = in.x - u.x, dz = in.z - u.z;
	const bool drifted = u.stillSince != NOT_STILL && dx * dx + dz * dz > DRIFT * DRIFT;
	const bool was = u.settled;
	if (!in.ready || in.moving || drifted) {
		u.stillSince = NOT_STILL;
		u.settled = false;
		return first || was;
	}
	if (u.stillSince == NOT_STILL) {
		u.stillSince = step;
		u.x = in.x;
		u.z = in.z;
	}
	if (!was && step - u.stillSince >= waitSteps) u.settled = true;
	return first || u.settled != was;
}

void State::Save(Registry::Writer& w) const {
	w.U32(static_cast<uint32_t>(units.size()));
	for (const auto& [id, u] : units) {
		w.I32(id); w.I32(u.stillSince); w.Bool(u.settled); w.F32(u.x); w.F32(u.z);
	}
}

bool State::Load(Registry::Reader& r) {
	units.clear();
	const uint32_t n = r.U32();
	if (!r.Ok() || !r.Fits(n, 17)) return false;   // DESIGN: one unit is 17 bytes
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		Unit u;
		u.stillSince = r.I32(); u.settled = r.Bool(); u.x = r.F32(); u.z = r.F32();
		if (!r.Ok() || units.count(id) != 0) return false;
		units[id] = u;
	}
	return r.Ok();
}

} // namespace KT1::Core::Settle
