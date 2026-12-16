/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudClockbar/Clock.h"
#include "Game/KT1/Core/HudClockbar/Speed.h"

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

KT1_CASE("HUD-CLOCKBAR-FULL", "18-116: full game and local time readouts use signed hours, minutes and seconds") {
	KT1_CHECK(FullTime(-0.9) == "00:00:00" && FullTime(-3661.99) == "-01:01:01");
	KT1_CHECK(FullTime(3600) == "01:00:00" && FullTime(86399.5) == "23:59:59");
	KT1_CHECK(FullTime(86402) == "00:00:02");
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

KT1_CASE("HUD-CLOCKBAR-STEPS", "who may change the speed, the steps, the commands and the retry") {
	KT1_CHECK(MayChange({1, false, false, true, false}) && !MayChange({2, false, false, false, false}) && MayChange({2, true, false, false, false}));
	KT1_CHECK(MayChange({2, false, true, false, false}) && !MayChange({2, false, true, true, false}) && MayChange({2, false, true, true, true}));
	KT1_CHECK(NextStep(1.0f, 1) == 1.5f && NextStep(1.0f, -1) == 0.5f && !NextStep(8.0f, 1) && !NextStep(0.25f, -1));
	KT1_CHECK(Commands("2", true).size() == 3 && Commands("2", false).back() == "setmaxspeed 20");
	KT1_CHECK(Commands("2", false, false) == std::vector<std::string>{"setspeed 2"});   // 01-068: a non-host sends no pins
	Pending p;
	KT1_CHECK(p.Tick(1.0f, 1.0f) == Pending::Act::None);
	p.Start(1.5f, 1.0f);
	KT1_CHECK(p.Tick(0.4f, 1.0f) == Pending::Act::None && p.Tick(0.2f, 1.0f) == Pending::Act::Retry && p.Tick(0.2f, 1.0f) == Pending::Act::None);
	KT1_CHECK(p.Tick(0.3f, 1.0f) == Pending::Act::GiveUp && p.Tick(1.0f, 1.0f) == Pending::Act::None);
}

KT1_CASE("HUD-CLOCKBAR-RETRY", "15-034: a delayed reset retries the exact speed and another change cancels it") {
	Pending p;
	p.Start(1.0f, 4.0f);
	KT1_CHECK(p.Tick(RETRY, 4.0f) == Pending::Act::Retry && p.target == 1.0f);
	KT1_CHECK(Commands("1", true, true, true) == std::vector<std::string>{"setspeed 1"});
	KT1_CHECK(Commands("1", false, true, true) == std::vector<std::string>{"setspeed 1"});
	KT1_CHECK(p.Tick(RETRY, 1.0f) == Pending::Act::None);
	p.Start(2.0f, 1.5f);
	KT1_CHECK(p.Tick(RETRY, 3.0f) == Pending::Act::None);
	KT1_CHECK(p.Tick(RETRY, 1.5f) == Pending::Act::None);
}

KT1_CASE("HUD-CLOCKBAR-CENTRE", "the shift to the bar's middle settles and ignores an unsettled layout") {
	KT1_CHECK(Shift(std::nullopt, 20.0f, 17.3f) == 2.5f);
	KT1_CHECK(!Shift(2.5f, 20.0f, 20.1f));
	KT1_CHECK(!Shift(std::nullopt, 20.0f, 4000.0f) && !Shift(std::nullopt, 20.0f, 1.0f / 0.0f));
	KT1_CHECK(FontPixels("18dp", 1.5f) == 27.0f && FontPixels(" 18px", 1.5f) == 18.0f && !FontPixels("auto", 1.0f));
}
