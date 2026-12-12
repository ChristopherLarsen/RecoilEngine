/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the transforming hull's visual pose (MOV-009 v9). One amphibious motion carries the unit on land and on
// water; entering or leaving the surface only plays the fold clip one way or the other, reversing from the pose it has reached.
// No engine include.

#ifndef KT1_CORE_UNITANIM_TRANSFORM_H
#define KT1_CORE_UNITANIM_TRANSFORM_H

#include <cmath>

#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"

namespace KT1::Core::UnitAnim {

namespace Transform {
	constexpr float PI = 3.14159265358979323846f;   // DESIGN: math constant
	constexpr float TAU = 2.0f * PI;                // DESIGN: math constant
	constexpr float DEFAULT_TIME = 4.2f;   // DESIGN: the shared transform duration, seconds (the Salem layer transition is 4 s; near, never equal)
	constexpr float FULL = 0.99f;          // DESIGN: the pose counts as transformed at 99 percent, so the water locomotion takes over there

	// an angle wrapped to [-PI, PI): the same pose, whatever turns the cycle has accumulated
	inline float WrapAngle(float a) {
		float r = std::fmod(a + PI, TAU);
		if (r < 0) r += TAU;
		return r - PI;
	}

	// blend a cycle angle toward the fold angle by p, the cycle wrapped first: a wheel that has turned for hours is at most
	// a turn away from the fold pose, never its whole accumulated angle; no fold at all (foldRad 0) leaves the cycle standing
	inline float BlendAngle(float cycle, float foldRad, float p) {
		const float wrapped = WrapAngle(cycle);
		const float fold = WrapAngle(foldRad);
		if (fold == 0) return wrapped;
		const float k = p < 0 ? 0.0f : (p > 1 ? 1.0f : p);
		return wrapped + (fold - wrapped) * k;
	}

	// the water surface is the only layer that wants the folded pose
	inline bool WantForLayer(int layer) { return layer == Y_SURFACE; }

	// step p toward the wanted end by dt of dur, clamped to [0, 1]: a reversal continues from the current pose, never snaps
	inline float Step(float p, bool want, float dt, float dur) {
		if (dur <= 0) return want ? 1.0f : 0.0f;
		const float v = want ? p + dt / dur : p - dt / dur;
		return v < 0 ? 0.0f : (v > 1 ? 1.0f : v);
	}

	// the water locomotion only once wet and folded; any other layer, or still folding, keeps the base locomotion
	inline int EffectiveLoco(int loco, int locoWater, bool wet, float p) {
		return wet && p >= FULL ? locoWater : loco;
	}
	inline int EffectiveLoco(int loco, int locoWater, int layer, float p) {
		return EffectiveLoco(loco, locoWater, WantForLayer(layer), p);
	}
} // namespace Transform

} // namespace KT1::Core::UnitAnim

#endif
