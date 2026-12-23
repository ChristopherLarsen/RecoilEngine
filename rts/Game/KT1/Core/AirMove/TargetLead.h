/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MOV-016 R2: an attacking aircraft steers at where a moving target will be, not at where it is. PARITY: faf-re
// CUnitMotion.cpp:3740-3755 (one second ahead; Air.PredictAheadForBombDrop seconds against a target that does not fly) and
// Unit.cpp:14346-14393 (the target's velocity, turned each step by its present turn). No engine include.

#pragma once

namespace KT1::Core::AirMove {

inline constexpr float LEAD_SECONDS = 1.0f;        // PARITY: CUnitMotion.cpp:3743
inline constexpr float BOMB_LEAD_SECONDS = 3.0f;   // PARITY: units.nx2 PredictAheadForBombDrop, 3 on every bomber but DEA0202 (4)

struct LeadOffset { float x, z; };

/// how far the target gets in this many frames at velocity (vx, vz) per frame, turning each frame by the angle whose cosine
/// and sine are given (heading 0 looks along z, growing towards x)
constexpr LeadOffset TargetLead(float vx, float vz, float turnCos, float turnSin, float frames) {
	LeadOffset o{0.0f, 0.0f};
	for (float left = frames; left > 0.0f; left -= 1.0f) {
		const float x = vx * turnCos + vz * turnSin;
		const float z = vz * turnCos - vx * turnSin;
		const float part = (left < 1.0f) ? left : 1.0f;
		vx = x;
		vz = z;
		o.x += x * part;
		o.z += z * part;
	}
	return o;
}

} // namespace KT1::Core::AirMove
