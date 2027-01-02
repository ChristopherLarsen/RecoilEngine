/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"

#include <cmath>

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
namespace {
// the shipped data's slider: gamedata/rpl_values pos_max 10, rate_log_base 10, rate_log_step 0.1 (PARITY:G0-RV)
Slider Shipped() {
	Slider s;
	s.range = 10;
	for (int p = -s.range; p <= s.range; ++p) s.speeds.push_back(RateAt(p, s.range, 10.0f, 0.1f));
	return s;
}
bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }
} // namespace

KT1_CASE("UI-GAP-020-B", "UI-GAP-020 v2: the slider at its centre reads +0, normal speed") {
	const Slider s = Shipped();
	KT1_CHECK(s.AtFraction(0.5f) == 0 && Readout(0) == "+0" && s.Speed(0) == 1.0f);
}
// The rest of C (the speed unchanged while held) and D (set on release) is the bar's own input: the replay scene
KT1_CASE("UI-GAP-020-C", "UI-GAP-020 v2: the third step left reads -3, and any place near it is held to the whole step") {
	const Slider s = Shipped();
	const float at = s.Fraction(-3);
	for (const float off: {-0.02f, 0.0f, 0.02f}) KT1_CHECK(s.AtFraction(at + off) == -3);
	KT1_CHECK(Readout(s.AtFraction(at)) == "-3");
}
KT1_CASE("UI-GAP-020-E", "UI-GAP-020 v2: a speed set elsewhere puts slider and readout on its position, at every position") {
	const Slider s = Shipped();
	for (int p = -s.range; p <= s.range; ++p) {
		KT1_CHECK(s.Position(s.Speed(p)) == p && s.AtFraction(s.Fraction(p)) == p);
		if (p > -s.range) KT1_CHECK(s.Speed(p) > s.Speed(p - 1));
	}
	KT1_CHECK(Near(s.Speed(-10), 0.1f) && Near(s.Speed(10), 10.0f));
	KT1_CHECK(s.Position(0.6f) == -2);     // a key's step between two positions: the nearest
}
KT1_CASE("UI-GAP-020-HI", "UI-GAP-020 v2 H, I: base 4, step 0.5: position +2 is 4.0, position -2 is 0.25") {
	KT1_CHECK(Near(RateAt(2, 10, 4.0f, 0.5f), 4.0f) && Near(RateAt(-2, 10, 4.0f, 0.5f), 0.25f) && RateAt(0, 10, 4.0f, 0.5f) == 1.0f);
	KT1_CHECK(Near(RateAt(-10, 10, 0.0f, 0.0f), 0.25f) && Near(RateAt(10, 10, 0.0f, 0.0f), 8.0f));     // no data: the steps' range
}
KT1_CASE("HUD-SPECBAR-FASTFORWARD", "DS-000243: a jump runs fast, arrives at the target, gives the user's speed back and no /skip is used") {
	using Act = FastForward::Act;
	FastForward f;
	KT1_CHECK(!f.Active() && f.Step(10.0f, false) == Act::None);
	f.Begin(100.0f, true, 2.0f);
	KT1_CHECK(f.Active() && f.Target() == 100.0f && f.PauseAtEnd() && f.UserSpeed() == 2.0f);
	KT1_CHECK(f.Step(10.0f, false) == Act::Accelerate && f.Step(40.0f, false) == Act::None);
	f.Begin(120.0f, false, FAST_SPEED);   // a second jump while it runs keeps the speed first saved
	KT1_CHECK(f.UserSpeed() == 2.0f && !f.PauseAtEnd() && f.Target() == 120.0f);
	KT1_CHECK(f.Step(119.2f, false) == Act::Accelerate && f.Active());   // not yet within ARRIVE_SLACK
	KT1_CHECK(f.Step(119.6f, false) == Act::Arrive && !f.Active() && f.Step(130.0f, false) == Act::None);
	// the run ended before the target: the speed returns, nothing pauses
	f.Begin(500.0f, true, 1.5f);
	KT1_CHECK(f.Step(1.0f, false) == Act::Accelerate && f.Step(200.0f, true) == Act::Abort && !f.Active());
	// a target already within reach: arrives at once (the pause still applies)
	f.Begin(30.2f, true, 1.0f);
	KT1_CHECK(f.Step(30.0f, false) == Act::Arrive);
	// a new jump's speed: the saved one while a jump runs and until the server has answered its end, then the wanted one
	KT1_CHECK(f.UserSpeed(FAST_SPEED) == 1.0f && f.UserSpeed(3.0f) == 3.0f);
	f.Settle(FAST_SPEED);
	KT1_CHECK(f.UserSpeed(FAST_SPEED) == 1.0f);
	f.Settle(1.0f);
	KT1_CHECK(f.UserSpeed(FAST_SPEED) == FAST_SPEED);   // now the user's own choice
	// a new jump's pause: made during the running jump or taken away by it; a jump that is over gives none
	KT1_CHECK(!f.PauseFor(false) && f.PauseFor(true));
	f.Begin(90.0f, true, 2.0f);
	KT1_CHECK(f.PauseFor(false) && f.UserSpeed(FAST_SPEED) == 2.0f);
	f.Begin(95.0f, false, 2.0f);
	KT1_CHECK(!f.PauseFor(false) && f.PauseFor(true));
	KT1_CHECK(Startable("demos/a b.sdfz") && !Startable("") && !Startable("a;b.sdfz") && !Startable("a\nb.sdfz"));
	// the speed commands are the slider's and none is a /skip
	const auto commands = FastForward::SpeedCommands(FAST_SPEED);
	KT1_CHECK(commands.size() == 5 && commands[1] == "setminspeed 20" && commands[2] == "setmaxspeed 20");
	for (const auto& c: FastForward::SpeedCommands(1.5f)) KT1_CHECK(c.find("skip") == std::string::npos);
	KT1_CHECK(FastForward::SpeedCommands(1.5f)[1] == "setminspeed 1.5");
	PendingSeek() = SeekRequest{66.7f, true};
	KT1_CHECK(PendingSeek() && PendingSeek()->seconds == 66.7f && PendingSeek()->pause);
	PendingSeek().reset();
}
KT1_CASE("HUD-SPECBAR-VIEW", "the picker's ring starts at the observer and wraps") {
	KT1_CHECK(NextView({4, 7}, 4, false, 1) == 7 && NextView({4, 7}, 7, false, 1) == -1 && NextView({4, 7}, 4, true, -1) == 7);
	KT1_CHECK(ViewCommands(-1).size() == 1 && ViewCommands(7)[1] == "specteam 7");
}
KT1_CASE("HUD-SPECBAR-FOLLOW", "owner 2026-12-26: an observer's view follows the selected unit's side; an empty selection gives the full view back") {
	using Units = std::vector<SelectionView::Unit>;
	SelectionView v;
	KT1_CHECK(ViewCommands(-1)[0] == "specfullview 3" && ViewCommands(7)[0] == "specfullview 2");   // any unit stays selectable in both
	KT1_CHECK(!v.Step({}, 0, 0, true).view);
	KT1_CHECK(v.Step(Units{{11, 4, 1}}, 0, 0, true).view == 4);
	KT1_CHECK(!v.Step(Units{{11, 4, 1}}, 4, 1, false).view);            // in view already
	KT1_CHECK(v.Step(Units{{12, 0, 0}}, 4, 1, false).view == 0);        // the other side's unit turns it
	KT1_CHECK(v.Step({}, 0, 0, false).view == -1 && !v.Step({}, 0, 0, true).view);
	const auto box = v.Step(Units{{11, 4, 1}, {12, 0, 0}, {13, 4, 1}}, 0, 0, true);   // over both sides: the one with more units
	KT1_CHECK(box.view == 4 && box.keep == std::vector<int>({11, 13}));
	const auto kept = v.Step(Units{{11, 4, 1}, {12, 0, 0}, {13, 4, 1}}, 0, 0, false);   // and the side in view first
	KT1_CHECK(!kept.view && kept.keep == std::vector<int>{12});
	v.Step(Units{{11, 4, 1}}, 0, 0, true);
	v.Picked();                                                         // an army picked by hand stays in view
	KT1_CHECK(!v.Step(Units{{11, 4, 1}}, 4, 1, false).view && !v.Step({}, 4, 1, false).view);
	KT1_CHECK(!v.Step(Units{{20, 9, -1}}, 0, 0, true).view);            // a unit of no side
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

KT1_CASE("HUD-SPECBAR-LEAD", "who was ahead: one value a piece of the bar, kept over a jump back, gone with another recording") {
	Lead lead;
	lead.Watch("a");
	lead.Note(10.0f, 600.0f);
	KT1_CHECK(lead.Count() == 0 && lead.Rml().empty());                 // not two sides
	lead.now = {0.6f, "#111111", "#222222"};
	lead.Note(10.0f, 600.0f);
	lead.now->share = 0.4f;
	lead.Note(12.0f, 600.0f);                                           // the same piece keeps its first value
	lead.Note(599.9f, 600.0f);
	lead.Note(700.0f, 600.0f);                                          // past the end: the last piece
	KT1_CHECK(lead.Count() == 2);
	const auto rml = lead.Rml();
	KT1_CHECK(rml.find("left: 1.67%; bottom: 50%; height: 24.0%; background-color: #111111") != std::string::npos);
	KT1_CHECK(rml.find("left: 98.33%; top: 50%; height: 24.0%; background-color: #222222") != std::string::npos);
	lead.Watch("a");
	KT1_CHECK(lead.Count() == 2);
	lead.Watch("b");
	KT1_CHECK(lead.Count() == 0 && !lead.now);
	Marks m;
	m.Add(30.0f, "commander", 1);
	KT1_CHECK(m.Rml(60.0f, [](int) { return std::string("#abcdef"); }).find("left: 50.00%; background-color: #abcdef;") != std::string::npos);
}

KT1_CASE("HUD-SPECBAR-LATER", "what comes later than watched stays hidden until asked for, also after a jump back") {
	Marks m;
	m.Add(30.0f, "commander", 1);
	m.Add(45.0f, "army", 1);
	Watched far;
	far.Watch("a");
	far.Note(31.0f);
	far.Note(5.0f);                                                     // a jump back
	KT1_CHECK(far.Furthest() == 31.0f && m.Until(far.Until()).size() == 1);
	const auto rml = m.Rml(60.0f, {}, far.Until());
	KT1_CHECK(rml.find("sv-mark1") != std::string::npos && rml.find("sv-mark2") == std::string::npos);
	KT1_CHECK(m.At(150.0f, 0, 200, 60.0f) && !m.At(150.0f, 0, 200, 60.0f, far.Until()));
	far.later = true;
	KT1_CHECK(m.Until(far.Until()).size() == 2 && m.At(150.0f, 0, 200, 60.0f, far.Until()));
	far.Watch("a");
	KT1_CHECK(far.later);
	far.Watch("b");
	KT1_CHECK(!far.later && m.Until(far.Until()).empty());
}

KT1_CASE("HUD-SPECBAR-WATCH-COLUMNS", "two sides stand in a column each; more sides or one fill two columns in order") {
	using Column = std::vector<size_t>;
	const auto two = WatchColumns({3, 1, 3, 1, 3});
	KT1_CHECK(two[0] == Column({1, 3}) && two[1] == Column({0, 2, 4}));
	const auto four = WatchColumns({0, 1, 2, 3, 4});
	KT1_CHECK(four[0] == Column({0, 1, 2}) && four[1] == Column({3, 4}));
	KT1_CHECK(WatchColumns({0})[1].empty() && WatchColumns({})[0].empty());
}

KT1_CASE("HUD-SPECBAR-PICKER", "OBS-13: the picker lists every army in order, then Observer (the full view)") {
	const auto list = ViewChoices({{4, "Alpha"}, {7, "Beta"}}, 7, false);
	KT1_CHECK(list.size() == 3 && list[0].target == 4 && list[0].label == "Alpha" && !list[0].current);
	KT1_CHECK(list[1].current && list[2].target == -1 && list[2].label == "Observer" && !list[2].current);
	const auto full = ViewChoices({{4, "Alpha"}}, 4, true);
	KT1_CHECK(!full[0].current && full[1].current && ViewCommands(full[1].target) == std::vector<std::string>{"specfullview 3"});
	KT1_CHECK(ViewChoices({}, 0, true).size() == 1);
}
