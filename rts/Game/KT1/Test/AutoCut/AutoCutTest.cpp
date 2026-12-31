/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core, engine-free, on real pictures. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only ACUT-

#include "../KT1Test.h"

#include "AutoCutSeries.h"
#include "Game/KT1/Core/AutoCut/AutoCut.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

using namespace KT1::Core::AutoCut;
namespace S = KT1::Test::AutoCutSeries;

namespace {

constexpr float TENTH = 0.1f;
// the share of the card's work each step saves, from FRAME-BENCH-RESULTS-2 (close fight, paused); the untested ones count as nothing
constexpr float SAVES[Count] = {0.0f, 0.06f, 0.0f, 0.04f, 0.0f, 0.0f, 0.08f, 0.12f};

struct Play {
	Controller c;
	double seconds = 0.0, firstCut = -1.0, lastMove = 0.0;
	int turns = 0, lastBy = 0, deepest = 0;
	double shortest = 1.0e9;             // between a cut and a look that came back, either way round
	std::vector<double> back;
	bool extra = false;                  // the display thread fills the card with pictures of its own during the steps

	// a cut makes the card's part shorter; the picture only where the card is what it waits for
	void Picture(const S::Row& r, const float (&saves)[Count] = SAVES) {
		KT1::Core::AutoCut::Picture p{r.wall * TENTH, r.sim * TENTH, r.swap * TENTH, r.gpu * TENTH};
		float share = 0.0f;
		for (int i = 1; i <= c.Level(); ++i) share += saves[i];
		const float saved = p.gpu * share;
		if (p.gpu > 0.8f * p.wall) p.wall -= std::min(saved, p.wall * 0.9f);
		p.gpu -= saved;
		if (extra) p.gpu = std::min(p.wall, p.gpu + p.sim);
		p.extra = extra;
		seconds += p.wall / 1000.0f;
		const int was = c.Level();
		if (!c.Frame(p)) return;
		const int by = c.Level() - was;
		if (by > 0 && firstCut < 0.0) firstCut = seconds;
		if (by < 0) back.push_back(seconds);
		if (lastBy != 0 && by != lastBy) {
			++turns;
			shortest = std::min(shortest, seconds - lastMove);
		}
		lastBy = by;
		lastMove = seconds;
		deepest = std::max(deepest, c.Level());
	}
	void Run(std::span<const S::Row> rows, float forSeconds, const float (&saves)[Count] = SAVES) {
		const double end = seconds + forSeconds;
		for (size_t i = 0; seconds < end; i = (i + 1) % rows.size()) Picture(rows[i], saves);
	}
};

std::vector<S::Row> Even(float wall, float sim, float gpu, float idle = 0.0f) {
	const auto t = [](float ms) { return static_cast<short>(ms * 10.0f + 0.5f); };
	return std::vector<S::Row>(100, S::Row{t(wall), t(sim), t(gpu), t(idle)});
}

} // namespace

KT1_CASE("ACUT-QUIET", "nothing is cut while the pictures come fast enough") {
	Play p;
	p.Run(S::STAND, 60.0f);
	p.Run(S::MARCH, 60.0f);
	KT1_CHECK_EQ(p.c.CutCount(), 0);
}

KT1_CASE("ACUT-SIM", "nothing is cut in fights, marches and mass orders the simulation limits") {
	for (const auto rows : {std::span<const S::Row>(S::BIG_FIGHT), std::span<const S::Row>(S::BIG_MARCH), std::span<const S::Row>(S::BIG_ORDER)}) {
		Play p;
		p.Run(rows, 120.0f);
		KT1_CHECK_EQ(p.c.CutCount(), 0);
	}
}

KT1_CASE("ACUT-CUTS", "a slow base and a close fight are cut within two seconds, one step at a time") {
	for (const auto rows : {std::span<const S::Row>(S::BASE), std::span<const S::Row>(S::CLOSE_FIGHT)}) {
		Play p;
		p.Run(S::MARCH, 20.0f);
		KT1_CHECK_EQ(p.c.CutCount(), 0);
		const double from = p.seconds;
		p.Run(rows, 30.0f);
		KT1_CHECK(p.firstCut > from && p.firstCut < from + 6.0);
		KT1_CHECK(p.c.Level() > 0);
		KT1_CHECK_EQ(p.c.BackCount(), 0);
	}
	Play p;   // a base that is slow at once
	p.Run(S::BASE, 20.0f);
	KT1_CHECK(p.firstCut < 2.0);
	KT1_CHECK_EQ(p.c.Level(), TOP);
}

