/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StillHide core (StillHide.h). No engine include.

#include "Game/KT1/Core/StillHide/StillHide.h"

namespace KT1::Core::StillHide {

Action State::Step(int32_t unit, const Input& in, int32_t frame, int32_t waitFrames) {
	Unit& u = units[unit];
	if (!in.ready || in.moving) {
		u.stillSince = -1;
		if (!u.hidden) return Action::None;
		u.hidden = false;
		return Action::Show;
	}
	if (u.stillSince == -1) u.stillSince = frame;
	if (u.hidden || u.stillSince == GAVE_UP || frame - u.stillSince < waitFrames) return Action::None;
	if (in.attacking) {
		u.stillSince = GAVE_UP;
		return Action::None;
	}
	u.hidden = true;
	return Action::Hide;
}

void State::Save(Registry::Writer& w) const {
	w.U32(static_cast<uint32_t>(units.size()));
	for (const auto& [id, u] : units) {
		w.I32(id); w.I32(u.stillSince); w.Bool(u.hidden); w.F32(u.vision); w.F32(u.radar); w.I32(u.fireState); w.I32(u.los); w.Bool(u.ownStealth);
	}
}

bool State::Load(Registry::Reader& r) {
	units.clear();
	const uint32_t n = r.U32();
	if (!r.Ok() || !r.Fits(n, 26)) return false;   // DESIGN: one unit is 26 bytes
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		Unit u;
		u.stillSince = r.I32(); u.hidden = r.Bool(); u.vision = r.F32(); u.radar = r.F32(); u.fireState = r.I32(); u.los = r.I32(); u.ownStealth = r.Bool();
		if (!r.Ok() || units.count(id) != 0) return false;
		units[id] = u;
	}
	return r.Ok();
}

} // namespace KT1::Core::StillHide
