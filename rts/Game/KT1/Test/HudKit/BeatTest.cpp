/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The interface's one beat. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only HUDKIT-BEAT

#include "../KT1Test.h"

#include "Game/KT1/Core/HudKit/Beat.h"

using namespace KT1::Core::HudKit;

KT1_CASE("HUDKIT-BEAT-FRAME", "one drawn frame has one beat, also when its panels take long") {
	BeatClock clock;
	KT1_CHECK(clock.At(1, 0.09f) == 0 && clock.At(1, 0.35f) == 0);
	KT1_CHECK(clock.At(2, 0.35f) == 3 && clock.At(2, 9.0f) == 3);
	KT1_CHECK(clock.At(0, 0.45f) == 4);
}

KT1_CASE("HUDKIT-BEAT-TOGETHER", "at 50 frames a second a glow and the figures change on 10 frames, not on 15, and none twice") {
	constexpr int FRAMES = 50, SLOW = 2;
	BeatClock clock;
	OnBeat glow, figures;
	int glows = 0, reads = 0, pictures = 0;
	for (int i = 0; i < FRAMES; ++i) {
		const auto beat = clock.At(i, (static_cast<float>(i) + 0.5f) / static_cast<float>(FRAMES));
		const bool a = glow.Due(beat), b = figures.Due(beat, SLOW);
		KT1_CHECK(!glow.Due(beat) && !figures.Due(beat, SLOW));
		KT1_CHECK(!b || a);
		glows += a;
		reads += b;
		pictures += a || b;
	}
	KT1_CHECK(glows == BEATS_A_SECOND && reads == BEATS_A_SECOND / SLOW && pictures == BEATS_A_SECOND);
}

KT1_CASE("HUDKIT-BEAT-SLOW", "a frame longer than a beat still changes every part once") {
	OnBeat part;
	KT1_CHECK(part.Due(0) && part.Due(7) && !part.Due(7) && part.Due(8));
}
