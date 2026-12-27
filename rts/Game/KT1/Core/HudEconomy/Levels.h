/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The levels panel of Bulkhead: its whole border has one colour at a time, red while Power is out, else white while Material
// overflows, and the start of a state flashes behind the bars. No engine include.

#ifndef KT1_CORE_HUDECONOMY_LEVELS_H
#define KT1_CORE_HUDECONOMY_LEVELS_H

#include "Panel.h"

#include <algorithm>
#include <optional>

namespace KT1::Core::HudEconomy {

enum class Alarm { None, Low, Over };    // the border: normal, red, white

class Levels {
public:
	static constexpr float AWAY = 0.05f;    // DESIGN (owner 2026-12-26): of the store; a level that trembles at the end does not flash again and again
	static constexpr float FLASH = 0.5f;    // DESIGN (owner 2026-12-26): seconds
	static constexpr float STRONG = 0.8f;   // DESIGN (owner 2026-12-26): the flash's first opacity

	void Reset() { *this = Levels(); }

	// The first figures after a reset show their state without a flash: nothing started.
	void Read(const Readout& material, const Readout& power, bool flashes) {
		const bool wasLow = low, wasOver = over;
		low = power.capacity > 0.0f && (power.empty || (low && power.store < power.capacity * AWAY));
		over = material.capacity > 0.0f && ((material.storeFull && material.net > 0.0f) || (over && material.store > material.capacity * (1.0f - AWAY)));
		const Alarm now = Border();
		if (known && flashes && (now == Alarm::Low ? !wasLow : now == Alarm::Over && !wasOver)) {
			colour = now;
			age = 0.0f;
		}
		known = true;
	}
	void Pass(float seconds) { age = std::min(FLASH, age + seconds); }

	Alarm Border() const { return low ? Alarm::Low : over ? Alarm::Over : Alarm::None; }
	Alarm FlashColour() const { return colour; }
	float Flash() const { return STRONG * (1.0f - age / FLASH); }   // its opacity now; 0: none

private:
	bool known = false, low = false, over = false;
	Alarm colour = Alarm::None;
	float age = FLASH;
};

} // namespace KT1::Core::HudEconomy

#endif
