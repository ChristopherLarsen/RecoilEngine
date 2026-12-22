/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: how far a winged aircraft leans into a turn (MOV-016 v12 R3a, R3b). Presentation: it never changes the path.
// PARITY: faf-re CUnitMotion.cpp, the winged wing-up vector (BankFactor, forward alignment, NormalTurn's eighth power).
#pragma once

#include <algorithm>

namespace KT1::Core::AirMove {

inline constexpr float TAIL_CHASE_BANK = 10.0f;   // PARITY: the bank factor is ten times larger in a tail chase
inline constexpr float BANK_RESPONSE = 4.0f;      // DESIGN: per second, how fast the lean follows its target (R3b leaves it free)

/// the tangent of the target bank angle; `alignment` is the cosine between the heading and the way to the aim point
inline float BankTarget(float alignment, float factor, bool tailChase) {
	float a = std::clamp(alignment, 0.0f, 1.0f);
	if (tailChase) {
		a *= a;
		a *= a;
		a *= a;
		factor *= TAIL_CHASE_BANK;
	}
	return std::max(0.0f, factor) * (1.0f - a);
}

} // namespace KT1::Core::AirMove
