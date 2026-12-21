/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the wait before switched intel works again (12-057, DS-000229). Engine-free.

#ifndef KT1_CORE_INTEL_RECHARGE_H
#define KT1_CORE_INTEL_RECHARGE_H

namespace KT1::Core::Intel {

// PARITY:DS-000229 the original waits ReactivateTime seconds, or 1 when the blueprint names none (FAF defaultcomponents.lua)
constexpr float REACTIVATE_DEFAULT_S = 1.0f;

// prevOn: -1 not seen since built, 0 off, 1 on. on: every reason that can switch this intel off is clear.
// PARITY:DS-000229 whatever switched it off (toggle, energy, storage, upgrade), it waits the whole time from the step the last
// reason clears; a reason that comes back cancels the wait. Finishing construction turns intel on at once.
constexpr bool Recharged(int& prevOn, int& holdUntil, bool built, bool on, int now, int ticks) {
	if (!built || ticks <= 0) {
		prevOn = -1;
		holdUntil = 0;
		return built && on;
	}
	if (on && prevOn == 0) holdUntil = now + ticks;
	prevOn = on ? 1 : 0;
	return on && now >= holdUntil;
}

struct Recharge {
	int prevOn = -1, holdUntil = 0;
	bool Step(bool built, bool on, int now, int ticks) { return Recharged(prevOn, holdUntil, built, on, now, ticks); }
	bool Plain() const { return prevOn == -1 && holdUntil == 0; }
};

} // namespace KT1::Core::Intel

#endif
