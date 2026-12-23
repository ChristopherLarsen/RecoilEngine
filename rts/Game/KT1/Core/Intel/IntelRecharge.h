/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the wait before switched intel works again (12-057, DS-000229). Engine-free.

#ifndef KT1_CORE_INTEL_RECHARGE_H
#define KT1_CORE_INTEL_RECHARGE_H

#include <cstdint>

namespace KT1::Core::Intel {

// PARITY:DS-000229 the original waits ReactivateTime seconds, or 1 when the blueprint names none (FAF defaultcomponents.lua)
constexpr float REACTIVATE_DEFAULT_S = 1.0f;

// The kinds of one unit that are switched apart. Radar and omni go with the sonar's switch; a walker's sonar goes off ashore too.
enum class Kind : uint8_t { Sensors = 1, ShoreSonar = 2, Stealth = 4, Cloak = 8, Fields = 16, Jammer = 32 };   // DESIGN: saved bits
constexpr uint8_t KINDS_ALL = 63;   // DESIGN: every bit of Kind

// PARITY:IN5, DS-000229 (lua.nx2 lua/defaultcomponents.lua:80-275): a unit has ONE wait. A kind whose last reason to be off clears
// starts it, or joins the one that runs, and all that joined work again at its end. Any kind that goes off stops it for all: the
// others stay dark until a later wait runs to its end. A finished unit's kinds work at once.
// Ours, on purpose: a kind that is off at the end of a wait stays off (the original turns it on, as it never leaves the list).
struct UnitWait {
	static constexpr int IDLE = -1;   // DESIGN: no wait runs
	uint8_t off = 0, waiting = 0;     // bits of Kind: last seen off; dark until a wait ends
	int until = IDLE;                 // the frame the running wait ends

	// on: every reason that can switch this kind off is clear. May the kind work at frame now? The same answer when asked again.
	constexpr bool Step(Kind kind, bool built, bool on, int now, int ticks) {
		const auto bit = static_cast<uint8_t>(kind);
		if (until != IDLE && now >= until) { waiting = 0; until = IDLE; }
		if (!built || ticks <= 0) {
			off &= static_cast<uint8_t>(~bit);
			Leave(bit);
			return built && on;
		}
		if (!on) {
			// the kinds of a unit are asked one after another: one that goes off as another comes back does not stop the new wait
			if ((off & bit) == 0 && until != now + ticks) until = IDLE;
			off |= bit;
			Leave(bit);
			return false;
		}
		if ((off & bit) != 0) {
			off &= static_cast<uint8_t>(~bit);
			waiting |= bit;
			if (until == IDLE) until = now + ticks;
		}
		return (waiting & bit) == 0;
	}
	constexpr bool Knows(Kind kind) const { return ((off | waiting) & static_cast<uint8_t>(kind)) != 0; }
	constexpr bool Sound() const { return (off & waiting) == 0 && (off | waiting) <= KINDS_ALL && until >= IDLE && (until == IDLE || waiting != 0); }

private:
	constexpr void Leave(uint8_t bit) {
		waiting &= static_cast<uint8_t>(~bit);
		if (waiting == 0) until = IDLE;
	}
};

} // namespace KT1::Core::Intel

#endif
