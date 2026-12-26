/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: Reach - may a builder work on a target from where it stands (assist, repair, upgrade, shield top-up).
// The original measures the gap between the two bodies, not between their centres: planar distance less the larger
//   footprint side of the builder and less the larger skirt side of the target. Work may start while that gap is at most
//   the builder's build distance and goes on while it is at most twice that (audit-engineer-assist, rows "reach formula"
//   and "leash while working"; PARITY:faf-re CUnitRepairTask).
// Sides are footprint squares; a square is 8 elmos, as is a map unit (REQ OUT-0001). The engine's unit defs carry no
//   skirt: the target's footprint stands for it. Build distances are elmos.
// Float operations only in a fixed order, std::sqrt (correctly rounded): the same answer on every client. No engine
//   include, no allocation.

#ifndef KT1_CORE_COMMON_REACH_H
#define KT1_CORE_COMMON_REACH_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KT1::Core::Reach {

constexpr float SQUARE = 8.0f;      // REQ OUT-0001: elmos of a footprint square and of a map unit
constexpr float LEASH = 2.0f;       // PARITY:faf-re CUnitRepairTask: work goes on up to twice the build distance

// the larger side of a footprint, in elmos
inline float Side(int32_t xsize, int32_t zsize) {
	return static_cast<float>(std::max(std::max(xsize, zsize), int32_t(0))) * SQUARE;
}

// the same from what the engine stores. A mobile unit's footprint is counted in cells of two squares and rounded up to them, so
// its stored size is twice the original's or more: the exact squares its def names (pm_fp_x, pm_fp_z) count, else half the
// stored size. A structure's size, and one whose def counts squares itself, is right as it is.
inline float BodySide(int32_t xsize, int32_t zsize, bool mobile, bool countsSquares, int32_t exactX, int32_t exactZ) {
	if (!mobile) return Side(xsize, zsize);
	if (exactX > 0 && exactZ > 0) return Side(exactX, exactZ);
	return countsSquares ? Side(xsize, zsize) : Side(xsize / 2, zsize / 2);
}

// How many cells a mobile builder takes along one side when it looks for a place to stand: its body, rounded up to whole cells
// (PARITY:faf-re REntityBlueprint.cpp:119-122, 167-172). stored: squares in the engine, twice the original's for a unit of one cell; exact: the
// squares its def names (pm_fp_x, pm_fp_z), 0 for none; body: the body's length, elmos (supcom_footprint_x, _z). A def that names no squares
// (a commander: 1.2 map units, two cells, UEL0001_unit.bp) keeps its stored size
inline int32_t Cells(int32_t stored, int32_t exact, float body) {
	if (exact <= 0) return stored;
	return std::max(exact, static_cast<int32_t>(std::ceil(body / SQUARE)));
}

// the gap between the two bodies, elmos; dx, dz from the target to the builder
inline float Gap(float dx, float dz, float builderSide, float targetSide) {
	return std::sqrt(dx * dx + dz * dz) - builderSide - targetSide;
}

// PARITY:faf-re CUnitRepairTask: work may start
inline bool Starts(float gap, float buildDistance) { return gap <= buildDistance; }
// whether a builder reaches a body from where it stands; dx, dz from the target to the builder
inline bool Reaches(float dx, float dz, float builderSide, float targetSide, float buildDistance) {
	return Starts(Gap(dx, dz, builderSide, targetSide), buildDistance);
}
// the same for a helper that may stand guard: the engine walks a guard up to its build distance from `standOff`, the
// target's build radius, which can be more than the two footprints
inline bool Helps(float dx, float dz, float builderSide, float targetSide, float buildDistance, float standOff) {
	return Reaches(dx, dz, builderSide, std::max(targetSide, standOff - builderSide), buildDistance);
}

// PARITY:faf-re CUnitRepairTask: work already under way goes on
inline bool Keeps(float gap, float buildDistance) { return gap <= LEASH * buildDistance; }

// The engine asks "centre distance <= build distance + radius": the radius that makes this the rule above. dy: the height
// between the two when the engine measures in three dimensions (the original never does), else 0
// limit: the gap allowed, elmos
inline float RadiusFor(float limit, float buildDistance, float builderSide, float targetSide, float dy) {
	const float flat = limit + builderSide + targetSide;
	return std::sqrt(flat * flat + dy * dy) - buildDistance;
}

inline float Radius(float buildDistance, float builderSide, float targetSide, float dy, bool working) {
	return RadiusFor(buildDistance * (working ? LEASH : 1.0f), buildDistance, builderSide, targetSide, dy);
}

// A capture asks for no build distance: the unit walks in until the gap is 5 map units and gives up past 10. Reclaim takes the
// build distance, at the start and while it works. Both count the target's footprint, not its skirt.
constexpr float CAPTURE_START = 5.0f * SQUARE;    // PARITY:faf-re CUnitCaptureTask.cpp:316
constexpr float CAPTURE_KEEP = 10.0f * SQUARE;    // PARITY:faf-re CUnitCaptureTask.cpp:310, 342
// PARITY:faf-re CUnitReclaimTask.cpp:523-535, 552-557: a builder walks up to the build distance, on a patrol too. Where that walk
// ends short of a wreck, a patrol still starts within the guard scan radius, and stays on it. A unit is always held to the build distance
inline float ReclaimLimit(float buildDistance, float guardScan, bool wreck, bool patrol, bool walked) {
	return (wreck && patrol && walked) ? std::max(buildDistance, guardScan) : buildDistance;
}
inline float CaptureLimit(bool working) { return working ? CAPTURE_KEEP : CAPTURE_START; }

// one call for a site: working says whether the builder worked on this target last time
inline bool InReach(float gap, float buildDistance, bool working) {
	return working ? Keeps(gap, buildDistance) : Starts(gap, buildDistance);
}

}  // namespace KT1::Core::Reach

#endif
