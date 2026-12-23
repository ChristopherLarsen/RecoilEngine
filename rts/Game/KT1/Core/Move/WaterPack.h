/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the water pack (Q-WATERPACK). No engine include: tested engine-free (Test/Move).
// Three rules the per-unit water keys drive:
//  - an amphibious unit changes layer between Land and Seabed at its own depth (customParams
//    supcom_seabed_switch_depth, from profile.move.seabed_switch_depth); back to Land above it (MOV-009 R8);
//  - a land-only unit may enter water up to its wade depth (movedef maxWaterDepth, from profile.move.wade_depth);
//    0 means it stops at the shoreline;
//  - a hover or amphibious unit in water or on the seabed moves at its factor times its land speed
//    (customParams supcom_water_speed_factor, from profile.move.water_speed_factor); ships and submarines keep theirs.

#ifndef KT1_CORE_MOVE_WATERPACK_H
#define KT1_CORE_MOVE_WATERPACK_H

namespace KT1::Core::Move {

inline constexpr float WATER_SPEED_FACTOR_MIN = 0.01f;   // DESIGN: a bad factor can never stop the unit

// the unit's layer after this step: Seabed from depth >= switchDepth, Land again below it (one threshold, like the
// original's raised water surface; no latch).
// switchDepth <= 0: the unit has no own depth and follows the water line (the caller keeps that stock rule).
inline bool NextOnSeabed(bool onSeabed, float depth, float switchDepth) {
	if (switchDepth <= 0.0f)
		return depth > 0.0f;
	(void)onSeabed;
	return depth >= switchDepth;
}

// Layer queries can precede the first move update, or follow a position change while idle.
inline bool SeabedAtHeight(float terrainHeight, float switchDepth) {
	return NextOnSeabed(false, -terrainHeight, switchDepth);
}

// does water of this depth block a land unit with this wade depth (0: blocked at the shoreline)
inline bool WaterBlocksLand(float depth, float wadeDepth) {
	return depth > 0.0f && depth > wadeDepth;
}

// 03-120: a walking hull's land factor applies once to its normal sailing speed.
inline float WaterSpeedFactor(bool inWaterLayer, bool shipOrSub, float factor, float landFactor = 1.0f) {
	if (shipOrSub)
		return 1.0f;
	if (!inWaterLayer)
		return (landFactor < WATER_SPEED_FACTOR_MIN)? WATER_SPEED_FACTOR_MIN: landFactor;
	// recheck 03-062: a factor below 1 acts twice in the original (once in the unit attributes, once more in the steering cap), so it squares
	const float applied = (factor < 1.0f)? factor * factor: factor;
	return (applied < WATER_SPEED_FACTOR_MIN)? WATER_SPEED_FACTOR_MIN: applied;
}

// A walking ship wades: over a bed less deep than three times its layer change offset it goes at the share depth / (3 x offset),
// at least half (CAiPathSpline.cpp:1365-1377; only for an offset beyond half a map unit). Elmos; offset < 0.
inline float WadeShare(float terrainHeight, float layerChangeOffset) {
	constexpr float OFFSET_LEAST = -4.0f;   // half a map unit
	if (layerChangeOffset >= OFFSET_LEAST)
		return 1.0f;
	const float limit = layerChangeOffset * 3.0f;
	if (terrainHeight <= limit || terrainHeight >= 0.0f)
		return 1.0f;
	const float share = terrainHeight / limit;
	return (share > 0.5f)? share: 0.5f;
}

} // namespace KT1::Core::Move

#endif
