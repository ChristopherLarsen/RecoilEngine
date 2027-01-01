/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (MOV-009 v9): the transforming hull's visual pose: only the water surface wants it folded, the
// pose steps there in the shared duration and reverses from wherever it has reached, and the water locomotion takes over
// only once wet and folded.

#include "Game/KT1/Core/UnitAnim/Transform.h"
#include "Game/KT1/Core/UnitScript/Locomotion.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
}

KT1_CASE("MOV-009-TRANSFORM-01", "only the surface wants the fold; it steps 0 to 1 in 4.2 s, clamped; the water locomotion needs wet and p at least 0.99") {
	KT1_CHECK(!Transform::WantForLayer(Y_LAND));
	KT1_CHECK(Transform::WantForLayer(Y_SURFACE));
	KT1_CHECK(!Transform::WantForLayer(Y_AIR) && !Transform::WantForLayer(Y_UNDER) && !Transform::WantForLayer(Y_FLOOR));
	const float dur = Transform::DEFAULT_TIME;
	KT1_CHECK(dur == 4.2f);
	KT1_CHECK(Transform::Step(0, true, dur, dur) == 1.0f);
	KT1_CHECK(Transform::Step(0, true, dur / 2, dur) == 0.5f);
	KT1_CHECK(Transform::Step(0.25f, true, dur * 4, dur) == 1.0f);   // clamped, never past the end
	KT1_CHECK(Transform::Step(1, false, dur, dur) == 0.0f);
	KT1_CHECK(Transform::Step(1, false, dur * 4, dur) == 0.0f);      // clamped, never below zero
	KT1_CHECK(Transform::EffectiveLoco(L_WHEELS, L_WAKE, true, 0.99f) == L_WAKE);
	KT1_CHECK(Transform::EffectiveLoco(L_WHEELS, L_WAKE, true, 1.0f) == L_WAKE);
	KT1_CHECK(Transform::EffectiveLoco(L_WHEELS, L_WAKE, true, 0.98f) == L_WHEELS);   // still folding
	KT1_CHECK(Transform::EffectiveLoco(L_WHEELS, L_WAKE, false, 1.0f) == L_WHEELS);   // dry: the base locomotion
	KT1_CHECK(Transform::EffectiveLoco(L_LEGS, L_WAKE, Y_SURFACE, 1.0f) == L_WAKE);
	KT1_CHECK(Transform::EffectiveLoco(L_LEGS, L_WAKE, Y_LAND, 1.0f) == L_LEGS);
}

KT1_CASE("MOV-009-TRANSFORM-02", "a reversal at p=0.4 runs back to 0 from 0.4, symmetric with the way up, never snapping") {
	const float dur = Transform::DEFAULT_TIME;
	const float quarter = dur / 4;   // a quarter of the fold: an exact step sum with the 0.4 pose
	const float back = Transform::Step(0.4f, false, quarter, dur);
	KT1_CHECK(back > 0.14f && back < 0.16f);   // 0.4 less a quarter, from the pose reached (not from an end)
	KT1_CHECK(Transform::Step(back, true, quarter, dur) > 0.39f && Transform::Step(back, true, quarter, dur) < 0.41f);
	KT1_CHECK(Transform::Step(0.4f, false, dur / 2, dur) == 0.0f);   // a half-fold back passes zero and clamps there
	KT1_CHECK(Transform::Step(0.4f, true, dur / 2, dur) > 0.89f && Transform::Step(0.4f, true, dur / 2, dur) < 0.91f);
	KT1_CHECK(Transform::Step(0.4f, false, 0, dur) == 0.4f);   // no time, no movement, from either end's side
}

KT1_CASE("MOV-009-TRANSFORM-03", "no water locomotion and no fold degrees: the base locomotion at every pose, unchanged") {
	UnitState u;   // the no-AnimationWater case: a_loco_water left at a_loco, a_trans_deg 0
	u.loco = L_LEGS; u.locoWater = u.loco; u.transDeg = 0;
	KT1_CHECK(u.transTime == Transform::DEFAULT_TIME && u.transP == 0 && !u.transWant);
	for (const float p : {0.0f, 0.4f, 0.99f, 1.0f}) {
		KT1_CHECK(Transform::EffectiveLoco(u.loco, u.locoWater, true, p) == u.loco);
		KT1_CHECK(Transform::EffectiveLoco(u.loco, u.locoWater, Y_SURFACE, p) == u.loco);
	}
	// and with a fold clip but the water locomotion of the base kind, the locomotion is the base kind folded or not
	KT1_CHECK(Transform::EffectiveLoco(L_WHEELS, L_WHEELS, true, 1.0f) == L_WHEELS);
}

