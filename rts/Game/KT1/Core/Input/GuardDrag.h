/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// C-GUARD: an armed Guard's right-drag on the ground is a formation move, as the original's settled-formation guard drag
// (CWldSession DispatchOrderCommandMode). A press on a unit stays a guard. A left click on the ground guards that spot
// (CWldSession.cpp:9705-9736); a right click gives nothing. No engine include.

#pragma once

namespace KT1::Core::Input {

// a guard drag: Guard armed and the press on the ground
inline bool GuardDrag(bool guardArmed, bool pressOnGround) { return guardArmed && pressOnGround; }
// an armed right-press starts a formation drag: a ground order, or a guard drag, with a selection and a ground point
inline bool ArmedDragStarts(bool groundOrder, bool guardDrag, bool haveSelection, bool groundPoint) {
	return (groundOrder || guardDrag) && haveSelection && groundPoint;
}
// the order the drag gives: a guard drag moves
inline int ArmedDragOrder(int active, bool guardDrag, int move) { return guardDrag ? move : active; }
// the order an armed left press on no unit gives: Guard's is the guard of the spot, a point order's its own; 0: none
inline int ArmedPressOrder(int active, bool groundOrder, int guard, int guardGround, bool onUnit) {
	if (groundOrder) return active;
	return active == guard && !onUnit ? guardGround : 0;
}
// a guard drag released with no ground target (a click) gives nothing and keeps the order armed
inline bool GuardClickKeepsArmed(bool guardDrag, bool hasTarget) { return guardDrag && !hasTarget; }

} // namespace KT1::Core::Input
