/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Score.h"
#include "Game/KT1/Core/HudScore/Line.h"
#include "Game/KT1/Core/HudScore/Quick.h"
#include "Game/KT1/Core/HudScore/Rows.h"

using namespace KT1::Core::HudScore;

KT1_CASE("UI-GAP-020-F", "UI-GAP-020 v2: a live observer's row has the live height and no slider; a replay's has its own height and the slider") {
	constexpr float LIVE = 18.0f, REPLAY = 44.0f;     // the shipped heights (GlueData.cpp), dp
	const auto live = ObserverLineOf(false, LIVE, REPLAY), replay = ObserverLineOf(true, LIVE, REPLAY);
	KT1_CHECK(live.height == LIVE && !live.slider);
	KT1_CHECK(replay.height == REPLAY && replay.slider);
}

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
	KT1_CHECK(!Score(stats, Totals{}, ScoreValues{}));
	KT1_CHECK_EQ(StatsIndex(0), 0u);
	KT1_CHECK_EQ(StatsIndex(1), 0u);
	KT1_CHECK_EQ(StatsIndex(2), 1u);
	KT1_CHECK_EQ(StatsIndex(7), 6u);
}

KT1_CASE("HUD-SCORE-CLOSED", "MR3: a beaten army's score closes at the first 30 s pass more than 15 s after the defeat") {
	KT1_CHECK_EQ(ClosingFrame(0, 30), 900);
	KT1_CHECK_EQ(ClosingFrame(449, 30), 900);
	KT1_CHECK_EQ(ClosingFrame(450, 30), 1800);      // the wait has to be over before the pass, not with it
	KT1_CHECK_EQ(ClosingFrame(1000, 30), 1800);
	KT1_CHECK(!Closed(OPEN, 99999) && !Closed(900, 900) && Closed(900, 901));
	const std::vector<int32_t> frames = {0, 450, 900, 1350, 1800};   // the last one is the running entry
	const auto at = [&frames](size_t i) { return frames[i]; };
	KT1_CHECK_EQ(ClosedIndex(frames.size(), 900, at), 2u);
	KT1_CHECK_EQ(ClosedIndex(frames.size(), 1800, at), 3u);
	KT1_CHECK_EQ(ClosedIndex(1, 900, at), 0u);
}

KT1_CASE("HUD-SCORE-LIVE", "use the current totals without counting or duplicating a running sample") {
	KT1::Core::Front::ScoreArmy army;
	army.AppendSnapshot({.time = 1, .metalUsed = 7}, true);
	KT1_CHECK_EQ(army.snapshots, 0u);
	KT1_CHECK_EQ(army.Last().metalUsed, 7.0f);
	army.AppendSnapshot({.time = 2, .metalUsed = 10}, false);
	army.AppendSnapshot({.time = 2, .metalUsed = 13}, true);
	KT1_CHECK_EQ(army.history.size(), 2u);
	KT1_CHECK_EQ(army.Last().metalUsed, 13.0f);
	army.AppendSnapshot({.time = 3, .metalUsed = 19}, true);
	KT1_CHECK_EQ(army.snapshots, 1u);
	KT1_CHECK_EQ(army.history.size(), 3u);
	KT1_CHECK_EQ(army.Last().metalUsed, 19.0f);
}

KT1_CASE("HUD-SCORE-VISIBILITY", "live score permission is independent of economy and detailed statistics") {
	const auto hidden = VisibleStats(true, false, false, true, false);
	KT1_CHECK(!hidden.score && hidden.details && hidden.economy);
	KT1_CHECK(VisibleStats(false, true, false, true, false).score);
	KT1_CHECK(VisibleStats(false, false, true, true, false).score);
	const auto enemy = VisibleStats(false, false, false, true);
	KT1_CHECK(enemy.score && !enemy.economy && !enemy.details);
	const auto ally = VisibleStats(true, false, false, false);
	KT1_CHECK(!ally.score && ally.economy && ally.details);
	const auto observed = VisibleStats(false, true, false, false);
	KT1_CHECK(observed.score && observed.economy && observed.details);
	const auto ended = VisibleStats(false, false, true, false);
	KT1_CHECK(ended.score && !ended.economy && ended.details);
	KT1_CHECK(Before(3, true, 1, false, false));
	KT1_CHECK(!Before(3, true, 1, false, true));
	KT1_CHECK(Before(1, false, 3, false, false));
	KT1_CHECK(DisplayMode(Mode::Net, true) == Mode::Stored);
	KT1_CHECK(DisplayMode(Mode::Net, false) == Mode::Net);
}

