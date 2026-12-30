/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: WaveClock - the time the water is drawn at, in steps (BumpWater.cpp, KT1WaterClock 1).
// The step number and the way to the next step stand still while a step is late, start again from the step when the lag ends, and
//   run several steps on in one picture after a hold: the waves stop, slip back and leap. This clock runs with real time at the
//   game's speed and closes the gap to the game's own time a little a picture: it never goes back and never leaps.
// Drawing only: no step reads it. No engine include, no allocation.

#ifndef KT1_CORE_DRAW_HOST_WAVE_CLOCK_H
#define KT1_CORE_DRAW_HOST_WAVE_CLOCK_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::DrawHost {

struct WaveClock {
	static constexpr float GAP_SECONDS = 1.0f;     // DESIGN: a gap closes to about a third in this time
	static constexpr float SNAP_SECONDS = 4.0f;    // DESIGN: further off than this is a loaded or skipped game: set at once
	static constexpr float FASTEST = 2.0f;         // DESIGN: of the game's speed, while it catches up
	static constexpr float FRAME_MAX = 0.25f;      // DESIGN: the most real time one picture moves the waves, seconds

	double time = 0.0;   // steps
	bool running = false;

	// one drawn picture: the game's own drawn time in steps, the real seconds since the last picture (0 while paused), the steps a
	// second at speed 1 and the game's speed
	double Draw(double game, float seconds, float stepsPerSecond, float speed) {
		const float scale = stepsPerSecond * std::max(speed, 1.0f);
		const float even = std::clamp(seconds, 0.0f, FRAME_MAX) * stepsPerSecond * speed;
		const double gap = game - (time + even);   // what an even step would leave
		if (!running || std::abs(gap) > SNAP_SECONDS * scale) {
			running = true;
			return time = game;
		}
		const float share = std::clamp(1.0f + static_cast<float>(gap) / (GAP_SECONDS * scale), 0.0f, FASTEST);
		time += even * share;
		return time;
	}
};

} // namespace KT1::Core::DrawHost

#endif
