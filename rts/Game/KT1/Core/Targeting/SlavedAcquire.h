/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: the original's target pick for a weapon slaved to the body (CAiAttackerImpl, the solution check).
// On a mobile unit a SlavedToBody weapon keeps a candidate it has no firing solution for yet (outside its arc), since
// the body turns to bring it to bear (HullTurn). It still fires only once the aim is good. No engine include.

#ifndef KT1_CORE_TARGETING_SLAVED_ACQUIRE_H
#define KT1_CORE_TARGETING_SLAVED_ACQUIRE_H

namespace KT1::Core::Targeting {

// slaved: customParams.slaved_to_body; mobile: the owner can move; inArc: the target is inside the weapon's arc now
inline bool AcceptsArc(bool slaved, bool mobile, bool inArc) {
	return inArc || (slaved && mobile);
}

} // namespace KT1::Core::Targeting

#endif