KT1_CASE("ACUT-BEFORE-30", "a slide from 60 to 20 pictures a second is cut before it passes 30") {
	Controller c;
	double at = 0.0;
	float wall = 16.7f;
	while (c.Level() == 0 && wall < 50.0f) {
		c.Frame({wall, wall * 0.3f, 0.0f, wall * 0.9f});
		at += wall / 1000.0f;
		wall = 16.7f + static_cast<float>(at) * 1.5f;   // 1.5 ms more every second
	}
	KT1_CHECK(1000.0f / wall > 30.0f);
}

KT1_CASE("ACUT-BACK", "every look comes back when the load goes, slowly and one at a time") {
	Play p;
	p.Run(S::BASE, 30.0f);
	const int deep = p.c.Level();
	KT1_CHECK(deep > 0);
	p.Run(S::STAND, 90.0f);
	KT1_CHECK_EQ(p.c.Level(), 0);
	KT1_CHECK_EQ(static_cast<int>(p.back.size()), deep);
	for (size_t i = 1; i < p.back.size(); ++i) KT1_CHECK(p.back[i] - p.back[i - 1] >= 5.9);
}

KT1_CASE("ACUT-SIM-BACK", "what was cut comes back when the simulation becomes the limit") {
	Play p;
	p.Run(S::BASE, 20.0f);
	KT1_CHECK(p.c.Level() > 0);
	p.Run(S::BIG_FIGHT, 90.0f);
	KT1_CHECK_EQ(p.c.Level(), 0);
}

KT1_CASE("ACUT-STEADY", "ten minutes of each scene never go up and down") {
	for (const auto rows : {std::span<const S::Row>(S::BASE), std::span<const S::Row>(S::CLOSE_FIGHT), std::span<const S::Row>(S::MARCH)}) {
		Play p;
		p.Run(rows, 600.0f);
		KT1_CHECK_EQ(p.turns, 0);
	}
}

