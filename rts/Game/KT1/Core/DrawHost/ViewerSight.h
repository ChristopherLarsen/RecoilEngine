/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host: what an enemy unit's sight bits let the viewer know. Engine-free; Host/ViewerRules.h checks the bits.

#ifndef KT1_CORE_DRAWHOST_VIEWERSIGHT_H
#define KT1_CORE_DRAWHOST_VIEWERSIGHT_H

namespace KT1::Core::DrawHost {

// the engine's LOS_INLOS, LOS_INRADAR, LOS_PREVLOS and LOS_CONTRADAR
inline constexpr int SIGHT_NOW = 1, SIGHT_RADAR = 2, SIGHT_BEFORE = 4, SIGHT_TRACKED = 8;

// REQ INT-006 v4 R1, DS-000116: a structure once seen stays known after sight and radar are both gone (the intel rule
// leaves it the "seen before" bit alone); a mobile unit is forgotten.
constexpr bool Remembered(int sight, bool immobile) { return immobile && (sight & SIGHT_BEFORE) != 0; }

// seen before, and still known: tracked since, or a remembered structure
constexpr bool KnownBefore(int sight, bool immobile) {
	return (sight & (SIGHT_BEFORE | SIGHT_TRACKED)) == (SIGHT_BEFORE | SIGHT_TRACKED) || Remembered(sight, immobile);
}

// the unit exists for the viewer
constexpr bool Exists(int sight, bool immobile) { return (sight & (SIGHT_NOW | SIGHT_RADAR)) != 0 || Remembered(sight, immobile); }

// its type is known
constexpr bool TypeKnown(int sight, bool immobile) { return (sight & SIGHT_NOW) != 0 || KnownBefore(sight, immobile); }

} // namespace KT1::Core::DrawHost

#endif
