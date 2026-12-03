/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudScore/Quick.h"
#include "Game/KT1/Core/HudScore/Rows.h"

using namespace KT1::Core::HudScore;

KT1_CASE("HUD-SCORE-COMBINE", "SCO-001 spending, nonnegative fighting, command kill bonuses and withheld stats") {
	const ScoreValues v{0.5f, 10.0f, 20.0f, 100.0f, 75.0f};
	const Stats stats{1000.0f, 5000.0f, 4, 3};
	KT1_CHECK(!Score(std::nullopt, Totals{}, v));
	// Keep the optionals alive through the reference-based checks.
	const auto spending = Score(stats, Totals{}, v);
	KT1_CHECK_EQ(spending.value(), 750.0f);
	const auto losses = Score(stats, Totals{20, 100, 100, 500, 2}, v);
	KT1_CHECK_EQ(losses.value(), 900.0f);
	const auto gains = Score(stats, Totals{150, 20, 500, 100, 2}, v);
	KT1_CHECK_EQ(gains.value(), 955.0f);
	KT1_CHECK_EQ(StatsIndex(1), 0u);
	KT1_CHECK_EQ(StatsIndex(2), 0u);
	KT1_CHECK_EQ(StatsIndex(7), 5u);
}

KT1_CASE("HUD-SCORE-FIGURES", "income excludes reclaim, requests count at an empty store, and withheld values stay blank") {
	KT1::Core::HudEconomy::Resource e;
	e.income = 10;
	e.reclaim = 3;
	e.granted = 2;
	e.request = 15;
	KT1_CHECK(!Figure(e, Mode::Net, false));
	e.store = 0.0f;
	e.capacity = 100;
	const auto emptyStore = Figure(e, Mode::Stored, false);
	KT1_CHECK_EQ(emptyStore.value(), 0.0f);
	const auto income = Figure(e, Mode::Income, false);
	KT1_CHECK_EQ(income.value(), 10.0f);
	const auto emptyNet = Figure(e, Mode::Net, false);
	KT1_CHECK_EQ(emptyNet.value(), -2.0f);
	e.store = 1.0f;
	const auto stockedNet = Figure(e, Mode::Net, false);
	KT1_CHECK_EQ(stockedNet.value(), 11.0f);
}

KT1_CASE("HUD-SCORE-MATCH-LINE", "existing share labels, map dimensions, ranked state and unknown options") {
	KT1_CHECK(MatchLine("no_builders", "Map B", 10240, 10240, true) == "share: no builders  20x20  Map B  ranked");
	KT1_CHECK(MatchLine("all", "Map B", 10240, 5120, false) == "share: all units  20x10  Map B  unranked");
	KT1_CHECK(MatchLine("other", "", 0, 0, false) == "share: other  0x0    unranked");
}

KT1_CASE("HUD-SCORE-QUICK", "Shift gives, Ctrl asks, and only to an ally of a player") {
	KT1_CHECK(Quick(Cell::Power, false, true, false, false, true) == Act::Give);
	KT1_CHECK(Quick(Cell::Material, true, true, false, false, true) == Act::AskResource);
	KT1_CHECK(Quick(Cell::Units, false, true, false, false, true) == Act::GiveUnits);
	KT1_CHECK(Quick(Cell::Units, true, false, false, false, true) == Act::AskEngineer);
	KT1_CHECK(Quick(Cell::Power, false, true, true, false, true) == Act::None);
	KT1_CHECK(Quick(Cell::Power, false, true, false, true, true) == Act::None);
	KT1_CHECK(Quick(Cell::Power, false, false, false, false, true) == Act::None);
}
