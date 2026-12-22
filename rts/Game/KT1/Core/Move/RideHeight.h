/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the height a floating hull rides at (MOV-011 R1, R2), engine-free, tested in Test/Move. The water surface is at 0.
// PARITY (faf-re, read for reference): a hull on the water layer is put on the surface when it is created, and again each tick,
// or on the ground where that is higher (Entity::GetStartingLayer, IUnit::CalcSpawnElevation, CUnitMotion::SnapToWater). How it
// came there, spawned, built, dropped or raised again from its wreck, plays no part.
// Not taken over: the original keeps such a hull 0.25 map units above the ground, which shows only ashore and in water shallower
// than that; no ship class may enter water that shallow.

#ifndef KT1_CORE_MOVE_RIDE_HEIGHT_H
#define KT1_CORE_MOVE_RIDE_HEIGHT_H

namespace KT1::Core::Move {

// terrain: the ground's height under the hull; waterline: how deep the hull's origin lies in the water (0 for every hull of ours)
inline constexpr float RideHeight(float terrain, float waterline) {
	const float surface = (terrain <= 0.0f) ? -waterline : 0.0f;
	return (terrain < surface) ? surface : terrain;
}

} // namespace KT1::Core::Move

#endif
