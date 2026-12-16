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

} // namespace KT1::Core::Carry
#endif
