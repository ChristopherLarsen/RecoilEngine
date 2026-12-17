/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

namespace KT1::Core::Move {
	// Initialized before dispatch, just like the HAPFS point probe.
	inline bool drySpeedProbe=false;

	// GroundSpeedMod on land when GetDepthMod returns exactly one.
	// Keep the original division and final terrain multiply in order.
	inline bool DryGround(float h,float depthStart) {
		return h>=0.f && h > -depthStart;
	}
	inline float LandSpeed(float height,float slope,float maxSlope,float depth,float slopeMod) {
		if (slope>maxSlope || -height>depth) return 0.f;
		return 1.f/(1.f+slope*slopeMod);
	}


// A single-file opening containing the centre has width <= maxOpen. Either
// bounding wall is therefore at most maxOpen cells away. A terrain-only
// boundary (including the edge of the map) cannot supply a structure.
template<class HasImmobile>
inline bool PossibleStructureWall(int centre, int extent, int maxOpen, HasImmobile hasImmobile)
{
	if (centre < 0 || centre >= extent)
		return false;
	const int lo = centre > maxOpen ? centre - maxOpen : 0;
	const int hi = extent - 1 - centre > maxOpen ? centre + maxOpen : extent - 1;
	for (int i = lo; i <= hi; ++i) {
		if (i != centre && hasImmobile(i))
			return true;
	}
	return false;
}

// Only called for two in-map HAPFS nodes with point footprints. The stock
// difference probe takes one query stamp even on empty ground. The midpoint
// probe never takes a stamp. An occupied cell always needs the full rules.
template<class Empty, class TakeStamp>
inline bool ClearPointStep(int x, int z, int nx, int nz, Empty empty, TakeStamp takeStamp)
{
	if (!empty(nx, nz) || !empty((x + nx) / 2, (z + nz) / 2))
		return false;
	takeStamp();
	return true;
}

} // namespace KT1::Core::Move
