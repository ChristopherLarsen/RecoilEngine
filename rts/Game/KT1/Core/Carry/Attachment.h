/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_CARRY_ATTACHMENT_H
#define KT1_CORE_CARRY_ATTACHMENT_H

#include <cmath>

namespace KT1::Core::Carry {

// Even a forced transfer must leave the attachment graph acyclic. Reject a malformed parent chain too.
template<class Entity>
bool CanAttach(const Entity* parent, const Entity* child) {
	const Entity* fast = parent;
	for (const Entity* p = parent; p != nullptr; p = p->GetTransporter()) {
		if (p == child) return false;
		if (fast != nullptr) fast = fast->GetTransporter();
		if (fast != nullptr) fast = fast->GetTransporter();
		if (fast != nullptr && fast == p->GetTransporter()) return false;
	}
	return true;
}

// DS-000013 (Unit.lua:4661-4709, AircraftCarrierUnit.lua:42): only a ship or submarine carrier switches off the intel and upkeep
// of what it stores; a flying one (the original's CZAR) leaves both on
inline bool StorageDisablesCargo(bool navalCarrier) { return navalCarrier; }

// A transport loads only its own army's units. PARITY: faf-re IAiCommandDispatchImpl.cpp:485-548 (TransportLoadUnits works on the
// issuer's own commanded units) and the sim's OkayToMessWith check on command units: no path loads an ally's or enemy's unit.
// Forced transfers (gifts of a loaded transport) do not pass through here.
inline bool MayLoad(int transporteeTeam, int transporterTeam) { return transporteeTeam == transporterTeam; }

// MO10 (PARITY:faf-re CUnitCallTransport.cpp:266-298): the share of the way from the ground to the attach point at share k of the time
// halfTurnCos: the cosine of a half turn times its argument. The caller passes the engine's own (DetMath.h: the C library's differs between builds)
template<class HalfTurnCos>
float BoardEase(float k, HalfTurnCos&& halfTurnCos) {
	if (k <= 0) return 0;
	if (k >= 1) return 1;
	return 0.5f - 0.5f * halfTurnCos(k);
}

// DS-000257 (PARITY: faf-re TransportCanCarryUnit and the hover order of CWldSession): a carrier or an air pad takes only
// aircraft that may use air staging, a slot transport takes no aircraft. A unit that is neither is left to the engine.
struct ClassFacts {
	bool platform = false;   // stores aircraft or has pads for them
	bool slots = false;      // carries units in transport slots
	bool flies = false;      // the unit to carry flies
	bool docks = false;      // and may use air staging
};
constexpr bool TakesClass(const ClassFacts& f) {
	if (f.flies) return f.platform ? f.docks : !f.slots;
	return f.slots || !f.platform;
}

// What the cargo's own load order onto such a unit of its army becomes. PARITY: faf-re gives an aircraft a plain landing
// on a carrier (CUnitCarrierLand: it stays aboard) and a refuel on a staging platform (CUnitRefuel).
enum class Onto { Pass, Refuse, Land, Dock };
constexpr Onto LoadOnto(const ClassFacts& f, bool storage) {
	if (!f.flies) return TakesClass(f) ? Onto::Pass : Onto::Refuse;
	if (f.platform) return !f.docks ? Onto::Refuse : storage ? Onto::Land : Onto::Dock;
	return f.slots ? Onto::Refuse : Onto::Pass;
}

// Owner 2026-12-19: a builder picked up by a transport stops building at once. The original gets there by the load
// replacing the cargo's task (its attach only aborts the move, CAiTransportImpl::AttachUnitToBone); KT1 stops the
// build and clears the queue, so no queued build resumes from the air.
inline bool StopsWorkOnLoad(bool builder, bool working, bool queued) {
	return builder && (working || queued);
}

// Owner 2026-12-19: a transport set the Commander down in midair and it stayed there, unable to move. Every release
// path (unit scripts, the paced unload, Lua, the stock unload) goes through DetachUnit, which left a unit at the
// height it was let go. The original never leaves cargo hanging (CUnitMotion NotifyDetached: a released land unit
// goes ballistic and falls to the ground). A unit that cannot fly and is let go clear of the ground falls.
constexpr float RELEASE_CLEARANCE = 1.0f;   // DESIGN: elmos above the ground that count as clear of it
inline bool FallsOnRelease(bool canFly, float aboveGround) {
	return !canFly && aboveGround > RELEASE_CLEARANCE;
}

// Coordinator 2026-12-19, the original's way (CUnitUnloadUnits Starting forces the goal layer to Land; CAiTransportImpl
// TransportDetachUnit refuses a detach in the air): an air transport lets go of a ground unit only once it is down
// near ground contact; until then it keeps descending. FallsOnRelease settles the short drop that is left.
constexpr float RELEASE_DROP_MAX = 12.0f;   // PLACEHOLDER: elmos the cargo's feet may be above the ground when let go
// hover: the transport's designed unload hover above the ground (its load height; 0 for one that sets down)
inline bool MayRelease(bool canFly, float aboveGround, float hover = 0.0f) {
	return canFly || aboveGround <= RELEASE_DROP_MAX + (hover > 0.0f ? hover : 0.0f);
}

} // namespace KT1::Core::Carry
#endif
