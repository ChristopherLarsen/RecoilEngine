/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 water-entry ramp cases (depth-charge-water-entry): the community patch's stop-and-ramp, worked by hand.

#include <cmath>

#include "Game/KT1/Core/Projectiles/WaterEntryRamp.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;

// speed after `seconds` in water from an entry speed, elmos per step
float Run(const WaterEntryRamp& r, float entrySpeed, float seconds, float maxSpeed, int sps) {
	float v = entrySpeed;
	const int steps = static_cast<int>(std::lround(seconds * sps));
	for (int i = 0; i < steps; ++i)
		v = r.Next(v, i, maxSpeed, sps);
	return v;
}
} // namespace

KT1_CASE("PRJ-WATERENTRY-SCHEDULE", "depth charge: 0.5 at entry, then 1..6 map units/s^2 every 0.2 s, held at 6") {
	const WaterEntryRamp r{0.0f, 0.2f};
	KT1_CHECK(r.On());
	KT1_CHECK_EQ(r.AccelMu(0.0f), 0.5f);
	KT1_CHECK_EQ(r.AccelMu(0.19f), 0.5f);
	KT1_CHECK_EQ(r.AccelMu(0.2f), 1.0f);
	KT1_CHECK_EQ(r.AccelMu(0.6f), 3.0f);
	KT1_CHECK_EQ(r.AccelMu(1.2f), 6.0f);
	KT1_CHECK_EQ(r.AccelMu(9.0f), 6.0f);
	const WaterEntryRamp angler{0.1f, 0.1f};
	KT1_CHECK_EQ(angler.AccelMu(0.15f), 0.5f);
	KT1_CHECK_EQ(angler.AccelMu(0.2f), 1.0f);
	KT1_CHECK_EQ(angler.AccelMu(0.7f), 6.0f);
}

KT1_CASE("PRJ-WATERENTRY-STOP", "entry drops a fast shot to 0, so it is slow in shallow water whatever its fall speed") {
	const WaterEntryRamp r{0.0f, 0.2f};
	for (const int sps : {10, 30}) {
		const float first = r.Next(5.0f, 0, 100.0f, sps);
		KT1_CHECK(std::fabs(first - 0.5f * 8.0f / (sps * sps)) < 1e-5f);
		KT1_CHECK(Run(r, 5.0f, 0.2f, 100.0f, sps) == Run(r, 0.0f, 0.2f, 100.0f, sps));
	}
}

KT1_CASE("PRJ-WATERENTRY-INTEGRAL", "after 1.2 s the speed is 0.5*0.2 + 0.2*(1+..+5) = 3.1 map units/s, at either rate") {
	const WaterEntryRamp r{0.0f, 0.2f};
	for (const int sps : {10, 30}) {
		const float v = Run(r, 3.0f, 1.2f, 100.0f, sps) * sps / 8.0f;   // back to map units/s
		KT1_CHECK(std::fabs(v - 3.1f) < 0.02f);
	}
}

KT1_CASE("PRJ-WATERENTRY-CAP", "the ramp never passes the weapon's max speed; off keeps the old behaviour") {
	const WaterEntryRamp r{0.0f, 0.2f};
	KT1_CHECK_EQ(Run(r, 0.0f, 10.0f, 0.5f, 30), 0.5f);
	const WaterEntryRamp off{};
	KT1_CHECK(!off.On());
}
