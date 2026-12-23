/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: when a ground attack gives way to the next queued order (DS-000032). No engine include.
// Parity (faf-re CAcquireTargetTask.cpp:459-462, read for reference): a weapon aimed at ground reports "over shot count"
// once its shots at that point reach the blueprint's AttackGroundTries (default 3, RUnitBlueprint.cpp:991) and a next
// command is queued; the attack task then completes and the queue advances. A lone ground attack keeps firing.

#ifndef KT1_CORE_ORDERS_GROUND_ATTACK_H
#define KT1_CORE_ORDERS_GROUND_ATTACK_H

#include <cstddef>

namespace KT1::Core::Orders {

constexpr int ATTACK_GROUND_TRIES = 3;

// The shot count at the front ground attack: reset when the front order changes (FAF SetTarget resets on a new target)
inline int GroundShots(int shots, unsigned countedTag, unsigned frontTag) { return countedTag == frontTag ? shots : 0; }

inline bool GroundAttackDone(int shots, bool hasNextOrder, int tries = ATTACK_GROUND_TRIES) {
	return hasNextOrder && shots >= tries;
}

// OR4a: a ground attack that ended normally goes to the back of the queue when another order waits, whatever repeat says;
// alone, or ended for want of a way to do it, it is dropped. PARITY:IAiCommandDispatchImpl.cpp:1046-1064
inline bool GroundAttackRotates(bool endedNormally, bool internal, size_t queued) { return endedNormally && !internal && queued > 1; }

} // namespace KT1::Core::Orders

#endif
