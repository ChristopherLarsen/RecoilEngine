/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: which sight shows a point that is no unit (an effect, a projectile). Engine-free.

#ifndef KT1_CORE_INTEL_COVERAGE_POINT_SIGHT_H
#define KT1_CORE_INTEL_COVERAGE_POINT_SIGHT_H

namespace KT1::Core::IntelCoverage {

// what an army's vision or water vision says of a place
enum class Sight { NoRule, Hidden, Seen };   // NoRule: the coverage rule does not run, so there is only the engine's sight
using WaterSight = Sight;

// RR-5: units, shots, effects and sounds all go by the coverage. `engine`: the engine's own sight map, asked without the rule
template<class Engine>
bool SeenOr(Sight sight, Engine&& engine) { return sight == Sight::NoRule ? engine() : sight == Sight::Seen; }

// the sight grid covers the map and nothing past it: no army sees a point off the map (PARITY: faf-re CIntelGrid.h:151-161,
// CIntelGrid.cpp:308-313). `seen`: whether a circle of the army covers the place
inline bool OnMap(float x, float z, float width, float depth) { return x >= 0 && z >= 0 && x < width && z < depth; }
template<class Covered>
Sight GridSight(float x, float z, float width, float depth, Covered&& covered) {
	return OnMap(x, z, width, depth) && covered() ? Sight::Seen : Sight::Hidden;
}

// PARITY: INT-002 v3 R3: a point below the water surface is seen by water vision only, any other point by ordinary
// vision only. The two are asked only when needed.
template<class Ordinary, class Water>
bool PointSeen(float y, float waterLevel, Ordinary&& ordinary, Water&& water) {
	if (!(y < waterLevel)) return ordinary();
	return SeenOr(water(), ordinary);
}

} // namespace KT1::Core::IntelCoverage

#endif
