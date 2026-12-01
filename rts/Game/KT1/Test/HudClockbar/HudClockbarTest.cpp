/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudClockbar/Clock.h"

using namespace KT1::Core::HudClockbar;

KT1_CASE("HUD-CLOCKBAR-TIME", "top bar rolls over whole minutes and the game's freeze time wins even at zero") {
	const auto before = Project({59.99f, std::nullopt, 1, 1, false, true});
	const auto after = Project({60.01f, std::nullopt, 1, 1, false, true});
	KT1_CHECK(before.minutes == 0 && before.seconds == 59);
	KT1_CHECK(after.minutes == 1 && after.seconds == 0);
	const auto frozen = Project({125.0f, 63.7f, 1, 1, false, true});
	KT1_CHECK(frozen.minutes == 1 && frozen.seconds == 3);
	const auto zero = Project({125.0f, 0.0f, 1, 1, false, true});
	KT1_CHECK(zero.minutes == 0 && zero.seconds == 0);
	const auto negative = Project({-0.25f, std::nullopt, 1, 1, false, true});
	KT1_CHECK(negative.minutes == -1 && negative.seconds == 59);
}

KT1_CASE("HUD-CLOCKBAR-SPEED", "lag is strict below threshold and pause shows requested speed even while lagging") {
	const auto threshold = Project({0.0f, {}, 2, 1.8f, false, true});
	KT1_CHECK(!threshold.lag && threshold.speed == 2);
	const auto lag = Project({0.0f, {}, 2, 1.79f, false, false});
	KT1_CHECK(lag.lag && lag.fixed && !lag.paused && lag.speed == 1.79f);
	const auto paused = Project({0.0f, {}, 2, 1.0f, true, false});
	KT1_CHECK(paused.paused && paused.fixed && !paused.lag && paused.speed == 2);
	const auto resumed = Project({0.0f, {}, 2, 2.0f, false, true});
	KT1_CHECK(!resumed.paused && !resumed.fixed && !resumed.lag && resumed.speed == 2);
}
