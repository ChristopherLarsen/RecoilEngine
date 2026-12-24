/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 world sounds' loudness by distance (rr-050).

#include <cmath>
#include "Game/KT1/Core/Cues/DistanceGain.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Cues;

KT1_CASE("CUE-DISTANCE-GAIN", "a world sound's loudness by distance follows the original's curves") {
	const auto db = [](SoundCurve c, float d) { return 20.0f * std::log10(DistanceGain(c, d)); };
	// the original, one gun from straight above at zoom 30, 80 and 160: 0, -1.4 and -2.5 dB, still heard at 695
	const float at30 = db(SoundCurve::Weapon, 30);
	KT1_CHECK(std::fabs(db(SoundCurve::Weapon, 80) - at30 + 1.4f) < 0.6f);
	KT1_CHECK(std::fabs(db(SoundCurve::Weapon, 160) - at30 + 2.5f) < 0.2f);
	KT1_CHECK(db(SoundCurve::Weapon, 695) > -12.0f);
	// the points themselves, and past the last one
	KT1_CHECK(std::fabs(db(SoundCurve::Weapon, 543) + 10.496f) < 0.01f);
	KT1_CHECK(std::fabs(db(SoundCurve::Blast, 326.7f) + 6.481f) < 0.01f);
	KT1_CHECK(std::fabs(db(SoundCurve::Weapon, 9000) + 96.0f) < 0.01f);
	KT1_CHECK(std::fabs(db(SoundCurve::Blast, 0) - 0.301f) < 0.01f);
	float last = DistanceGain(SoundCurve::Blast, 0);
	for (float d = 50; d <= 7000; d += 50) {
		const float g = DistanceGain(SoundCurve::Blast, d);
		KT1_CHECK(g <= last);
		last = g;
	}
}
