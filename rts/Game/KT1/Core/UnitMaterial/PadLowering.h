/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// L019: a Hadean factory's product is drawn above the pad and comes down as it is built. Drawn only: its place does not move.
#ifndef KT1_CORE_UNIT_MATERIAL_PAD_LOWERING_H
#define KT1_CORE_UNIT_MATERIAL_PAD_LOWERING_H

#include <algorithm>

namespace KT1::Core::UnitMaterial {

// PARITY: CreateSeraphimFactoryBuildingEffects: the product starts its own height above the pad and is moved towards
// (1 - built) x height at built^3 map units (8 elmos) a second. At a steady build that is, over `seconds` of building,
// min(built x height, 2 x seconds x built^4) elmos fallen: slow at first, then level with the build. Ends on the pad.
inline float PadLift(float built, float height, float seconds) {
	if (!(built < 1.0f) || !(height > 0.0f)) return 0.0f;
	const float p = std::max(built, 0.0f);
	const float free = p * height;
	const float slow = seconds > 0.0f ? 2.0f * seconds * p * p * p * p : free;
	return height - std::min(free, slow);
}

// the lift drawn at the last step, so a frame between two steps moves evenly
struct LiftSamples { float prev = 0.0f, now = 0.0f; };
struct LiftRow {
	int frame = -2;
	float lift = 0.0f, from = 0.0f;

	LiftSamples Next(int step, float value) {
		const LiftSamples out{frame == step - 1 ? lift : value, value};
		from = out.prev;
		frame = step;
		lift = value;
		return out;
	}
};

} // namespace KT1::Core::UnitMaterial
#endif
