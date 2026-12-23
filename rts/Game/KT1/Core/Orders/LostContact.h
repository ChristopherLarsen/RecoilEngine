/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// IN2 (pr-int-08), engine-free: does an attack order outlast the contact with its target?
// PARITY:faf-re unit/tasks/CAcquireTargetTask.cpp:446-476, CUnitAttackTargetTask.cpp:645-672,817-826: an ordered unit that can
// move keeps its order and its guns on the target and follows its true place. One that cannot move drops the order
// (CAcquireTargetTask.cpp:262-266), and a target the unit took by itself is let go.

namespace KT1::Core::Orders {

// own: the unit's own attack (an internal order, or one on the way of an attack-move); pickedBefore: a plain order that only
// goes on with a target the unit took by itself (an aircraft's next pass)
constexpr bool FollowsLostContact(bool mobile, bool own, bool pickedBefore) { return mobile && !own && !pickedBefore; }

} // namespace KT1::Core::Orders
