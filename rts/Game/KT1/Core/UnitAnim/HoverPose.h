/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the hover hull's lean and orientation (03-064, 03-065), engine-free, tested in Test/UnitAnim/HoverPoseTest.cpp.
// A hover hull banks with its acceleration (pitch against forward acceleration, roll against sideways), carries a slow
// wobble that never repeats exactly between units, tips nose-down while it drops and follows the ground slope with its
// elevation over the hover height. Per-unit bank factors scale the acceleration part. Our own rules and values; every
// number is a labelled DESIGN value near the community-patched original's look, not equal to it.
// The wobble is deterministic (a hash of unit seed and knot), so it is safe in a synced step and needs no save state
// beyond the smoothed pose the caller keeps (Pose).

#ifndef KT1_CORE_UNITANIM_HOVERPOSE_H
#define KT1_CORE_UNITANIM_HOVERPOSE_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KT1::Core::UnitAnim {

// DESIGN: radians of lean per elmo/frame^2 of acceleration, before the unit's bank factor
inline constexpr float HOVER_LEAN_PER_ACCEL = 0.9f;
inline constexpr float HOVER_LEAN_MAX = 0.35f;      // DESIGN: radians, the cap on the acceleration lean per axis
inline constexpr float HOVER_WOBBLE_AMP = 0.03f;    // DESIGN: radians, peak of the slow wobble
inline constexpr int HOVER_WOBBLE_KNOT = 40;        // DESIGN: frames between wobble knots (slow: a few seconds)
inline constexpr float HOVER_DROP_PITCH = 0.5f;     // DESIGN: radians of nose-down per elmo/frame of falling speed
inline constexpr float HOVER_ELEV_PITCH = 0.004f;   // DESIGN: radians per elmo of height above the hover height (flatten the follow)
inline constexpr float HOVER_SMOOTH = 0.25f;        // DESIGN: share of the way the pose moves to its target each frame

struct HoverPose {
	float pitch = 0, roll = 0;   // radians; positive pitch is nose up, positive roll is right side down
};

// a hash of (seed, knot) mapped to [-1, 1]
inline float HoverKnot(uint32_t seed, int32_t knot) {
	uint32_t h = seed * 0x9E3779B1u ^ (uint32_t)knot * 0x85EBCA6Bu;
	h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
	return (float)(h & 0xFFFFu) / 32767.5f - 1.0f;
}

// slow wobble in [-1, 1]: smoothstep between the hashed knots, a second axis offset by `axis`
inline float HoverWobble(uint32_t seed, int32_t frame, int axis) {
	const uint32_t s = seed + (uint32_t)axis * 0x68E31DA4u;
	const int32_t k = frame >= 0 ? frame / HOVER_WOBBLE_KNOT : -((-frame + HOVER_WOBBLE_KNOT - 1) / HOVER_WOBBLE_KNOT);
	const float t = (float)(frame - k * HOVER_WOBBLE_KNOT) / (float)HOVER_WOBBLE_KNOT;
	const float u = t * t * (3.0f - 2.0f * t);
	return HoverKnot(s, k) * (1.0f - u) + HoverKnot(s, k + 1) * u;
}

// the target lean of 03-064: pitch against forward acceleration, roll against sideways acceleration (right positive),
// both scaled by the bank factors (a factor 0 leaves that axis level), capped, plus the wobble
inline HoverPose HoverLeanTarget(float accelFwd, float accelRight, float bankPitch, float bankRoll, uint32_t seed, int32_t frame) {
	auto cap = [](float v) { return std::max(-HOVER_LEAN_MAX, std::min(HOVER_LEAN_MAX, v)); };
	HoverPose p;
	p.pitch = cap(-accelFwd * HOVER_LEAN_PER_ACCEL * bankPitch) + HOVER_WOBBLE_AMP * HoverWobble(seed, frame, 0);
	p.roll = cap(accelRight * HOVER_LEAN_PER_ACCEL * bankRoll) + HOVER_WOBBLE_AMP * HoverWobble(seed, frame, 1);
	return p;
}

// the orientation target of 03-065: the lean above, plus the ground slope along and across the hull (radians, from the
// surface), a nose-down tip while the hull falls (`fallSpeed` > 0 down, elmo/frame: gravity) and a flattening of the slope
// follow with the elevation over the hover height (`elevation` elmo, 0 on the hover height)
inline HoverPose HoverOrientTarget(float accelFwd, float accelRight, float bankPitch, float bankRoll, float slopePitch, float slopeRoll,
                                   float fallSpeed, float elevation, uint32_t seed, int32_t frame) {
	HoverPose p = HoverLeanTarget(accelFwd, accelRight, bankPitch, bankRoll, seed, frame);
	const float follow = std::max(0.0f, 1.0f - std::max(0.0f, elevation) * HOVER_ELEV_PITCH * 8.0f);
	p.pitch += slopePitch * follow - std::max(0.0f, fallSpeed) * HOVER_DROP_PITCH;
	p.roll += slopeRoll * follow;
	return p;
}

// one smoothing step of the kept pose toward the target
inline void HoverPoseStep(HoverPose& pose, const HoverPose& target) {
	pose.pitch += (target.pitch - pose.pitch) * HOVER_SMOOTH;
	pose.roll += (target.roll - pose.roll) * HOVER_SMOOTH;
}

}   // namespace KT1::Core::UnitAnim

#endif
