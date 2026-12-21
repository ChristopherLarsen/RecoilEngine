/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a repair order holds on and when it is refused (port 10-069, REQ ECO-007 R5, R6). No engine include:
// tested engine-free (Test/Builders).
// PARITY:10-069 (owner 2026-12-13): a repair at full health still holds while the target uses fuel and is not full, or is a
// shield unit whose shield is damaged; a flying unit that is airborne cannot be repaired and a ground unit (or one still
// being built) that moved cannot be repaired in place. The caller owns every input.

#ifndef KT1_CORE_BUILDERS_REPAIRHOLD_H
#define KT1_CORE_BUILDERS_REPAIRHOLD_H

namespace KT1::Core::Builders {

struct RepairFacts {
	bool damaged = false;        // health below its maximum
	bool fuelShort = false;      // uses fuel and its tank is not full
	bool shieldDamaged = false;  // has a shield and that shield is below its maximum
	bool flyer = false;          // a unit that can fly
	bool airborne = false;       // in the air now
	bool beingBuilt = false;
	bool moved = false;          // changed position since the last repair tick
};

// the target still wants the repair (health, fuel or shield)
inline bool RepairWanted(const RepairFacts& f) {
	return f.damaged || f.fuelShort || f.shieldDamaged;
}

// DS-000025: the target moved when its position at the previous repair tick is known and differs. That position is part
// of the save (as the original saves its transform history), so the first tick after a load still refuses a moved target
inline bool RepairMoved(bool lastSeen, bool posChanged) { return lastSeen && posChanged; }

// an airborne flyer (not being built) is refused; otherwise a target that moved is refused.
inline bool RepairRefused(const RepairFacts& f) {
	return (f.flyer && !f.beingBuilt) ? f.airborne : f.moved;
}

// DS-000163 (PARITY:faf-re Sim ProcessIssuedUnitCommand, CUnitReclaimTask): a finished unit in the air takes no reclaim, at
// the order and at every step of the work; one still being built does
constexpr bool ReclaimRefused(bool airborne, bool beingBuilt) { return airborne && !beingBuilt; }

// DS-000174 (PARITY:faf-re CUnitCaptureTask::TaskTick): a target in the air ends the capture order at every step of the task,
// the walk included. The order itself is accepted (Sim checks no layer for a capture), so one queued behind others still
// works on an aircraft that has landed by then
constexpr bool CaptureRefused(bool airborne) { return airborne; }

} // namespace KT1::Core::Builders

#endif
