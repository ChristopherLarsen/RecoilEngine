/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"

using namespace KT1::Core::HudSpecbar;

KT1_CASE("HUD-SPECBAR-SPEED", "steps, slider positions and fractions") {
	KT1_CHECK(EndNotice("End of demo reached"));
	KT1_CHECK(!EndNotice("<viewer> End of demo reached") && !EndNotice("End of demo reached?"));
	KT1_CHECK_EQ(StepIndex(1.0f), NORMAL);
	KT1_CHECK_EQ(StepIndex(7.0f), 8);
	KT1_CHECK_EQ(StepSpeed(0), 0.25f);
	KT1_CHECK_EQ(StepSpeed(99), 8.0f);
	Slider s;
	s.range = 2;
	s.speeds = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f};
	KT1_CHECK(s.Position(1.9f) == 1 && s.Position(0.1f) == -2 && s.AtFraction(0.5f) == 0 && s.AtFraction(2.0f) == 2);
	KT1_CHECK(s.Fraction(-2) == 0.0f && s.Fraction(2) == 1.0f && s.Highest() == 8.0f);
}
KT1_CASE("HUD-SPECBAR-VIEW", "the picker's ring starts at the observer and wraps") {
	KT1_CHECK(NextView({4, 7}, 4, false, 1) == 7 && NextView({4, 7}, 7, false, 1) == -1 && NextView({4, 7}, 4, true, -1) == 7);
	KT1_CHECK(ViewCommands(-1).size() == 1 && ViewCommands(7)[1] == "specteam 7");
}
KT1_CASE("HUD-SPECBAR-MARKS", "marks sort, do not repeat, keep by demo file and catch the mouse") {
	Marks m;
	KT1_CHECK(m.Add(90.4f, "army", 2) && !m.Add(95.0f, "army", 2) && m.Add(30.9f, "commander", 1) && !m.Add(30.2f, "commander", 1));
	KT1_CHECK(m.Saved("d") == "d|30:commander:1,90:army:2");
	Marks n;
	n.Load("d|30:commander:1,90:army:2", "e");
	KT1_CHECK(n.All().empty());
	n.Load("d|30:commander:1,90:army:2", "d");
	KT1_CHECK(n.Saved("d") == m.Saved("d") && m.Rml(60.0f).find("left: 50.00%") != std::string::npos);
	KT1_CHECK(m.At(103.0f, 0, 200, 60.0f) && !m.At(106.0f, 0, 200, 60.0f));
	KT1_CHECK(Time(std::nullopt) == "--:--" && Time(65.9f) == "01:05");
}

KT1_CASE("HUD-SPECBAR-PICKER", "OBS-13: the picker lists every army in order, then Observer (the full view)") {
	const auto list = ViewChoices({{4, "Alpha"}, {7, "Beta"}}, 7, false);
	KT1_CHECK(list.size() == 3 && list[0].target == 4 && list[0].label == "Alpha" && !list[0].current);
	KT1_CHECK(list[1].current && list[2].target == -1 && list[2].label == "Observer" && !list[2].current);
	const auto full = ViewChoices({{4, "Alpha"}}, 4, true);
	KT1_CHECK(!full[0].current && full[1].current && ViewCommands(full[1].target) == std::vector<std::string>{"specfullview 1"});
	KT1_CHECK(ViewChoices({}, 0, true).size() == 1);
}
