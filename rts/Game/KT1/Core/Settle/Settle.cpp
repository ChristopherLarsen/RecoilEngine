/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Settle core: see Settle.h.

#include "Settle.h"

#include <algorithm>

namespace KT1::Core::Settle {

namespace {

// down while settled, up while not; held from the order on, before it has begun to drive, until the body is up
void Body(Unit& u, bool ordered, int32_t riseSteps) {
	u.down = u.settled ? std::min(u.down + 1, riseSteps) : std::max(u.down - 1, 0);
	u.held = u.down > 0 && (!u.settled || ordered);
}

} // namespace

bool State::Step(int32_t unit, const Input& in, int32_t step, int32_t waitSteps, int32_t riseSteps) {
	const auto [it, first] = units.try_emplace(unit);
	Unit& u = it->second;
	const float dx = in.x - u.x, dz = in.z - u.z;
	const bool drifted = u.stillSince != NOT_STILL && dx * dx + dz * dz > DRIFT * DRIFT;
	const bool was = u.settled;
	if (!in.ready || in.moving || drifted) {
		u.stillSince = NOT_STILL;
		u.settled = false;
		Body(u, in.ordered, riseSteps);
		return first || was;
	}
	if (u.stillSince == NOT_STILL) {
		u.stillSince = step;
		u.x = in.x;
		u.z = in.z;
	}
	if (!was && step - u.stillSince >= waitSteps) u.settled = true;
	Body(u, in.ordered, riseSteps);
	return first || u.settled != was;
}

bool State::Hold(int32_t unit) {
	const auto it = units.find(unit);
	if (it == units.end() || it->second.down == 0) return false;
	return it->second.held = true;
}

void State::Save(Registry::Writer& w) const {
	w.U32(static_cast<uint32_t>(units.size()));
	for (const auto& [id, u] : units) {
		w.I32(id); w.I32(u.stillSince); w.Bool(u.settled); w.F32(u.x); w.F32(u.z); w.I32(u.down); w.Bool(u.held);
	}
}

bool State::Load(Registry::Reader& r) {
	units.clear();
	const uint32_t n = r.U32();
	if (!r.Ok() || !r.Fits(n, 22)) return false;   // DESIGN: one unit is 22 bytes
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		Unit u;
		u.stillSince = r.I32(); u.settled = r.Bool(); u.x = r.F32(); u.z = r.F32(); u.down = r.I32(); u.held = r.Bool();
		if (!r.Ok() || u.down < 0 || units.count(id) != 0) return false;
		units[id] = u;
	}
	return r.Ok();
}

} // namespace KT1::Core::Settle