KT1_CASE("HUD-SCORE-PROTECT", "18-174: the last opening restriction controls the clock and single notice") {
	KT1_CHECK_EQ(NoRushSeconds(2, 0), 120.0f);
	KT1_CHECK_EQ(NoRushSeconds(0, 60), 60.0f);
	KT1_CHECK_EQ(NoRushSeconds(1, 300), 300.0f);
	KT1_CHECK_EQ(NoRushSeconds(0, 0), 0.0f);
	TruceClock clock;
	const float both = NoRushSeconds(5, 60);
	KT1_CHECK(!clock.Update(both, 60) && clock.left == 240);
	KT1_CHECK(!clock.Update(both, 299.9f) && clock.left == 1);
	KT1_CHECK(clock.Update(both, 300) && clock.left == 0);
	KT1_CHECK(!clock.Update(both, 301));
}

KT1_CASE("HUD-SCORE-TRUCE", "fractional seconds round up and only a countdown crossing zero raises an alert") {
	TruceClock clock;
	KT1_CHECK(!clock.Update(10, 9.75f));
	KT1_CHECK_EQ(clock.left, 1);
	KT1_CHECK(clock.Update(10, 10));
	KT1_CHECK_EQ(clock.left, 0);
	KT1_CHECK(!clock.Update(10, 11));
	KT1_CHECK(!clock.Update(10, 9));
	KT1_CHECK(!clock.Update(10, 10));
	TruceClock late;
	KT1_CHECK(!late.Update(10, 11));
	KT1_CHECK(!late.Update(0, 11));
}

KT1_CASE("HUD-SCORE-FIGURES", "the balance leaves out reclaim and counts what was granted, at an empty store too; withheld values stay blank") {
	KT1::Core::HudEconomy::Resource e;
	e.income = 10;
	e.reclaim = 3;
	e.granted = 2;
	e.request = 15;
	KT1_CHECK(!Figure(e, Mode::Net));
	e.store = 0.0f;
	e.capacity = 100;
	const auto emptyStore = Figure(e, Mode::Stored);
	KT1_CHECK_EQ(emptyStore.value(), 0.0f);
	const auto income = Figure(e, Mode::Income);
	KT1_CHECK_EQ(income.value(), 10.0f);
	const auto emptyNet = Figure(e, Mode::Net);
	KT1_CHECK_EQ(emptyNet.value(), 8.0f);   // PARITY: lua.nx2 lua/sim/score.lua:121-124, 131-135: 10 of income less 2 granted, not the 15 asked
	e.store = 1.0f;
	const auto stockedNet = Figure(e, Mode::Net);
	KT1_CHECK_EQ(stockedNet.value(), 8.0f);
}

KT1_CASE("HUD-SCORE-MAP-KM", "ui-scan PAN-106: a side is 409.6 elmos a km, halves down (lua.nx2 score.lua MapSizeText)") {
	KT1_CHECK_EQ(MapKm(2048), 5);
	KT1_CHECK_EQ(MapKm(4096), 10);
	KT1_CHECK_EQ(MapKm(8192), 20);    // 512 elmos a km read this as 16
	KT1_CHECK_EQ(MapKm(32768), 80);
	KT1_CHECK_EQ(MapKm(1024), 2);     // 2.5 km: halves down
	KT1_CHECK_EQ(MapKm(1032), 3);
	KT1_CHECK_EQ(MapKm(0), 0);
}

