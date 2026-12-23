/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: how a hovering aircraft turns its nose (N49): a damped spring, with no cap on the rate.
// PARITY: faf-re unit/CUnitMotion.cpp:3505-3519, 3560-3566 (the acceleration, once an air tick of 0.1 s, :3835) and
// sim/SPhysBody.cpp:521-565 (the turn is the mean of the old and the new rate). The original's acceleration stands for its
// whole tick, so held for 0.1 s and stepped at any frame rate it turns the same way.
#pragma once

namespace KT1::Core::AirMove {

inline constexpr float TURN_TICK_S = 0.1f;   // PARITY: CUnitMotion.cpp:3835, seconds between two readings of the error
inline constexpr float DEFAULT_CIRCLING_TURN_MULT = 3.0f;   // PARITY: resource/blueprints/RUnitBlueprint.cpp:321

/// radians per second squared; error: the angle still to turn (radians), rate: radians per second, same sign.
/// The original divides kTurn by a transport's load factor, which is always 1 (unit/core/Unit.cpp:14088-14092).
/// kTurn (1/s^2) and damping (1/s) are the blueprint's Air.KTurn and KTurnDamping
inline float TurnAccel(float error, float rate, float kTurn, float damping) { return kTurn * error - damping * rate; }

/// one step of dt seconds: the angle turned; the rate grows by the acceleration
inline float StepTurn(float& rate, float accel, float dt) {
	const float before = rate;
	rate += accel * dt;
	return 0.5f * (before + rate) * dt;
}

} // namespace KT1::Core::AirMove
