/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 crowd step cost: two copies that change no result (match option kt1crowdfast). Engine-free.

#ifndef KT1_CORE_MOVE_CROWD_CACHE_H
#define KT1_CORE_MOVE_CROWD_CACHE_H

#include <cstdint>

namespace KT1::Core::Move {

// where a unit in the quad field stands and how big it is, kept by unit id beside the quad lists, so a distance test need
// not read the unit. Written wherever the unit's position or radius is (CWorldObject, CSolidObject::Move)
struct QuadMirror {
	float x = 0.0f, z = 0.0f, r = 0.0f;
	// how far from its position any part of its collision volume can be, whichever way it faces: |mid point| + |offsets| +
	// the bounding radius. Written by the quad field: when the unit is filed and when its volume alone changes (VolumeChanged)
	float hull = 0.0f;
};

// no part of the volume, its bounding radius taken boundsScale times, is within radius of (x, z), whatever the heights.
// DESIGN: 1e-3 of the reach and 2 elmos more, so rounding never drops a unit the full test keeps
inline bool HullFar(const QuadMirror& m, float x, float z, float radius, float boundsScale) {
	const float reach = (radius + m.hull * (boundsScale > 1.0f ? boundsScale : 1.0f)) * 1.001f + 2.0f;
	const float dx = x - m.x, dz = z - m.z;
	return dx * dx + dz * dz >= reach * reach;
}

// the same for a rectangle: no part of the volume, so not its mid point either, is in it
inline bool HullOutside(const QuadMirror& m, float minX, float minZ, float maxX, float maxZ) {
	const float reach = m.hull * 1.001f + 2.0f;
	return (m.x < minX - reach) | (m.x > maxX + reach) | (m.z < minZ - reach) | (m.z > maxZ + reach);
}

// counts changes of the terrain a footprint test reads (heights, terrain types); a test remembered under an older count is
// dropped
inline uint32_t terrainVersion = 1;

} // namespace KT1::Core::Move

#endif