KT1_CASE("ACUT-NO-FLICKER", "a step that alone makes the difference comes back less and less often") {
	constexpr float HUGE_STEP[Count] = {0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
	Play p;
	const auto rows = Even(33.0f, 5.0f, 32.0f);
	p.Run(rows, 600.0f, HUGE_STEP);
	KT1_CHECK(p.c.CutCount() > 1);
	KT1_CHECK(p.c.CutCount() <= 9);                   // 6, 12, 24, 48, 96, then every 120 s
	KT1_CHECK(p.c.Hold() >= 119.0f);
	KT1_CHECK(p.shortest >= 0.9);
}

KT1_CASE("ACUT-CAP", "a frame cap of 30, or a display that waits, is no slow picture") {
	Play cap;
	cap.Run(Even(33.3f, 3.0f, 10.0f, 20.0f), 60.0f);
	KT1_CHECK_EQ(cap.c.CutCount(), 0);
	Play lost;                                        // and what was cut comes back under it
	lost.Run(S::BASE, 20.0f);
	KT1_CHECK(lost.c.Level() > 0);
	lost.Run(Even(33.3f, 3.0f, 10.0f, 20.0f), 90.0f);
	KT1_CHECK_EQ(lost.c.Level(), 0);
}

KT1_CASE("ACUT-HITCH", "one long picture, a pause or another window cuts nothing") {
	Play p;
	const auto fast = Even(16.0f, 3.0f, 14.0f);
	for (int i = 0; i < 20; ++i) {
		p.Run(fast, 3.0f);
		p.Picture({4000, 300, 3800, 0});
		p.Run(fast, 3.0f);
		p.Picture({30000, 0, 30000, 0});
	}
	KT1_CHECK_EQ(p.c.CutCount(), 0);
}

KT1_CASE("ACUT-NO-CARD", "without the card's times the simulation's share decides") {
	Controller drawing, simulation;
	for (int i = 0; i < 300; ++i) {
		drawing.Frame({35.0f, 8.0f, 0.0f, -1.0f});
		simulation.Frame({100.0f, 80.0f, 0.0f, -1.0f});
	}
	KT1_CHECK(drawing.Level() > 0);
	KT1_CHECK_EQ(simulation.Level(), 0);
}

KT1_CASE("ACUT-EXTRA", "extra pictures drawn during the steps make the card no limit; a slow base is still cut, and comes back") {
	for (const auto rows : {std::span<const S::Row>(S::BIG_FIGHT), std::span<const S::Row>(S::BIG_MARCH), std::span<const S::Row>(S::BIG_ORDER)}) {
		Play p;
		p.extra = true;
		p.Run(rows, 120.0f);
		KT1_CHECK_EQ(p.c.CutCount(), 0);
	}
	Play base;
	base.extra = true;
	base.Run(S::BASE, 30.0f);
	KT1_CHECK(base.firstCut > 0.0 && base.firstCut < 2.0);
	base.Run(S::BIG_MARCH, 300.0f);
	KT1_CHECK_EQ(base.c.Level(), 0);
	Play fight;
	fight.extra = true;
	fight.Run(S::CLOSE_FIGHT, 30.0f);
	KT1_CHECK(fight.firstCut > 0.0 && fight.firstCut < 5.0);
}

KT1_CASE("ACUT-OFF", "the player's switch gives everything back at once") {
	Play p;
	p.Run(S::BASE, 20.0f);
	KT1_CHECK(p.c.SetOn(false));
	KT1_CHECK_EQ(p.c.Level(), 0);
	p.Run(S::BASE, 20.0f);
	KT1_CHECK_EQ(p.c.Level(), 0);
	p.c.SetOn(true);
	p.Run(S::BASE, 20.0f);
	KT1_CHECK(p.c.Level() > 0);
}

KT1_CASE("ACUT-STEPS", "no step is the player's own picture, each one only takes away, distances slide") {
	KT1_CHECK(At(None) == Cuts{});
	for (int i = 1; i <= TOP; ++i) {
		const Cuts a = At(i - 1), b = At(i);
		KT1_CHECK(!(a == b));
		KT1_CHECK(b.groundTier >= a.groundTier && b.shadowMinPx >= a.shadowMinPx && b.markReach <= a.markReach
			&& b.effectReach <= a.effectReach && b.animScale >= a.animScale && b.shadows <= a.shadows);
	}
	KT1_CHECK(At(TOP - 1).shadows && !At(TOP).shadows);
	Cuts c;
	c = Toward(c, At(TOP), 0.1f);
	KT1_CHECK(c.markReach > 0.9f && c.markReach < 1.0f);
	for (int i = 0; i < 20; ++i) c = Toward(c, At(TOP), 0.1f);
	KT1_CHECK(c == At(TOP));
}

namespace {

// a scene whose pictures take `rest` ms and the marks `traces` and `plates` on top, played for some seconds
struct MarksScene {
	Controller c{MarksConfig()};
	Cuts now;
	double seconds = 0.0;
	int turns = 0, lastBy = 0;
	float steepest = 0.0f;               // the most a share changed in one picture
	void Run(float rest, float traces, float plates, double forSeconds, float sim = 0.0f) {
		for (const double end = seconds + forSeconds; seconds < end;) {
			const float wall = rest + traces * (now.traces > 0.0f) + plates * (now.plates > 0.0f);
			seconds += wall / 1000.0f;
			const int was = c.Level();
			c.Frame({wall, sim * wall, 0.0f, wall * 0.5f});
			const int by = c.Level() - was;
			if (by != 0 && lastBy != 0 && by != lastBy) ++turns;
			if (by != 0) lastBy = by;
			const Cuts next = Toward(now, MarksAt(c.Level()), wall / 1000.0f);
			steepest = std::max({steepest, std::abs(next.traces - now.traces), std::abs(next.plates - now.plates)});
			now = next;
		}
	}
};

} // namespace

KT1_CASE("ACUT-MARKS", "slow pictures fade the tracks and scorch marks, then the plates; both come back when there is room") {
	MarksScene m;
	m.Run(15.0f, 1.0f, 1.0f, 30.0);          // 59 a second
	KT1_CHECK(m.now == Cuts{});
	m.Run(27.0f, 2.0f, 4.0f, 2.0);           // the base close up: 30 a second
	KT1_CHECK(m.c.Level() >= NoTraces && m.now.traces < 1.0f && m.now.plates == 1.0f);
	m.Run(27.0f, 2.0f, 4.0f, 8.0);
	KT1_CHECK(m.now == MarksAt(NoPlates));
	m.Run(8.0f, 1.0f, 1.0f, 40.0);
	KT1_CHECK(m.now == Cuts{});
	KT1_CHECK(m.steepest < 0.02f);
	KT1_CHECK_EQ(m.turns, 1);
}

KT1_CASE("ACUT-MARKS-ALONE", "the marks step touches nothing else, and a slow simulation does not hold it back") {
	for (int i = 0; i < MarksCount; ++i) {
		Cuts c = MarksAt(i);
		c.traces = c.plates = 1.0f;
		KT1_CHECK(c == Cuts{});
	}
	MarksScene m;
	m.Run(40.0f, 1.0f, 0.5f, 10.0, 0.8f);
	KT1_CHECK_EQ(m.c.Level(), NoPlates);
	m.c.SetOn(false);
	KT1_CHECK_EQ(m.c.Level(), 0);
}

KT1_CASE("ACUT-MARKS-STEADY", "two minutes at one load never go up and down, up to marks of a third of the picture") {
	for (float wall = 12.0f; wall < 45.0f; wall += 0.5f) {
		for (const float share : {0.05f, 0.18f, 0.3f}) {
			MarksScene m;
			m.Run(wall * (1.0f - share), wall * share * 0.4f, wall * share * 0.6f, 120.0);
			KT1_CHECK_EQ(m.turns, 0);
		}
	}
}
