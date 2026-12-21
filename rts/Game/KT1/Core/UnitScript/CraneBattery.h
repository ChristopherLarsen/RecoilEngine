/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// DESIGN: T3-LAND-MSL-A R8. Dimensions in elmos, measured from the approved rig.
#ifndef KT1_CORE_UNITSCRIPT_CRANE_BATTERY_H
#define KT1_CORE_UNITSCRIPT_CRANE_BATTERY_H

#include <algorithm>

namespace KT1::Core::UnitScript::CraneBattery {

struct Cylinder { int lift, stage, rod; };
struct Rig {
	int pivot = -1, secondMuzzle = -1, secondLid = -1, secondGlow = -1;
	Cylinder arms[2] = {};
	bool Active() const { return pivot >= 0; }
};

template<class Find>
Rig Bind(Find piece) {
	Rig rig{piece("barrel1"), piece("muzzle1b"), piece("lid1b"), piece("glow1b"),
		{{piece("lift1"), piece("stage1"), piece("rod1")}, {piece("lift2"), piece("stage2"), piece("rod2")}}};
	if (piece("muzzle1") < 0 || piece("lid1") < 0 || piece("glow1") < 0 ||
	    rig.secondMuzzle < 0 || rig.secondLid < 0 || rig.secondGlow < 0) return {};
	for (const auto& arm : rig.arms)
		if (arm.lift < 0 || arm.stage < 0 || arm.rod < 0) return {};
	return rig;
}

// Shot runs immediately before the projectile queries its piece. Preview queries never consume a tube.
inline int Tube(int fired) { return fired > 0 ? (fired - 1) % 2 : 0; }

constexpr float LID_OPEN = 1.97222205f;  // DESIGN: 113 degrees
constexpr float MAX_PITCH = 1.22173048f; // DESIGN: 70 degrees

// DESIGN: Projectiles::Loft rises one distance per 4.4 to the midpoint.
// Use that launch tangent for a level shot instead of pointing at the ground.
inline float LaunchPitch(float targetPitch) {
	constexpr float BASE_PITCH = 0.85325499f; // 2 * atan(2 / 4.4), radians
	return std::clamp(targetPitch, BASE_PITCH, MAX_PITCH);
}

struct Stroke { float rotation, y, z; };

// The trunnion and both lower pins share a parent. Rotate the rod pin with the actual
// barrel, then split its change of distance equally between the two nested slides.
template<class Root, class Angle>
Stroke Hydraulics(float s, float c, Root root, Angle angle) {
	constexpr float Y = 0.291f, Z = 1.68f;
	if (s == 0.0f && c == 1.0f) return {};
	const float y = 1.161f - 0.87f * c + 2.73f * s;
	const float z = -1.05f + 0.87f * s + 2.73f * c;
	const float half = (root((y*y + z*z) / (Y*Y + Z*Z)) - 1.0f) * 0.5f;
	return {angle(Y, Z) - angle(y, z), Y * half, Z * half};
}

} // namespace KT1::Core::UnitScript::CraneBattery

#endif
