/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_CARRY_ATTACHMENT_H
#define KT1_CORE_CARRY_ATTACHMENT_H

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

// A transport loads only its own army's units. PARITY: faf-re IAiCommandDispatchImpl.cpp:485-548 (TransportLoadUnits works on the
// issuer's own commanded units) and the sim's OkayToMessWith check on command units: no path loads an ally's or enemy's unit.
// Forced transfers (gifts of a loaded transport) do not pass through here.
inline bool MayLoad(int transporteeTeam, int transporterTeam) { return transporteeTeam == transporterTeam; }

// Owner 2026-12-19: a builder picked up by a transport stops building at once. The original gets there by the load
// replacing the cargo's task (its attach only aborts the move, CAiTransportImpl::AttachUnitToBone); KT1 stops the
// build and clears the queue, so no queued build resumes from the air.
inline bool StopsWorkOnLoad(bool builder, bool working, bool queued) {
	return builder && (working || queued);
}

} // namespace KT1::Core::Carry
#endif
