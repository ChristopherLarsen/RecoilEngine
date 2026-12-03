/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the crawler belts (scripts/pm/loco.lua, Mobile Fortress R2). A rigid belt run advances one shoe pitch, then the
// next identical shoe takes its place; the lower run stays planted as the chassis moves.

#ifndef KT1_CORE_UNITSCRIPT_CRAWLER_H
#define KT1_CORE_UNITSCRIPT_CRAWLER_H

#include <cmath>

namespace KT1::Core::UnitScript {

struct CrawlerRun { int lower = -1, upper = -1, front = -1, back = -1; };

constexpr float CRAWLER_RADIUS = 1.17f * 1.25f;                                                                       // DESIGN: loco.lua, the belt wheel
constexpr float CRAWLER_PITCH = (4 * 4.35f * 1.25f + 2.0f * 3.14159265358979323846f * CRAWLER_RADIUS) / 58;   // DESIGN: loco.lua, the belt's length over its shoes

// the way gone, brought into half a pitch either way
inline float CrawlerPhase(float travel) {
	const float x = travel + CRAWLER_PITCH / 2;
	return x - std::floor(x / CRAWLER_PITCH) * CRAWLER_PITCH - CRAWLER_PITCH / 2;
}

} // namespace KT1::Core::UnitScript

#endif
