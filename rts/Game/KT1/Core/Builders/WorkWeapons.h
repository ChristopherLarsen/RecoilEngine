/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: a command unit's fitted weapons while it works (V19). No engine include: tested engine-free (Test/Builders).
// PARITY:lua ACUUnit.lua OnStartBuild and BuildDisable: a build or repair switches them off. They come back at the first
// half-second look that finds the unit neither building, repairing, enhancing nor reclaiming; reclaiming, capturing or
// enhancing alone switches nothing off. (The arm's gun and the overcharge have rules of their own.)

#ifndef KT1_CORE_BUILDERS_WORKWEAPONS_H
#define KT1_CORE_BUILDERS_WORKWEAPONS_H

#include <cstdint>

namespace KT1::Core::Builders {

// `look`: 0 while the weapons are on, else the frame of the next look; returns the new one. `building`: building or
// repairing now. `busy`: reclaiming or enhancing now, read at a look only
inline int32_t WorkOff(int32_t look, int32_t frame, int32_t every, bool building, bool busy) {
	if (look != 0 && frame < look) return look;
	return building || (look != 0 && busy) ? frame + every : 0;
}

} // namespace KT1::Core::Builders

#endif
