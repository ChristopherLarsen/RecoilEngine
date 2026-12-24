/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: a command unit's pod rebuild, asked and counted tick by tick (Economy/TickPay.h). No engine include.
//
// PARITY:EC4a UEL0001_script.lua:239, 260 and UEL0301_script.lua:120: the rebuild is an economy event of BuildTime / build rate
// (the ACU's, at the rate it starts with) or of 10 s (the SACU's). Its mass and energy share one grant (sim/CEconomy.cpp:412-421).

#ifndef KT1_CORE_ABILITIES_POD_PAY_H
#define KT1_CORE_ABILITIES_POD_PAY_H

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/Economy/TickPay.h"

namespace KT1::Core::Abilities {

// the job's time, in seconds: the first one said stands
inline void PodStart(Job& j, float seconds) { if (!(j.time > 0)) j.time = seconds; }

// the running tick, as part of the whole rebuild
inline float PodTick(const Job& j) { return Economy::PayTick(1.0f, Economy::WholeTicks(j.time), j.progress); }

// what this step asks, `fps` steps a second; it is added to `pend`
inline float PodAsk(Job& j, float fps) {
	const float tick = PodTick(j);
	const float want = Economy::PayAsk(j.rest, tick, j.pend, Economy::PayStep(tick, fps));
	j.pend += want;
	return want;
}

// the economy's answer to `dp`: a whole tick or nothing
inline void PodGrant(Job& j, float dp, float share) {
	const float tick = PodTick(j);
	if (Economy::PayGrant(j.rest, tick, j.pend, dp, share)) j.progress += tick;
}

// a station builds its next drone while one is missing and it stands free: not held aboard, paused or upgrading itself
inline bool StationRebuilds(bool missing, bool held, bool paused, bool upgrading) { return missing && !held && !paused && !upgrading; }

} // namespace KT1::Core::Abilities

#endif
