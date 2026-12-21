/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// T2-TML-X R3. Derive the pose from accepted launches, including after a save/load.
#ifndef KT1_CORE_SILO_MANDIBLES_H
#define KT1_CORE_SILO_MANDIBLES_H

#include <algorithm>

#include "Game/KT1/Core/Silo/SiloState.h"

namespace KT1::Core::Silo {

// DESIGN: the two 80-degree X turns and quintic easing of the approved Mandibles clip.
// A fully open interval straddles launch. No change to missile timing or storage.
constexpr float MANDIBLE_DEGREES = 80.0f;
constexpr float MANDIBLE_SECONDS = 1.2f;
constexpr float MANDIBLE_LEAD = 0.2f, MANDIBLE_CLEAR = 0.4f;

inline float MandibleDegrees(const State& state, int32_t owner, int32_t frame, float fps) {
	if (state.all.empty()) return MANDIBLE_DEGREES;
	const int32_t stroke = std::max(1, Frames(MANDIBLE_SECONDS, fps));
	const int32_t lead = Frames(MANDIBLE_LEAD, fps), clear = Frames(MANDIBLE_CLEAR, fps);
	float closed = 1.0f;
	for (const auto& [id, m] : state.all) {
		if (m.owner != owner || m.splitChild || m.kind != static_cast<int32_t>(Kind::Tactical)) continue;
		// RedirectBack resets launchFrame in flight. Only the original launch operates the lids.
		const int32_t fire = m.redirected
			? m.orderFrame + Frames(state.Of(m.def).charge.value_or(state.values.tacticalDelay), fps)
			: m.launchFrame;
		const int32_t until = fire - frame;
		if (until <= lead && until >= -clear) return 0.0f;
		// If several orders overlap, use the widest opening needed by any missile.
		const int32_t opening = std::max(1, std::min(stroke, fire - m.orderFrame - lead));
		const float fraction = until > lead ? float(until - lead) / opening : float(-until - clear) / stroke;
		closed = std::min(closed, fraction);
	}
	return MANDIBLE_DEGREES * closed * closed * closed * (10.0f + closed * (6.0f * closed - 15.0f));
}

} // namespace KT1::Core::Silo
#endif
