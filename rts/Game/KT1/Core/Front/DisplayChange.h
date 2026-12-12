/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: applying display options (port leaf 26-036): which change takes effect at once, the anti-aliasing steps,
// and the trial that reverts a change unless it is kept. Display.h holds the window plans. No engine include.

#ifndef KT1_CORE_FRONT_DISPLAY_CHANGE_H
#define KT1_CORE_FRONT_DISPLAY_CHANGE_H

#include <string>

namespace KT1::Core::Front {

// DESIGN: the anti-aliasing levels the option offers
inline constexpr int AA_STEPS[] = {0, 2, 4, 8, 16};

// the largest step not above what was asked and what the card supports
inline int AaStep(int wanted, int supported) {
	int best = 0;
	for (const int s: AA_STEPS) if (s <= wanted && s <= supported) best = s;
	return best;
}

struct DisplayValues {
	std::string mode;                // windowed, borderless, fullscreen
	int display = 1, w = 0, h = 0;
	bool vsync = true;
	int aa = 0;
	bool operator==(const DisplayValues&) const = default;
};

enum class Applies { Nothing, Live, Restart };

// What the change needs. Mode, size, display and vsync apply at once. Anti-aliasing applies at once when the draw side can
// remake its multisampled target (aaLive); else it waits for a restart.
inline Applies AppliesAs(const DisplayValues& now, const DisplayValues& wanted, bool aaLive) {
	if (now == wanted) return Applies::Nothing;
	if (now.aa != wanted.aa && !aaLive) return Applies::Restart;
	return Applies::Live;
}

// the values to run with now: a restart-only step is not taken until the restart
inline DisplayValues LiveValues(const DisplayValues& now, const DisplayValues& wanted, bool aaLive) {
	DisplayValues out = wanted;
	if (!aaLive) out.aa = now.aa;
	return out;
}

// a change held on trial: reverted when the time runs out, kept when the player says so
struct Trial {
	static constexpr float SECONDS = 15.0f;   // DESIGN
	bool open = false;
	float left = 0.0f;
	DisplayValues before;
	void Begin(const DisplayValues& was) {
		open = true;
		left = SECONDS;
		before = was;
	}
	void Keep() { open = false; }
	// true once, when the time ran out: the caller applies `before`
	bool Step(float dt) {
		if (!open) return false;
		left -= dt;
		if (left > 0.0f) return false;
		open = false;
		return true;
	}
};

} // namespace KT1::Core::Front

#endif
