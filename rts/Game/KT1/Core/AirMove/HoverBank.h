/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: velocity-change banking for hovering aircraft (03-065).

#ifndef KT1_CORE_AIRMOVE_HOVER_BANK_H
#define KT1_CORE_AIRMOVE_HOVER_BANK_H

#include <algorithm>
#include "Game/KT1/Core/UnitScript/Desc.h"

namespace KT1::Core::AirMove {

// The rotor descriptor already selects whether it pitches into forward acceleration.
// Preserve the old both-axis behaviour for aircraft without that setting.
inline bool BankForward(std::string_view descriptor) {
	const auto d = UnitScript::Parse(descriptor);
	return !d.Has("a_pfwd") || d.Is1("a_pfwd");
}

struct BankSlope { float x, z; };

// The horizontal change in velocity over one frame and the gravity gained over
// that same frame are both in elmos/frame. Their ratio is independent of sim rate.
inline BankSlope HoverBank(float dx, float dz, float forwardX, float forwardZ, bool pitch,
                            float factor, float gravity, float height, float cruiseHeight) {
	if (factor <= 0 || gravity <= 0 || height <= 0 || cruiseHeight <= 0) return {0, 0};
	if (!pitch) {
		const float along = dx * forwardX + dz * forwardZ;
		dx -= along * forwardX;
		dz -= along * forwardZ;
	}
	const float scale = factor * std::min(1.0f, height / cruiseHeight) / gravity;
	return {dx * scale, dz * scale};
}

} // namespace KT1::Core::AirMove

#endif
