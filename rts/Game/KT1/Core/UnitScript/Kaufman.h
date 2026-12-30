/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DESIGN (2026-12-29): T1-NAV-FRIG-A R1. All distances in hull-local elmos, +Z forward.
#pragma once

#include <algorithm>

namespace KT1::Core::UnitScript::Kaufman {
constexpr float FORE_STROKE = 0.20f;   // recoil1 slides within the 0.293-radius crosshead
constexpr float AFT_STROKE = 0.025f;   // the whole pitch piece rides between fixed cheeks
constexpr float HALF_SPACING = 0.105f;

// Clip a forward ray against one pair of parallel planes. Contact counts as a hit.
inline bool Clip(float p, float d, float lo, float hi, float& enter, float& leave) {
	if (d == 0) return p >= lo && p <= hi;
	const float a = (lo - p) / d, b = (hi - p) / d;
	enter = std::max(enter, std::min(a, b));
	leave = std::min(leave, std::max(a, b));
	return enter <= leave;
}

template<class Vec>
bool HitsStack(const Vec& p, const Vec& d) {
	// The shield slopes toward the bow. A square box at deck width would
	// wrongly block elevated shots over the rim. Bound the thin whip separately.
	constexpr float SLOPE = 0.154f;
	const float z = p.z - SLOPE * (p.y - 4.44f);
	// Both aft corners are chamfered. Their support planes keep the
	// quartering shots clear as the shield narrows toward its top.
	const float corner = 0.25f * (p.y - 4.44f) - p.z;
	const float change = 0.25f * d.y - d.z;
	float enter = 0, leave = 1.0e30f;
	if (Clip(p.x, d.x, -1.26f, 1.26f, enter, leave) &&
	    Clip(p.y, d.y, 4.43f, 6.57f, enter, leave) &&
	    Clip(z, d.z - SLOPE * d.y, -6.76f, -3.90f, enter, leave) &&
	    Clip(corner - p.x, change - d.x, 0, 7.78f, enter, leave) &&
	    Clip(corner + p.x, change + d.x, 0, 7.78f, enter, leave)) return true;
	enter = 0;
	leave = 1.0e30f;
	return Clip(p.x, d.x, -0.06f, 0.06f, enter, leave) &&
	       Clip(p.y, d.y, 6.38f, 7.66f, enter, leave) &&
	       Clip(p.z, d.z, -5.40f, -5.28f, enter, leave);
}

// One logical muzzle between two visible tubes. Fire tolerance lets the
// launch solution differ from the current bore while the turret is slewing.
template<class Vec>
bool Blocked(const Vec& tip, const Vec& bore, const Vec& side, const Vec& launch) {
	return HitsStack(tip, launch) || HitsStack(tip, bore) ||
	       HitsStack(tip - side * HALF_SPACING, bore) || HitsStack(tip + side * HALF_SPACING, bore);
}
}
