/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// anim-open-clips: a silo's door opens for a launch. Derived from the accepted launches, so a save needs nothing more.
#ifndef KT1_CORE_SILO_HATCH_H
#define KT1_CORE_SILO_HATCH_H

#include "Game/KT1/Core/Silo/SiloState.h"

namespace KT1::Core::Silo {

constexpr float HATCH_HOLD_S = 3.0f;   // PARITY: the tactical launchers' repack wait; a unit's own is descriptor a_hold_s

// the frame a launch leaves the silo. RedirectBack resets launchFrame in flight, so a redirected one is worked out again.
inline int32_t FireFrame(const State& state, const Missile& m, float fps) {
	if (!m.redirected) return m.launchFrame;
	const float delay = m.kind == static_cast<int32_t>(Kind::Tactical) ? state.values.tacticalDelay : state.values.strategicDelay;
	return m.orderFrame + Frames(state.Of(m.def).charge.value_or(delay), fps);
}

// from the order until holdS after the missile has left
inline bool HatchOpen(const State& state, int32_t owner, int32_t frame, float holdS, float fps, int32_t born = 0) {
	const int32_t hold = Frames(holdS > 0 ? holdS : HATCH_HOLD_S, fps);
	for (const auto& [id, m] : state.all) {
		if (m.owner != owner || m.splitChild || m.orderFrame < born) continue;
		if (frame >= m.orderFrame && frame < FireFrame(state, m, fps) + hold) return true;
	}
	return false;
}

// the same for one tube of a launcher of `tubes`, which the next of its missiles takes in turn (NextTube)
inline bool TubeOpen(const State& state, int32_t owner, int32_t weaponDef, int32_t tube, int32_t tubes, int32_t frame, float holdS, float fps, int32_t born = 0) {
	const int32_t hold = Frames(holdS, fps);
	for (const auto& [id, m] : state.all) {
		if (m.owner != owner || m.splitChild || m.orderFrame < born || tubes <= 0 || m.tube % tubes != tube || state.Of(m.def).weaponDef != weaponDef) continue;
		if (frame >= m.orderFrame && frame < FireFrame(state, m, fps) + hold) return true;
	}
	return false;
}

} // namespace KT1::Core::Silo
#endif
