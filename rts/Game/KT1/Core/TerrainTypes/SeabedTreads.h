/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TerrainTypes core: no tread marks on the seabed (tread-seabed). Engine-free.
// The original lays tread splats from the movement-effects table of the unit's layer; the Seabed layer has none,
// so an amphibious unit leaves tracks on land and stops leaving them once the ground under it is below the water.
// Stock Recoil kept laying them under water whenever the unit touched the ground.

#ifndef KT1_CORE_TERRAINTYPES_SEABEDTREADS_H
#define KT1_CORE_TERRAINTYPES_SEABEDTREADS_H

namespace KT1::Core::TerrainTypes {

// groundHeight: the ground under the tread; waterLevel: the water surface (0 in this engine)
inline bool TreadsOnGround(float groundHeight, float waterLevel = 0.0f) {
	return groundHeight >= waterLevel;
}

} // namespace KT1::Core::TerrainTypes

#endif
