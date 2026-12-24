/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: a gun's period in whole steps at both rates (Core/UnitScript/Shots.h)

#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::UnitScript;

// SIM-10HZ C1. PARITY: lua/ui/game/unitviewDetail.lua:625, engine/Core.lua:268-274, lua/sim/Buff.lua:541-548; CMB-001 v4 R1
KT1_RATE_CASE("UNITSCRIPT-PERIOD-EVEN", "at 10 steps a second a reload is the original's whole tick, a half to the even one; at 30 it is as before") {
	const int sps = testCase.StepsPerSecond();
	struct Row { float seconds; int scripted30, plain30, at10; };
	for (const Row& r : {Row{1.25f, 38, 37, 12}, {0.25f, 8, 7, 2}, {0.35f, 11, 10, 4}, {1.35f, 41, 40, 14}, {1.0f, 30, 30, 10}, {1.27f, 38, 38, 13},
			{1.24f, 37, 37, 12}, {0.01f, 1, 1, 1}}) {
		KT1_CHECK_EQ(PeriodFrames(r.seconds * sps, true, sps), sps == 10 ? r.at10 : r.scripted30);
		KT1_CHECK_EQ(PeriodFrames(r.seconds * sps, false, sps), sps == 10 ? r.at10 : r.plain30);
		KT1_CHECK_EQ(ClockFrames(r.seconds, sps, 1.0f), sps == 10 ? r.at10 : r.scripted30);   // the script's clock is the gun's
	}
	// a rate bonus: this share of a period of 1, 4.5 and 5 seconds
	struct Bonus { float seconds, share; int at30, at10; };
	for (const Bonus& r : {Bonus{1, 0.95f, 28, 10}, {4.5f, 0.9f, 121, 40}, {5, 0.95f, 142, 48}, {5, 0.5f, 75, 25}}) {
		const int base = PeriodFrames(r.seconds * sps, true, sps);
		KT1_CHECK_EQ(LiveReload(base, 1.0f / r.share, sps), sps == 10 ? r.at10 : r.at30);
		KT1_CHECK_EQ(ClockFrames(r.seconds, sps, 1.0f / r.share), sps == 10 ? r.at10 : r.at30);
	}
	// a charged gun's base comes back as just the frames asked for, and the bar of a gun that has just fired is empty
	for (const float share : {1.0f, 0.96f, 0.95f, 0.9f, 0.75f, 0.6f, 0.5f})
		for (int frames = 1; frames <= 200; ++frames) {
			const int base = ReloadBase(frames, 1.0f / share, sps);
			float done = -1;
			KT1_CHECK_EQ(LiveReload(base, 1.0f / share, sps), frames);
			KT1_CHECK(ReloadProgress(frames, base, 1.0f / share, done, sps) && done == 0.0f);
		}
}

// t3_land_arty_z_w1, XSB2302: a cycle of 10 s with a muzzle charge of 0.25 s; the data gives the cycle less the charge as Frames has it
KT1_RATE_CASE("UNITSCRIPT-CHARGE-EVEN", "a charge of 0.25 s is the original's 0.2 s at 10 steps a second, and the gun's cycle stays 10 s") {
	const int sps = testCase.StepsPerSecond();
	const int charge = Frames(0.25f, sps), cycle = Frames(10, sps);
	KT1_CHECK_EQ(charge, sps == 10 ? 2 : 8);
	const int reload = PeriodFrames(static_cast<float>(cycle - charge), true, sps);
	KT1_CHECK_EQ(reload + charge, 10 * sps);
	KT1_CHECK_EQ(ChargedReload(10, 0.25f, 1, sps), reload);           // so a rate bonus knows it as a charged gun
	KT1_CHECK_EQ(ChargedReload(10, 0.25f, 0.5f, sps) + charge, 5 * sps);   // half the cycle, the charge as long
	KT1_CHECK_EQ(Frames(0, sps), 0);                                  // no charge stays none
}

// PARITY: lua/sim/AdjacencyBuffs.lua: each generator beside a gun takes a share off its period; one rounding, never a cut
KT1_RATE_CASE("UNITSCRIPT-GENERATOR-EVEN", "a gun with generators beside it fires on the nearest step at 10 steps a second, never a step early") {
	const int sps = testCase.StepsPerSecond();
	int early = 0;
	for (const int tenths : {10, 12, 20, 33, 50, 100, 104, 200})
		for (int generators = 0; generators <= 4; ++generators) {
			const float share = 1 - 0.1f * generators;
			const int base = tenths * sps / 10, live = LiveReload(base, 1.0f / share, sps);
			const int parts = tenths * (10 - generators);             // the period in hundredths of a second: exact
			if (sps != 10) { KT1_CHECK_EQ(live, static_cast<int>(base / (1.0f / share))); continue; }
			const int down = parts / 10, rest = parts % 10;
			KT1_CHECK_EQ(live, rest > 5 || (rest == 5 && down % 2 != 0) ? down + 1 : down);
			early += static_cast<int>(base / (1.0f / share)) < live;
		}
	KT1_CHECK(sps != 10 || early > 0);   // the cut did fire early
}
