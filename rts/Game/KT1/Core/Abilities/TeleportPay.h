/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: a teleport's energy, asked and counted tick by tick (Economy/TickPay.h). No engine include.
//
// PARITY:EC4a lua sim/Unit.lua:4835: a teleport is paid as an economy event. An upgrade is not: EnhanceTask.lua:72-78 goes on by
// the share it obtained.

#ifndef KT1_CORE_ABILITIES_TELEPORT_PAY_H
#define KT1_CORE_ABILITIES_TELEPORT_PAY_H

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Economy/TickPay.h"

namespace KT1::Core::Abilities {

// the running tick, as part of the whole teleport
inline float TeleportTick(const TaskNow& t) { return Economy::PayTick(1.0f, Economy::WholeTicks(t.time), t.progress); }

// what this step asks, `fps` steps a second. The caller adds it to `pend`
inline float TeleportAsk(TaskNow& t, float fps) {
	const float tick = TeleportTick(t);
	return Economy::PayAsk(t.rest, tick, t.pend, Economy::PayStep(tick, fps));
}

// the economy's answer to `dp`: the progress it counts, a whole tick or nothing
inline float TeleportGrant(TaskNow& t, float dp, float share) {
	const float tick = TeleportTick(t);
	return Economy::PayGrant(t.rest, tick, t.pend, dp, share) ? tick : 0.0f;
}

} // namespace KT1::Core::Abilities

#endif
