/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: how the build arms of The Grey's land factories stand. The models rest with the heads right over the pad, which
// hides the build beam and touches a tall product. A finished factory holds them up and back over their own corners and works from
// there, so a product is built, and drives out under them by any ramp, without an arm near it. No engine include: the adapter passes
// the engine's maths.
//
// An arm stands in a corner and bends in the upright plane from its corner to the middle of the pad, so its joints turn about one
// level hinge across that plane, which is no piece axis. Each pose is that turn written as the engine's piece angles.

#ifndef KT1_CORE_UNITANIM_RAISEDARM_H
#define KT1_CORE_UNITANIM_RAISEDARM_H

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "Game/KT1/Core/UnitAnim/FoldArm.h"

namespace KT1::Core::UnitAnim::RaisedArm {

using FoldArm::Angles;
using FoldArm::PI;
using FoldArm::RAD;
using FoldArm::Track;

enum Piece { YAW, ARM, ARM2, ARM3, WRIST, N_PIECE };
inline constexpr std::array<const char*, N_PIECE> NAMES = {"arm_yaw", "arm", "arm2", "arm3", "wrist"};
inline constexpr std::array<const char*, 4> SUFFIXES = {"", "_r", "_fl", "_fr"};   // DESIGN: back left, back right, front left, front right
inline constexpr const char* RAM_BODY = "ram1_body";   // the T1 factory's cylinder, between arm2 and arm3
inline constexpr const char* RAM_ROD = "ram1_rod";

// DESIGN: degrees from the model's rest pose; a positive turn lowers the far end toward the pad. One arm reaches the middle of the
// pad, two and four stop short of it. Lowest point over the ways out: 13.4 elmos above the ground; the tallest product reaches 10.2
inline constexpr std::array<float, N_PIECE> ONE_ARM = {0, -32, -16, 40, -25};
inline constexpr std::array<float, N_PIECE> MORE_ARMS = {0, -24, -12, 24, -25};
inline constexpr std::array<float, N_PIECE> REACH = {0, 0, 0, 5, -3};   // DESIGN: degrees more at the far end of the work swing
inline constexpr float YAW_SWING = 5;    // DESIGN: degrees to each side while working
inline constexpr float RAISE_S = 0.5f;   // DESIGN: seconds up or down. The Upgrade clips first move an arm after 0.63 s

inline bool Model(std::string_view model) {
	return model == "t1_fac_land_y" || model == "t2_fac_land_y" || model == "t2_sfac_land_y" || model == "t3_fac_land_y" || model == "t3_sfac_land_y";
}

// one sim step: up (a finished factory that is not being upgraded), working (its product's progress moves), swing (radians a step)
inline void Step(Track& t, bool up, bool working, float swing, float stepsPerSecond) {
	const float step = 1.0f / (RAISE_S * stepsPerSecond);
	t.open = std::clamp(t.open + (up ? step : -step), 0.0f, 1.0f);
	if (t.open <= 0.0f) t.phase = 0;
	if (!up || !working || t.open < 1.0f) return;
	t.phase += swing;
	if (t.phase >= 2 * PI) t.phase -= 2 * PI;
}

// the piece angles of a turn by `angle` about the hinge of the arm in the corner (sideX, sideZ), each -1 or 1
template<class Maths> Angles Hinge(float angle, float sideX, float sideZ, const Maths& m) {
	constexpr float HALF_ROOT = 0.70710678f;   // DESIGN: the corners lie on the diagonals
	return FoldArm::HingeAbout(angle, -sideZ * HALF_ROOT, sideX * HALF_ROOT, m);
}

// radians from rest about the hinge (YAW: about the upright axis)
template<class Maths> float Turn(const Track& t, int piece, bool oneArm, float sideX, float sideZ, const Maths& m) {
	if (piece == YAW) return t.open * YAW_SWING * RAD * m.Sin(t.phase) * sideX * sideZ;   // the arms of one factory swing as mirror images
	const float reach = (1.0f - m.Cos(t.phase)) * 0.5f;
	return t.open * ((oneArm ? ONE_ARM : MORE_ARMS)[piece] + REACH[piece] * reach) * RAD;
}

template<class Maths> Angles Pose(const Track& t, int piece, bool oneArm, float sideX, float sideZ, const Maths& m) {
	const float turn = Turn(t, piece, oneArm, sideX, sideZ, m);
	return piece == YAW ? Angles{0, turn, 0} : Hinge(turn, sideX, sideZ, m);
}

// The cylinder in the arm's plane: `out` from the pad's middle to the corner, `up`. Both its ends are pieces of arm2, but the rod is
// fixed to arm3, so as arm3 turns the rod follows the place on it and both halves point along the new line between the ends.
struct Spot { float out = 0, up = 0; };
struct Ram { Spot rod; float turn = 0; };   // the rod's new place, and the turn of both halves about the hinge
template<class Maths> Ram Cylinder(Spot body, Spot rod, Spot arm3, float arm3Turn, const Maths& m) {
	const float s = m.Sin(arm3Turn), c = m.Cos(arm3Turn);
	const float x = rod.out - arm3.out, y = rod.up - arm3.up;
	const Spot at = {arm3.out + x * c - y * s, arm3.up + x * s + y * c};
	const float ax = rod.out - body.out, ay = rod.up - body.up, bx = at.out - body.out, by = at.up - body.up;
	return {at, m.Atan2(ax * by - ay * bx, ax * bx + ay * by)};
}

} // namespace KT1::Core::UnitAnim::RaisedArm

#endif
