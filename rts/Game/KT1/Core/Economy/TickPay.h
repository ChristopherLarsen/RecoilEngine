/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: a one-off charge (a weapon's shot, the stun pulse, a teleport) is paid tick by tick.
//
// PARITY:faf-re CEconomyEvent.cpp:708-744 with CEconomy.cpp:236-242, 458-459: the event asks one tick's amount. The tick counts only
// once it is paid in full, and until then each settle asks only for what it still lacks. So beside other consumers a charge
// all but stands still in a shortage: at 75 % supply a tick takes 13 settles, at 50 % it takes 25.
//
// The owner keeps `rest`, what the running tick still lacks (0: none begun), and `pending`, what it asked and has no answer to yet.
// No engine include.

#ifndef KT1_CORE_ECONOMY_TICK_PAY_H
#define KT1_CORE_ECONOMY_TICK_PAY_H

#include <algorithm>
#include <cstdint>

namespace KT1::Core::Economy {

inline constexpr int32_t PAY_TICKS = 10;          // PARITY:faf-re CEconomyEvent.cpp:635 ticks a second
inline constexpr float PAY_NEAR = 1.01f;          // DESIGN: a last part up to this much larger is asked whole (rounding)
inline constexpr float PAY_ROUNDING = 1e-5f;      // DESIGN: part of an amount that is float noise
inline constexpr float PAY_WHOLE = 3e-8f;         // DESIGN: part of a tick still owed at which the original's float sum reads paid (2^-25)

// the running tick: `whole`, or all that is `left` of the charge when that is about a tick
inline float PayTick(float whole, float left) { return left <= whole * PAY_NEAR ? std::max(left, 0.0f) : whole; }

// what this step asks: `step` at most, and never more than the tick lacks. The caller adds it to `pending`
inline float PayAsk(float& rest, float tick, float pending, float step) {
	if (!(rest > 0)) rest = tick;
	const float left = rest - pending;
	return left <= step * PAY_NEAR ? std::max(left, 0.0f) : step;
}

// the economy's answer to `want`; true: the tick is paid in full
inline bool PayGrant(float& rest, float tick, float& pending, float want, float share) {
	pending -= want;
	if (!(pending > want * PAY_ROUNDING)) pending = 0;
	if (!(rest > 0)) rest = tick;
	rest -= want * share;
	if (rest > tick * (share >= 1 ? PAY_ROUNDING : PAY_WHOLE)) return false;
	rest = 0;
	return true;
}

} // namespace KT1::Core::Economy

#endif