KT1_CASE("HUD-SCORE-MATCH-LINE", "share rule, size and map name on the line; gifts, the long rule and ranking in its tooltip") {
	KT1_CHECK(MatchLine("", "Map B", 8192, 8192) == "Units to allies - 20x20 - Map B");
	KT1_CHECK(MatchLine("killer", "Map B", 8192, 4096) == "Units to killer - 20x10 - Map B");
	KT1_CHECK(MatchLine("keep", "", 4096, 4096) == "Units stay - 10x10");
	KT1_CHECK(MatchLine("keep", "Frostbite Tundra 0.0.5", 4096, 4096) == "Units stay - 10x10 - Frostbite Tundra");   // no version in the match
	KT1_CHECK(ShareRule("until_death") == "Units destroyed" && ShareRule("neutral") == "Units go neutral" && ShareRule("civilian") == "Units go neutral");
	KT1_CHECK(ShareRule("partial") == "Part to allies" && ShareRule("defect") == "Units to enemy" && ShareRule("share") == "Units to allies");
	KT1_CHECK(MatchDetail("no_builders", "keep", true) == "gifts: no builders  on defeat: kept, then destroyed  ranked");
	KT1_CHECK(MatchDetail("all", "", false) == "gifts: all units  on defeat: to allies  unranked");
	KT1_CHECK(DefeatRule("partial") == "structures and builders to allies");
	KT1_CHECK(DefeatRule("civilian") == "neutral");
	KT1_CHECK(DefeatRule("defect") == "to enemy");
	KT1_CHECK(DefeatRule("killer") == "to killer");
	KT1_CHECK(DefeatRule("until_death") == "destroyed after delay");
	KT1_CHECK(DefeatRule("keep") == "kept, then destroyed");
	KT1_CHECK(DefeatRule("share") == "to allies");
	KT1_CHECK(Outcome(true, true, false, false) == "Draw");
	KT1_CHECK(Outcome(true, false, true, true) == "Won");
	KT1_CHECK(Outcome(false, false, false, true) == "Defeated");
}

KT1_CASE("HUD-SCORE-SKULL", "ui-scan PAN-103: a beaten army has a black swatch and a skull where its faction mark was") {
	const std::string badge = "<div class=\"faction-badge\">HU</div>";
	const std::string live = RowMarks(false, "#ff0000", "1", badge), dead = RowMarks(true, "#ff0000", "1", badge);
	KT1_CHECK(live.find("background-color: #ff0000;") != std::string::npos && live.find(badge) != std::string::npos);
	KT1_CHECK(live.find("skull") == std::string::npos);
	KT1_CHECK(dead.find("background-color: #000000;") != std::string::npos && dead.find("#ff0000") == std::string::npos);
	KT1_CHECK(dead.find("skin/img/skull.png") != std::string::npos && dead.find("id=\"sb-skull-1\"") != std::string::npos);
	KT1_CHECK(dead.find("faction-badge") == std::string::npos);
}

KT1_CASE("HUD-SCORE-QUICK", "Shift gives, Ctrl asks, and only to an ally of a player") {
	KT1_CHECK(Quick(Cell::Power, false, true, false, false, true) == Act::Give);
	KT1_CHECK(Quick(Cell::Material, true, true, false, false, true) == Act::AskResource);
	KT1_CHECK(Quick(Cell::Units, false, true, false, false, true) == Act::GiveUnits);
	KT1_CHECK(Quick(Cell::Units, true, false, false, false, true) == Act::AskEngineer);
	KT1_CHECK(Quick(Cell::Power, false, true, true, false, true) == Act::None);
	KT1_CHECK(Quick(Cell::Power, false, true, false, true, true) == Act::OfferResource);
	KT1_CHECK(Quick(Cell::Material, true, false, false, true, true) == Act::AskResource);
	KT1_CHECK(Quick(Cell::Units, true, false, false, true, true) == Act::None);
	KT1_CHECK(Quick(Cell::Material, true, true, false, false, false) == Act::None);
	KT1_CHECK(Quick(Cell::Power, false, false, false, false, true) == Act::None);
	KT1_CHECK(Request(Cell::Material, true, "") == "I can share Material");
	KT1_CHECK(Request(Cell::Power, false, "") == "Please send Power");
	KT1_CHECK(Request(Cell::Units, false, "Rae") == "Rae, please send an engineer");
	KT1_CHECK_EQ(GiftShare(100, 60), 0.25f);
	KT1_CHECK_EQ(GiftShare(100, 10), 0.1f);
	KT1_CHECK_EQ(GiftShare(100, 0), 0.0f);
	KT1_CHECK_EQ(GiftShare(0, 100), 0.0f);
}

