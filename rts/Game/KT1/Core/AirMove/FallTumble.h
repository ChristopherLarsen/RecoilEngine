/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the spin of a killed aircraft (MOV-014 v4 R5). It keeps the turning it had at death about each body axis and
// gains a constant angular acceleration, drawn once per axis. PARITY: faf-re CUnitMotion.cpp, the death push (one
// uniform draw per axis) and its free-fall step.
#pragma once

namespace KT1::Core::AirMove {

struct Axis { float x = 0, y = 0, z = 0; };

inline Axis Cross(const Axis& a, const Axis& b) {
	return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float Dot(const Axis& a, const Axis& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Axis Sum(const Axis& a, const Axis& b, float k = 1) { return {a.x + b.x * k, a.y + b.y * k, a.z + b.z * k}; }

/// the three body axes in the world
struct Body { Axis right, up, front; };

/// one axis's acceleration from a uniform draw in [0, 1)
inline float DrawTumble(float bound, float draw) { return bound * (2.0f * draw - 1.0f); }

/// the turning between two frames about the body's right, up and front axes (radians, small angles)
inline Axis SpinBetween(const Body& a, const Body& b) {
	const Axis w = Sum(Sum(Cross(a.right, b.right), Cross(a.up, b.up)), Cross(a.front, b.front));
	return {0.5f * Dot(w, b.right), 0.5f * Dot(w, b.up), 0.5f * Dot(w, b.front)};
}

/// one step of the spin: the angles turned this step; the rate grows by the acceleration
inline Axis StepSpin(Axis& rate, const Axis& accel) {
	const Axis turn = Sum(rate, accel, 0.5f);
	rate = Sum(rate, accel);
	return turn;
}

/// the body turned by `turn` about its own axes; no trigonometry, so every machine gets the same bits
inline Body Turn(const Body& b, const Axis& turn) {
	const Axis half = Sum(Sum(Sum({}, b.right, turn.x * 0.5f), b.up, turn.y * 0.5f), b.front, turn.z * 0.5f);
	const float k = 2.0f / (1.0f + Dot(half, half));
	const auto rotate = [&](const Axis& v) {
		const Axis c = Cross(half, v);
		return Sum(Sum(v, c, k), Cross(half, c), k);
	};
	return {rotate(b.right), rotate(b.up), rotate(b.front)};
}

} // namespace KT1::Core::AirMove
