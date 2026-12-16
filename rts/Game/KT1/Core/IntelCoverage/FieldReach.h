/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: is a point inside a counter field's circle (12-006: the cloak field's look on the units in it). Engine-free.

#ifndef KT1_CORE_INTEL_COVERAGE_FIELD_REACH_H
#define KT1_CORE_INTEL_COVERAGE_FIELD_REACH_H

namespace KT1::Core::IntelCoverage {

// Map units, zero for inactive sources.
struct RingRadii {
	float radar = 0, sonar = 0, omni = 0, stealthRadar = 0, stealthSonar = 0, cloak = 0, jam = 0;
};

// the circle at (cx, cz) with radius r (elmos); its edge is inside; a circle of no radius holds nothing
constexpr bool InCircle(float x, float z, float cx, float cz, float r) {
	return r > 0.0f && (x - cx) * (x - cx) + (z - cz) * (z - cz) <= r * r;
}

// the cloak decision of a unit: its own cloak, or standing in a cloak field of its army
constexpr bool CloakShown(bool selfCloaked, bool inField) { return selfCloaked || inField; }

} // namespace KT1::Core::IntelCoverage

#endif
