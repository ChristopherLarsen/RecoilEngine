/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// One beat for the interface's moving parts. The kept HUD picture (Core/DrawHost/PictureReuse.h) stands until a part of it
// changes, so parts that change on the same frame cost one new picture together, not one each. No engine include.

#ifndef KT1_CORE_HUDKIT_BEAT_H
#define KT1_CORE_HUDKIT_BEAT_H

#include <cmath>
#include <cstdint>

namespace KT1::Core::HudKit {

constexpr int BEATS_A_SECOND = 10;   // DESIGN: the resource figures' own rate until now (UI-SPEC 5.2 E6)

// The number of the beat, the same for a whole drawn frame however long its panels take.
class BeatClock {
public:
	int64_t At(int64_t drawnFrame, float seconds) {
		if (drawnFrame != frame) {
			frame = drawnFrame;
			beat = static_cast<int64_t>(std::floor(seconds * static_cast<float>(BEATS_A_SECOND)));
		}
		return beat;
	}
private:
	int64_t frame = -1, beat = 0;
};

// One part of the interface that changes on every `every`th beat only. Two parts with the same `every` change together.
class OnBeat {
public:
	// True once for each such beat, and the first time. A slow frame that skips some gets one.
	bool Due(int64_t beat, int every = 1) {
		const int64_t now = beat / every;
		if (now == last) return false;
		last = now;
		return true;
	}
private:
	int64_t last = -1;
};

} // namespace KT1::Core::HudKit

#endif
