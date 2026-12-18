/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: the terrain line-of-fire test a weapon's own target choice makes (HIT-LOF). No engine include.
//
// A candidate is passed over when terrain stands in the way of the shot. The line starts at the shooter's position (its
// ground origin) raised by twice its size along Z (the original reads Z here, not Y) and ends at the candidate's position
// raised by a quarter map unit. A weapon with no arc tests that one straight segment; an arcing weapon tests four
// segments that rise above the straight line by a fixed share of a quarter of its length, scaled by the arc: the curve
// peaks at the middle and lands on the end. Any segment that meets the terrain blocks. An airborne shooter is never
// blocked. Only the weapon's own choice is tested: an ordered target is not (PARITY:faf-re AI_TestForTerrainBlockage,
// CAiAttackerImpl::FindBestEnemy; docs/parity/hit-detection.md HIT-LOF).

#ifndef KT1_CORE_TARGET_TERRAIN_BLOCK_H
#define KT1_CORE_TARGET_TERRAIN_BLOCK_H

#include <cmath>
#include <string_view>

namespace KT1::Core::Targeting {

enum class LofArc : int { None = 0, Low = 1, High = 2 };

// PARITY:faf-re AI_TestForTerrainBlockage: the line starts raised by blueprint SizeZ x 2
constexpr float LOF_RISE_PER_SIZE_Z = 2.0f;
// PARITY:faf-re AI_TestForTerrainBlockage: the line ends 0.25 map units above the candidate's position
constexpr float LOF_END_RISE_MU = 0.25f;
// PARITY:faf-re kBallisticArcHeightFactors: each quarter's rise, a share of the quarter's length
constexpr float LOF_ARC_FACTORS[4] = { 0.707f, 0.293f, -0.293f, -0.707f };
// PARITY:faf-re AI_TestForTerrainBlockage: the low arc's rise is scaled by 0.5, any other arc's by 2.0
constexpr float LOF_LOW_ARC_SCALE = 0.5f;
constexpr float LOF_HIGH_ARC_SCALE = 2.0f;

// a weapon's customParams.arc: "low" and "high" are the original's LowArc and HighArc; anything else has no arc
inline LofArc LofArcOf(std::string_view arc) {
	if (arc == "low") return LofArc::Low;
	if (arc == "high") return LofArc::High;
	return LofArc::None;
}

// the points the line runs through, start first: 2 for no arc, 5 for an arc. Vec has float x, y, z. Float arithmetic in
// the original's order, so a point lands where the original's does.
template<class Vec>
int LofPoints(const Vec& start, const Vec& end, LofArc arc, Vec out[5]) {
	out[0] = start;
	if (arc == LofArc::None) {
		out[1] = end;
		return 2;
	}
	Vec q = start;
	q.x = (end.x - start.x) * 0.25f;
	q.y = (end.y - start.y) * 0.25f;
	q.z = (end.z - start.z) * 0.25f;
	const float qd = std::sqrt(((q.z * q.z) + (q.y * q.y)) + (q.x * q.x));
	const float scale = (arc == LofArc::Low) ? LOF_LOW_ARC_SCALE : LOF_HIGH_ARC_SCALE;
	for (int i = 0; i < 4; i++) {
		const Vec& p = out[i];
		Vec c = p;
		c.x = p.x + q.x;
		c.y = (LOF_ARC_FACTORS[i] * qd * scale) + (p.y + q.y);
		c.z = p.z + q.z;
		out[i + 1] = c;
	}
	return 5;
}

// true when terrain blocks the weapon's line to the candidate. shooterPos and targetPos are ground origins; rise is the
// shooter's SizeZ x LOF_RISE_PER_SIZE_Z and endRise LOF_END_RISE_MU, both in the positions' units. segBlocked(a, b) is
// true when the segment from a to b meets the terrain; the segments are tested in order and the first block ends the test.
template<class Vec, class SegBlocked>
bool TerrainBlocks(bool airborne, Vec shooterPos, float rise, Vec targetPos, float endRise, LofArc arc, SegBlocked&& segBlocked) {
	if (airborne)
		return false;
	shooterPos.y = rise + shooterPos.y;
	targetPos.y += endRise;
	Vec pts[5];
	const int n = LofPoints(shooterPos, targetPos, arc, pts);
	for (int i = 0; i + 1 < n; i++) {
		if (segBlocked(pts[i], pts[i + 1]))
			return true;
	}
	return false;
}

} // namespace KT1::Core::Targeting

#endif
