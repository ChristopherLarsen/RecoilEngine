/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the wait before switched intel works again (12-057, DS-000229). Engine-free.

#ifndef KT1_CORE_INTEL_RECHARGE_H
#define KT1_CORE_INTEL_RECHARGE_H

#include <cstdint>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Intel {

// PARITY:DS-000229 the original waits ReactivateTime seconds, or 1 when the blueprint names none (FAF defaultcomponents.lua)
constexpr float REACTIVATE_DEFAULT_S = 1.0f;

// The kinds of one unit that are switched apart. Radar and omni go with the sonar's switch; a walker's sonar goes off ashore too,
// and an omni that needs no upkeep has its own (the empty store does not reach it, so it does not wait when the energy returns).
enum class Kind : uint8_t { Sensors = 1, ShoreSonar = 2, Stealth = 4, Cloak = 8, Fields = 16, Jammer = 32, FreeOmni = 64 };   // DESIGN: saved bits
constexpr uint8_t KINDS_ALL = 127;   // DESIGN: every bit of Kind

// PARITY:IN5, DS-000229 (lua.nx2 lua/defaultcomponents.lua:80-275): a unit has ONE wait. A kind whose last reason to be off clears
// starts it, or joins the one that runs, and all that joined work again at its end. Any kind that goes off stops it for all: the
// others stay dark until a later wait runs to its end. A finished unit's kinds work at once.
// Ours, on purpose: a kind that is off at the end of a wait stays off (the original turns it on, as it never leaves the list).
// The rules look at a unit in turns, so one event (an upgrade that swaps stealth for a cloak) can show as "on" first and "off" up
// to one round later: an "off" that soon after the wait's start does not stop it.
struct UnitWait {
	static constexpr int IDLE = -1;   // DESIGN: no wait runs
	static constexpr float ROUND_S = 0.4f;   // DESIGN: seconds, the detection grid (int_values.lua stagger_frames' note), the longest round of looks
	uint8_t off = 0, live = 0;        // bits of Kind: last seen off, last seen on (neither: not seen since built)
	uint8_t waiting = 0;              // bits of Kind: seen on, dark until a wait ends
	int until = IDLE;                 // the frame the running wait ends

	// on: every reason that can switch this kind off is clear. May the kind work at frame now? The same answer when asked again.
	bool Step(Kind kind, bool built, bool on, int now, int ticks) {
		const auto bit = static_cast<uint8_t>(kind);
		if (until != IDLE && now >= until) { waiting = 0; until = IDLE; }
		if (!built || ticks <= 0) {
			off &= static_cast<uint8_t>(~bit);
			live &= static_cast<uint8_t>(~bit);
			Leave(bit);
			return built && on;
		}
		if (!on) {
			if ((live & bit) != 0 && now - (until - ticks) > Rate::Steps(ROUND_S)) until = IDLE;   // first seen off: nothing was switched
			off |= bit;
			live &= static_cast<uint8_t>(~bit);
			Leave(bit);
			return false;
		}
		if ((off & bit) != 0) {
			off &= static_cast<uint8_t>(~bit);
			waiting |= bit;
			if (until == IDLE) until = now + ticks;
		}
		live |= bit;
		return (waiting & bit) == 0;
	}
	constexpr bool Knows(Kind kind) const { return ((off | live) & static_cast<uint8_t>(kind)) != 0; }   // seen since built
	constexpr bool Works(Kind kind) const { return (live & ~waiting & static_cast<uint8_t>(kind)) != 0; }   // the last answer of Step, asked without a step
	constexpr bool Sound() const { return (off & live) == 0 && (waiting & ~live) == 0 && (off | live) <= KINDS_ALL && until >= IDLE && (until == IDLE || waiting != 0); }

private:
	constexpr void Leave(uint8_t bit) {
		waiting &= static_cast<uint8_t>(~bit);
		if (waiting == 0) until = IDLE;
	}
};

} // namespace KT1::Core::Intel

#endif