KT1_CASE("HUD-SCORE-MARKS", "the line's marks fit beside the place on every screen, as large as they can be and never narrower than 6") {
	const auto wide = [](const MarkSize& s, int marks, int teams) { return marks * s.width + (marks - 1) * s.gap + (teams - 1) * s.apart; };
	const auto usual = FitMarks(16, 2, 228, false);
	KT1_CHECK(usual.width == 9 && usual.gap == 4 && usual.apart == 8);   // the mock-up's late match
	const auto small = FitMarks(2, 2, 164, true);
	KT1_CHECK(small.width == 7 && small.gap == 2);
	for (const int marks: {2, 4, 8, 12, 16}) for (const int teams: {2, 3, 4, 8, 16}) for (const bool slim: {false, true}) {
		if (teams > marks) continue;
		const float room = slim ? 88.0f : 152.0f;     // with a place and a countdown
		const auto s = FitMarks(marks, teams, room, slim);
		KT1_CHECK(s.width >= 6);
		if (marks <= 12) KT1_CHECK(wide(s, marks, teams) <= room);
	}
	KT1_CHECK(wide(FitMarks(16, 16, 164, true), 16, 16) <= 164);
}

KT1_CASE("HUD-SCORE-PLACE", "one's place among all armies: ties share it, the beaten do not count, and a withheld score hides it") {
	std::vector<Mark> marks{{0, 0, false, 100.0f}, {1, 0, false, 300.0f}, {2, 1, false, 100.0f}, {3, 1, true, 200.0f}};
	KT1_CHECK_EQ(PlaceOf(marks, 1).value_or(0), 1);
	KT1_CHECK_EQ(PlaceOf(marks, 0).value_or(0), 2);     // 200 of the beaten one does not push it down
	KT1_CHECK_EQ(PlaceOf(marks, 2).value_or(0), 2);
	KT1_CHECK(!PlaceOf(marks, 3));
	KT1_CHECK(!PlaceOf(marks, 9));                    // one who watches all has none
	marks[3].score.reset();                           // a beaten army without a score changes nothing
	KT1_CHECK_EQ(PlaceOf(marks, 0).value_or(0), 2);
	marks[2].score.reset();
	KT1_CHECK(!PlaceOf(marks, 1));
	std::vector<Mark> order{{0, 0}, {1, 2}, {2, 1}, {3, 2}, {4, 0}};
	std::sort(order.begin(), order.end(), [](const Mark& a, const Mark& b) { return MarkBefore(a, b, 3, 2); });
	std::vector<int> teams;
	for (const auto& m: order) teams.push_back(m.team);
	KT1_CHECK(teams == (std::vector<int>{3, 1, 0, 4, 2}));   // one's own, its ally, then team by team
	KT1_CHECK(TeamStarts({{0, 0}, {1, 0}, {2, 1}, {3, 1}}) == (std::vector<bool>{false, false, true, false}));
	KT1_CHECK(TeamStarts({{0, 0}, {1, 1}}) == (std::vector<bool>{false, true}));
	KT1_CHECK(TeamStarts({{0, 0}, {1, 1}, {2, 2}}) == std::vector<bool>(3, false));   // each for itself
	KT1_CHECK_EQ(InThousands(412800), std::string("412,800"));
	KT1_CHECK_EQ(InThousands(1000000), std::string("1,000,000"));
	KT1_CHECK_EQ(InThousands(999), std::string("999"));
	KT1_CHECK_EQ(InThousands(-1500), std::string("-1,500"));
}
