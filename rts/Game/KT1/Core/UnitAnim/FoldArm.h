/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the third arm of the Arachnid T3 land factory (Brood Chamber R1). It rests folded beside the exit, opens over the
// pad while a product is built and folds before the product drives out. No engine include: the adapter passes the engine's maths.
//
// Every joint but the yaw turns about one slanted hinge, which is no piece axis: a turn about x would twist the arm. So one share of
// the way open drives all the pieces, and each pose is the hinge turn written as the engine's piece angles (yaw, pitch, roll order).

#ifndef KT1_CORE_UNITANIM_FOLDARM_H
#define KT1_CORE_UNITANIM_FOLDARM_H

#include <algorithm>
#include <array>
#include <cmath>

namespace KT1::Core::UnitAnim::FoldArm {

enum Piece { YAW, HUMERUS, ARM, WRIST, CYLINDER, ROD, N_PIECE };
inline constexpr std::array<const char*, N_PIECE> NAMES = {"arm_yaw_c", "humerus_c", "arm_c", "wrist_c", "cylinder_c", "rod_c"};

inline constexpr float PI = 3.14159265358979f;
inline constexpr float RAD = PI / 180.0f;
// DESIGN: the hinge of Brood Chamber R1 in model axes (right-hand rule); it is level, so it has no y part
inline constexpr float HINGE_X = -0.7314f, HINGE_Z = -0.6820f;
// DESIGN: degrees from the folded pose, when open and at the far end of the work swing (the model's own build clip)
inline constexpr std::array<float, N_PIECE> OPEN = {0, 22, -42, 12, 22.2f, 0.2f};
inline constexpr std::array<float, N_PIECE> REACH = {0, 27, -43, 6, 27.5f, 0.5f};
inline constexpr float YAW_SWING = 7;      // DESIGN: degrees to each side while working
inline constexpr float WIDEST = 43;        // DESIGN: the largest turn of any piece, degrees
inline constexpr float FOLD_SPEED = 4;     // DESIGN: radians a second at the widest piece: folded in 0.19 s, inside move_off_delay (0.2 s)
inline constexpr float OPEN_S = 29.0f / 30.0f;   // DESIGN: seconds to open (the build clip's frames 5 to 34)

struct Track {
	float open = 0;    // 0 folded, 1 open
	float phase = 0;   // the work swing, radians
};

// one sim step: holding (a product on the pad), working (its progress moves), swing (radians of the work swing a step)
inline void Step(Track& t, bool holding, bool working, float swing, float stepsPerSecond) {
	if (holding) {
		t.open = std::min(1.0f, t.open + 1.0f / (OPEN_S * stepsPerSecond));
		if (working && t.open >= 1.0f) {
			t.phase += swing;
			if (t.phase >= 2 * PI) t.phase -= 2 * PI;
		}
		return;
	}
	t.open = std::max(0.0f, t.open - FOLD_SPEED / (WIDEST * RAD * stepsPerSecond));
	if (t.open <= 0.0f) t.phase = 0;
}

struct Angles { float x = 0, y = 0, z = 0; };

// the piece angles of a turn by `angle` about the level hinge (hingeX, 0, hingeZ); Maths has Sin, Cos, Asin and Atan2
template<class Maths> Angles HingeAbout(float angle, float hingeX, float hingeZ, const Maths& m) {
	if (angle == 0.0f) return {};
	const float s = m.Sin(angle * 0.5f), w = m.Cos(angle * 0.5f);
	const float x = hingeX * s, z = hingeZ * s;
	return {m.Asin(std::clamp(2.0f * w * x, -1.0f, 1.0f)), m.Atan2(2.0f * x * z, w * w - x * x + z * z), m.Atan2(2.0f * w * z, w * w - x * x - z * z)};
}

template<class Maths> Angles Hinge(float angle, const Maths& m) { return HingeAbout(angle, HINGE_X, HINGE_Z, m); }

template<class Maths> Angles Pose(const Track& t, int piece, const Maths& m) {
	if (piece == YAW) return {0, t.open * YAW_SWING * RAD * m.Sin(t.phase), 0};
	const float reach = (1.0f - m.Cos(t.phase)) * 0.5f;
	return Hinge(t.open * (OPEN[piece] + (REACH[piece] - OPEN[piece]) * reach) * RAD, m);
}

} // namespace KT1::Core::UnitAnim::FoldArm

#endif
