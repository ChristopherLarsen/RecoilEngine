/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: descriptor locomotion and the land cycle during a surface transformation.

#ifndef KT1_CORE_UNITSCRIPT_LOCOMOTION_H
#define KT1_CORE_UNITSCRIPT_LOCOMOTION_H

#include <cmath>
#include "Game/KT1/Core/UnitAnim/Transform.h"
#include "Game/KT1/Core/UnitScript/Desc.h"

namespace KT1::Core::UnitScript {

inline int LocoOf(std::string_view name) {
	if (name == "submarine") return UnitAnim::L_WAKE;
	static constexpr const char* NAMES[] = {"fixed", "treads", "wheels", "legs", "rotor", "jet", "hover", "wake"};
	for (int i = 0; i < UnitAnim::N_LOCO; ++i) if (name == NAMES[i]) return i;
	return UnitAnim::L_FIXED;
}

inline bool HasLandCycle(int loco) {
	return loco == UnitAnim::L_LEGS || loco == UnitAnim::L_WHEELS || loco == UnitAnim::L_TREADS;
}

// 03-086: a hull rocks at the surface, even when idle. A hovering body never does (owner 2026-12-26: units that float above the
// ground do not bob, sway or list).
inline bool RockBody(const UnitAnim::UnitState& u) {
	return u.body == UnitAnim::B_ROCK && u.loco != UnitAnim::L_HOVER && u.locoWater != UnitAnim::L_HOVER && (u.layer == UnitAnim::Y_SURFACE ||
		(u.loco != UnitAnim::L_WAKE && u.locoWater != UnitAnim::L_WAKE));
}

inline bool ShowWake(const UnitAnim::UnitState& u, bool moving) {
	return moving && u.layer == UnitAnim::Y_SURFACE;
}

// How far the model stands above the unit's own position. A mover that holds the hover height itself adds nothing; a model with
// fans on a mover that stays on the ground gets its art's height. A fixed offset in both cases, with no bob.
inline float HoverLift(float hoverH, bool moverHovers) { return moverHovers ? 0.0f : hoverH; }

// The ship's turn bank belongs to its rocking surface pose. A submarine also uses L_WAKE.
inline bool SurfaceTurn(const UnitAnim::UnitState& u, bool submarine) {
	return !submarine && u.loco == UnitAnim::L_WAKE && u.body == UnitAnim::B_ROCK && u.layer == UnitAnim::Y_SURFACE;
}

inline void ReadLocomotion(const Desc& d, UnitAnim::UnitState& u, bool& submarine) {
	constexpr float FOLD_DEG = 58;   // DESIGN: MOV-009 shared walker and engineer fold in degrees
	const std::string base = d.Str("a_loco", "fixed");
	submarine = base == "submarine";
	u.loco = LocoOf(base);
	// The baked animation schema names the surface alternate a_alt=wake. A seabed walker keeps walking.
	const bool wake = HasLandCycle(u.loco) && d.Str("a_alt") == "wake";
	u.locoWater = LocoOf(d.Str("a_loco_water", wake ? "wake" : base.c_str()));
	u.transDeg = d.Num("a_trans_deg", wake && u.locoWater == UnitAnim::L_WAKE ? FOLD_DEG : 0.0f);
	u.transTime = d.Num("a_trans_time", UnitAnim::Transform::DEFAULT_TIME);
}

// 22-005: an attached unit is travelling with its carrier. Re-seed position
// and terrain on release, so the drop offset never advances its own gait.
inline void HoldCarriedMotion(UnitAnim::UnitState& u) {
	u.sensed = u.ghSet = false;
	u.rate = u.sl = u.sr = 0;
	u.speed = u.vs = u.vsPrev = u.turn = u.acc = 0;
}

inline bool TransformPending(const UnitAnim::UnitState& u) {
	return (u.transDeg != 0 || u.loco != u.locoWater) && u.transP != (u.transWant ? 1.0f : 0.0f);
}

// The original scales a walk animator by its speed over MaxSpeed (velocity a tick x 10), floored at 0.25 while turning:
// a turning walker cycles at no less than a quarter of its full-speed rate. Wheels and treads have no walk animator there;
// theirs stays at a tenth of that.
constexpr float WALK_TURN_FLOOR = 0.25f;
constexpr float ROLL_TURN_FLOOR = 0.25f / 10.0f;

struct LandCycle {
	int effective;
	bool finishUnfold;
	bool stopped;
	float gaitWeight;
};

// walksAfloat: its own clips walk it on the water too, so the cycle does not end there
inline LandCycle StepLandCycle(UnitAnim::UnitState& u, bool moving, bool turning, bool lock, float spinRate, bool walksAfloat = false) {
	const float old = u.transP;
	u.transP = UnitAnim::Transform::Step(old, u.transWant, u.dt, u.transTime);
	const int effective = UnitAnim::Transform::EffectiveLoco(u.loco, u.locoWater, u.transWant, u.transP);
	const bool finishUnfold = u.transDeg != 0 && old > 0 && u.transP == 0;
	const bool wasMoving = u.rate != 0;
	u.rate = u.sl = u.sr = 0;
	if (HasLandCycle(u.loco) && !lock && (walksAfloat || effective == u.loco)) {
		if (moving) {
			// A walker runs its cycle forward even when backing up. Wheels roll in reverse, and so does the walk of the units whose script
			// asks for it. PARITY:RE CAnimationManipulator::ManipulatorUpdate, mDirectionalAnim: the rate is negated against the facing
			const float pace = u.walksBack && u.vs < 0 ? -u.speed : u.speed;
			u.rate = u.sl = u.sr = (u.loco == UnitAnim::L_LEGS ? pace : u.vs) / u.stride;
		} else if (u.spin && turning) {
			u.rate = u.sr = u.turn > 0 ? spinRate : -spinRate;
			u.sl = -u.sr;
		}
		// While turning, the cycle never runs below the floor, moving or turning in place.
		if (turning && !(u.spin && !moving) && u.stride > 0) {
			const float floor = (u.loco == UnitAnim::L_LEGS ? WALK_TURN_FLOOR : ROLL_TURN_FLOOR) * u.vmax / u.stride;
			if (std::fabs(u.rate) < floor) {
				u.rate = u.rate < 0 ? -floor : floor;
				u.sl = u.sr = u.rate;
			}
		}
	}
	const float weight = u.rate == 0 ? 0.0f : (u.transDeg != 0 ? 1.0f - u.transP : 1.0f);
	return {effective, finishUnfold, wasMoving && u.rate == 0, weight};
}

// A turn on the spot plays its clip only where the legs walk. Afloat they are the Water clip's or folded: a turn clip on the same
// pieces made them twitch. walksAfloat: its own clips walk it on the water too.
inline bool LegsTurn(const UnitAnim::UnitState& u, bool turning, bool walksAfloat) {
	return turning && (walksAfloat || UnitAnim::Transform::EffectiveLoco(u.loco, u.locoWater, u.transWant, u.transP) == u.loco);
}

} // namespace KT1::Core::UnitScript

#endif
