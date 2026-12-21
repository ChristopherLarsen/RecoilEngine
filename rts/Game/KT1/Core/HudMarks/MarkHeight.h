/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The height a world mark stands at over water, engine-free. The ground argument is the raw terrain height (the sea floor
// under water); the water plane is height 0.

#ifndef KT1_CORE_HUD_MARKS_MARK_HEIGHT_H
#define KT1_CORE_HUD_MARKS_MARK_HEIGHT_H

#include <algorithm>

namespace KT1::Core::HudMarks {

// PARITY: pings, markers, waypoints and formation previews stand on the water surface, as the original's cursor point does
inline float MarkHeight(float ground) { return std::max(ground, 0.0f); }

// PARITY: a build site stands on the surface, except a structure of the sea bed, which stands on the floor
inline float SiteHeight(float ground, bool floats) { return floats ? MarkHeight(ground) : ground; }

} // namespace KT1::Core::HudMarks

#endif
