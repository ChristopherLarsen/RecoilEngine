/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: a player's repair, capture or reclaim of one unit walks to it once and never drives after it (OR9b). No engine
// include: tested engine-free (Test/Builders). A guard's own steps (internal orders) do not ask here.
// PARITY:faf-re CUnitRepairTask.cpp:397-403 (a finished target that moves ends the task, at the order and on arrival; during
// the walk the task sleeps), CUnitCaptureTask.cpp:306-345 (one walk; more than 10 map units on arrival or during the capture
// ends it), CUnitReclaimTask.cpp:600, 688 (a unit past the build reach ends it).

#ifndef KT1_CORE_BUILDERS_WORKTARGET_H
#define KT1_CORE_BUILDERS_WORKTARGET_H

#include <cstdint>

#include "Game/KT1/Core/Common/Reach.h"

namespace KT1::Core::Builders {

constexpr float CAPTURE_GAP_MU = Reach::CAPTURE_KEEP / Reach::SQUARE;

enum class WorkOn : uint8_t { Repair, Capture, Reclaim };
enum class WorkStep : uint8_t {
	Go,     // walk up to it where it is now, or work on it
	Keep,   // go on as before: the walk to where it stood, or the place it works from
	End     // the order ends
};
struct WorkTargetFacts {
	bool first = false;      // the order's first step
	bool walking = false;    // still on its walk
	bool shifted = false;    // the target is no longer where the walk was aimed or the last work was done
	bool inReach = false;
	bool working = false;    // it is being captured by this unit
	bool refused = false;    // Repair: RepairRefused with the target's movement now
	float gap = 0;           // Capture: map units between the two, less both footprints
};

constexpr WorkStep NextWorkStep(WorkOn kind, const WorkTargetFacts& f) {
	const bool onWalk = !f.first && f.walking;
	if (kind == WorkOn::Repair && !onWalk && f.refused) return WorkStep::End;
	if (kind == WorkOn::Capture && f.working) {
		if (f.gap > CAPTURE_GAP_MU) return WorkStep::End;
		return f.inReach ? WorkStep::Go : WorkStep::Keep;
	}
	if (f.first || !f.shifted) return WorkStep::Go;
	if (f.walking) return WorkStep::Keep;
	if (kind == WorkOn::Capture && f.gap > CAPTURE_GAP_MU) return WorkStep::End;
	if (kind == WorkOn::Reclaim && !f.inReach) return WorkStep::End;
	return WorkStep::Go;
}

// a builder that cannot move ends an order on something past its reach, the player's own too: nothing will bring the two
// together, and a station helps what is in its circle only while it has no order. Sites have a check of their own when given.
constexpr bool EndsOutOfReach(bool canMove, bool site, bool work, bool outOfReach) {
	return !canMove && !site && work && outOfReach;
}

constexpr float FACE_DOT = 0.95f;   // PARITY:faf-re CUnitRepairTask.cpp:514-541, 18.2 degrees

// the nose points at the target, seen from above. front, to: x and z, of any length
constexpr bool Faces(float frontX, float frontZ, float toX, float toZ) {
	const float dot = frontX * toX + frontZ * toZ;
	const float square = (frontX * frontX + frontZ * frontZ) * (toX * toX + toZ * toZ);
	return square <= 0.0f || (dot > 0.0f && dot * dot > FACE_DOT * FACE_DOT * square);
}

} // namespace KT1::Core::Builders

#endif
