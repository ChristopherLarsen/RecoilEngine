/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the build arms of a land or air factory whose model brings no build clip. Every arm turns from its place over
// the pad, lifts a little to clear the product and sweeps while the product grows. The product stands on the middle of the
// factory, so where it is seen from there is no direction: each arm's way is read from the model. No engine include.
#ifndef KT1_CORE_UNITANIM_FACTORY_ARM_H
#define KT1_CORE_UNITANIM_FACTORY_ARM_H

#include <cmath>
#include <cstddef>

#include "Game/KT1/Core/UnitAnim/Misc.h"

namespace KT1::Core::UnitAnim::FactoryArm {

// DESIGN: radians. With this lift only air transports, wider than the pad, come near an arm (measured: every product of the 15 factories and 4 gates)
constexpr float LIFT = 0.15f;
constexpr float SWEEP = 0.07f;
constexpr float NOD = 0.035f;       // up and down, twice a sweep
constexpr float NOD_SHORT = 0.1f;    // of an arm whose tool is near its shoulder: a small turn would hardly move it
constexpr float SHORT_REACH = 4.0f; // elmos along the ground
constexpr float SPEED = 2.0f;    // DESIGN: radians a second, out and home

struct Arm { int yaw = -1, pitch = -1; float turn = 0, lift = 0; int axis = 0; float nod = 0; };   // axis: the one that lifts it, 0: x, 2: z
struct Pose { float yaw, pitch; };

// (toolX, toolZ): where the arm's tool is at rest; (padX, padZ): the middle of the pad; both seen from the arm's pivot
template<class Atan2>
Arm Of(int yaw, int pitch, float toolX, float toolZ, float padX, float padZ, Atan2 atan2) {
	const Misc::CraneWay way = Misc::WayOf(toolX, toolZ, padX, padZ, atan2);
	const bool close = toolX * toolX + toolZ * toolZ < SHORT_REACH * SHORT_REACH;
	return {yaw, pitch, way.out, -way.down * LIFT, way.axis, close ? NOD_SHORT : NOD};
}

// beat: the sweep's angle. Neighbouring arms sweep against each other
inline Pose At(const Arm& arm, size_t index, bool sweeps, float sinBeat, float cosTwiceBeat) {
	const float way = sweeps ? (index % 2 == 0 ? 1.0f : -1.0f) : 0.0f;
	return {arm.turn + way * SWEEP * sinBeat, arm.lift + way * arm.nod * cosTwiceBeat};
}

} // namespace KT1::Core::UnitAnim::FactoryArm

#endif
