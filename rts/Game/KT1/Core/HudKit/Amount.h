/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HUD: how an amount of mass or energy reads (docs/engine/rules/ecoscale.md), the same in both interfaces. Not for damage,
// speed or health (UnitText.h CardNumber).
//   one decimal at most, and none when it is zero: 0.5, 13.3, 28
//   whole from 100 up; something above zero never reads 0: "<0.1"
//   always the full number, thousands with a comma: 17,500 (owner 2027-01-01: no k or M on anything a player reads)
// Round an amount last: add up the exact ones first. No engine include.
#ifndef KT1_CORE_HUDKIT_AMOUNT_H
#define KT1_CORE_HUDKIT_AMOUNT_H

#include <cmath>
#include <string>

#include "Format.h"

namespace KT1::Core::HudKit {

constexpr float AMOUNT_WHOLE = 100.0f;   // DESIGN: no decimal from here up
constexpr float AMOUNT_LEAST = 0.05f;    // DESIGN: under it one decimal reads 0
constexpr float AMOUNT_NOISE = 1e-3f;    // DESIGN: 0.45 booked in ten parts is a hair under 0.45 and still reads 0.5

// to the nearest tenth, a half up, without a decimal that is zero
inline std::string Tenths(float v) {
	const float tenths = std::floor(v * 10.0f + 0.5f + AMOUNT_NOISE);
	return std::fmod(tenths, 10.0f) == 0.0f ? Fmt("%.0f", tenths / 10.0f) : Fmt("%.1f", tenths / 10.0f);
}
// nothing to show: a net figure this small is rounding
inline bool NoAmount(float v) { return !(std::fabs(v) >= AMOUNT_LEAST - AMOUNT_NOISE); }

// v at 0 or above
inline std::string AmountText(float v) {
	if (!(v > 0.0f)) return "0";
	if (NoAmount(v)) return "&lt;0.1";
	if (v < AMOUNT_WHOLE - AMOUNT_LEAST) return Tenths(v);
	return Separated(Fmt("%.0f", std::floor(v + 0.5f)));
}
// a change, with its sign: "+0.5", "-13.3", "0"
inline std::string SignedAmount(float v) {
	if (NoAmount(v)) return "0";
	return (v > 0.0f ? "+" : "-") + AmountText(std::fabs(v));
}

} // namespace KT1::Core::HudKit

#endif
