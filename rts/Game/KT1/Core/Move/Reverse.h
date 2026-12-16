/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ground steering, 03-111. Distances in elmos, alignment to the final goal.

#pragma once

namespace KT1::Core::Move {

inline constexpr float BackUpDistance(float explicitDistance, float reverseDistance, float fallback)
{
	if (explicitDistance >= 0.0f)
		return explicitDistance;
	return reverseDistance > 0.0f ? reverseDistance : fallback;
}

inline constexpr bool ReverseMayStart(bool backing, float speed, float topSpeed)
{
	return backing || speed < 0.5f * topSpeed; // PARITY:03-111 only start below half speed
}

enum class ReverseChoice { Forward, Straight, Swing, CheckClearance };

// Only the last choice needs the engine's footprint probe. A blocked turn may
// require backing out even for a distant goal, subject to the same speed gate.
inline constexpr ReverseChoice SelectReverse(float distance, float alignment, float backUpDistance, bool mayStart, bool swinging)
{
	constexpr float straight = -0.5f; // PARITY:03-111 more than 120 degrees off the front
	constexpr float swingEnd = 0.16f; // PARITY:03-111 drive forwards within about 81 degrees
	constexpr float check = 0.866f;   // PARITY:03-111 test room only in turns over about 30 degrees
	if (distance <= 1e-3f || (!swinging && !mayStart))
		return ReverseChoice::Forward;
	if (swinging) {
		if (alignment < swingEnd)
			return ReverseChoice::Swing;
	} else if (distance <= backUpDistance && alignment < 0.0f) {
		return alignment < straight ? ReverseChoice::Straight : ReverseChoice::Swing;
	}
	return alignment < check ? ReverseChoice::CheckClearance : ReverseChoice::Forward;
}

} // namespace KT1::Core::Move