KT1_CASE("MOV-009-TRANSFORM-04", "the fold blend wraps the cycle angle first: a wheel turned far past a turn sweeps at most to the fold, and no fold degrees leaves the cycle standing") {
	const float foldRad = 58.0f * Transform::PI / 180.0f;   // the engineers' and Salem's a_trans_deg=58, in radians
	KT1_CHECK(Transform::WrapAngle(-250.0f) > 1.32f && Transform::WrapAngle(-250.0f) < 1.34f);
	for (const float wang : {250.0f, -500.0f, 1000.0f}) {   // accumulated wheel angles, turns past any single turn
		const float wrapped = Transform::WrapAngle(-wang);
		const float lo = wrapped < foldRad ? wrapped : foldRad, hi = wrapped < foldRad ? foldRad : wrapped;
		for (const float p : {0.0f, 0.25f, 0.5f, 0.99f, 1.0f}) {
			const float dest = Transform::BlendAngle(-wang, foldRad, p);
			KT1_CHECK(dest >= lo - 0.001f && dest <= hi + 0.001f);   // on the segment to the fold, never the accumulated sweep
			KT1_CHECK(dest > -Transform::PI - 0.001f && dest < Transform::PI + 0.001f);
		}
		const float folded = Transform::BlendAngle(-wang, foldRad, 1.0f);
		KT1_CHECK(folded > foldRad - 0.001f && folded < foldRad + 0.001f);   // fully folded: at the fold angle itself
	}
	const float mid = Transform::BlendAngle(0.3f, foldRad, 0.5f);   // a leg swing part-way to the fold
	KT1_CHECK(mid > 0.65f && mid < 0.66f);
	KT1_CHECK(Transform::BlendAngle(0.7f, 0, 0.0f) > 0.69f && Transform::BlendAngle(0.7f, 0, 0.0f) < 0.71f);
	KT1_CHECK(Transform::BlendAngle(0.7f, 0, 1.0f) > 0.69f && Transform::BlendAngle(0.7f, 0, 1.0f) < 0.71f);   // deg 0: no fold, the cycle angle stands at every pose
	KT1_CHECK(Transform::BlendAngle(-250.0f, 0, 0.73f) > 1.32f && Transform::BlendAngle(-250.0f, 0, 0.73f) < 1.34f);
}

KT1_CASE("MOV-009-TRANSFORM-05", "a duration of zero snaps the pose to the wanted end; a pose past either end blends as that end") {
	KT1_CHECK(Transform::Step(0.4f, true, 0.1f, 0) == 1.0f);
	KT1_CHECK(Transform::Step(0.4f, false, 0.1f, 0) == 0.0f);
	KT1_CHECK(Transform::Step(0.4f, true, 0.1f, -1) == 1.0f);
	const float foldRad = 58.0f * Transform::PI / 180.0f;
	KT1_CHECK(Transform::BlendAngle(0.7f, foldRad, -0.5f) > 0.69f && Transform::BlendAngle(0.7f, foldRad, -0.5f) < 0.71f);
	const float past = Transform::BlendAngle(0.7f, foldRad, 1.5f);
	KT1_CHECK(past > foldRad - 0.001f && past < foldRad + 0.001f);
}

KT1_CASE("MOV-009-TRANSFORM-06", "a turn on the spot moves the legs on land only, or where the unit's own clips walk it afloat") {
	using KT1::Core::UnitScript::LegsTurn;
	UnitState u;
	u.loco = L_LEGS; u.locoWater = L_WAKE;
	KT1_CHECK(LegsTurn(u, true, false) && !LegsTurn(u, false, false));   // on land
	u.transWant = true; u.transP = 1;                                    // afloat: the Water clip has the legs
	KT1_CHECK(!LegsTurn(u, true, false));
	KT1_CHECK(LegsTurn(u, true, true) && !LegsTurn(u, false, true));     // it strides on the water
	u.transWant = false;                                                 // ashore again
	KT1_CHECK(LegsTurn(u, true, false));
	u.locoWater = L_LEGS; u.transWant = true;                            // no locomotion of its own on the water
	KT1_CHECK(LegsTurn(u, true, false));
}
