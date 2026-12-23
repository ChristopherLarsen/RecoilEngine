/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SUPCOM_UNIT_STATE_H
#define SUPCOM_UNIT_STATE_H

#include "System/float3.h"

// supcom per-unit state, held by CUnit::supcomState (HEADER-FANOUT.md P2): only the files that read it include this
// header, so a new field recompiles those files instead of every includer of Unit.h. Moved from Unit.h unchanged.
// Saved by CUnit::SerializeSupComState, except the matrix: add a new field there too.
struct SupComUnitState {
	int supcomIdleRun = 0; // SupComHalfRate.h: frames idle in a row
	bool supcomSleep = false; // SupComHalfRate::PlanOffTick: asleep this frame, every movement pass skipped (SupComMoveSleep)
	int supcomSleepRun = 0; // SupComHalfRate.h: frames idle and unmoved in a row
	float3 supcomSleepPos; // SupComHalfRate.h: position at the last plan pass (a push wakes the unit)
	bool supcomPlanSkip = false; // SupComHalfRate::PlanOffTick: this frame's plan and serial update are skipped (set each frame)
	bool supcomPassMoving = false; // SupComUnitPass move step: moving at its last step
	int supcomMoveFrame = -1; // SupComHalfRate.h: the last frame its movement update ran (cases read it)
	float supcomLastHealth = -1.0f; // SupComHalfRate.h: health at the last check (a change wakes it, PRF-002 v1 R2)
	float supcomSavedMat[16] = {}; // SupComUnitStatic.h: synced matrix at the last prev-frame save (not saved state)
};

#endif
