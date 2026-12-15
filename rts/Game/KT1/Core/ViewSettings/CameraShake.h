/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 19-024: a view has one active shake. A stronger event replaces it outright.
#ifndef KT1_CORE_VIEW_CAMERA_SHAKE_H
#define KT1_CORE_VIEW_CAMERA_SHAKE_H

#include "Game/KT1/Core/FxEvents/FxTypes.h"

#include <cmath>
#include <optional>

namespace KT1::Core::ViewSettings {

struct Shake {
	Fx::Vec3 pos;
	float reach = 0.0f, strength = 0.0f, time = 0.0f, born = 0.0f;   // reach and strength in map units
	bool Live(float now) const { return now >= born && now < born + time; }
};
using ShakeState = std::optional<Shake>;

inline void StartShake(ShakeState& current, const Shake& next) {
	if (next.reach <= 0.0f || next.strength <= 0.0f || next.time <= 0.0f) return;
	if (current && current->Live(next.born) && current->strength >= next.strength) return;
	current = next;
}

// Horizontal displacement along the direction to the event and its perpendicular.
// At the epicentre there is no direction, so use the map's x axis.
inline Fx::Vec3 ShakeOffset(float dx, float dz, float distance, float radial, float lateral) {
	const float x = distance > 0.0f ? dx / distance : 1.0f;
	const float z = distance > 0.0f ? dz / distance : 0.0f;
	return {x * radial - z * lateral, 0.0f, z * radial + x * lateral};
}

} // namespace KT1::Core::ViewSettings

#endif
