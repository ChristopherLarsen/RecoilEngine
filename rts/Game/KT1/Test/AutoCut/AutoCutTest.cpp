/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core, engine-free, on real pictures. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only ACUT-

#include "../KT1Test.h"

#include "AutoCutSeries.h"
#include "Game/KT1/Core/AutoCut/AutoCut.h"
#include "Game/KT1/Core/AutoCut/GroundEase.h"

#include <algorithm>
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

constexpr float CLOSE = 600.0f;   // elmos across: a close fight
// seconds of pictures with a wait for a display or a cap of `every` ms; true if the rule turned
bool Run(GroundEase& g, float seconds, float work, float every, float width = CLOSE) {
	bool turned = false;
	for (float t = 0.0f; t < seconds * 1000.0f; ) {
		const float wall = std::max(work, every);
		turned |= g.Frame({wall, 0.0f, wall - work, work}, width);
		t += wall;
	}
	return turned;
}

} // namespace

KT1_CASE("ACUT-GROUND-ZOOM", "zoomed out the ground fades to the 60 path, never jumps, and is full again close up") {
	GroundEase g;
	const GroundConfig c;
	float before = 0.0f, most = 0.0f;
	for (float w = 300.0f; w < 8000.0f; w *= 1.02f) {
		g.Frame({10.0f, 0.0f, 5.0f, 5.0f}, w);
		KT1_CHECK(g.Now() >= before);
		most = std::max(most, g.Now() - before);
		before = g.Now();
		if (w <= c.wideFrom) KT1_CHECK_EQ(g.Now(), 0.0f);
		if (w >= c.wideTo) KT1_CHECK_EQ(g.Now(), 1.0f);
	}
	KT1_CHECK(most < 0.1f);
	g.Frame({10.0f, 0.0f, 5.0f, 5.0f}, CLOSE);
	KT1_CHECK_EQ(g.Now(), 0.0f);
}

KT1_CASE("ACUT-GROUND-RATE", "under 60 pictures a second it goes at every zoom, whatever is slow, and comes back only with clear room") {
	GroundEase g;
	KT1_CHECK(!Run(g, 20.0f, 16.0f, 16.667f));          // a display at 60, just reached
	KT1_CHECK(!Run(g, 20.0f, 5.0f, 16.683f));           // one at 59.94
	KT1_CHECK(Run(g, 2.0f, 18.0f, 0.0f));               // 55
	KT1_CHECK(g.Slow() && g.Now() > 0.0f && g.Now() < 1.0f);
	Run(g, 4.0f, 18.0f, 0.0f);
	KT1_CHECK_EQ(g.Now(), 1.0f);
	KT1_CHECK(!Run(g, 20.0f, 15.0f, 0.0f));             // 66: above 60, no clear room
	KT1_CHECK(Run(g, 5.0f, 12.0f, 16.667f));            // room for 83 on a display at 60
	Run(g, 4.0f, 12.0f, 16.667f);
	KT1_CHECK_EQ(g.Now(), 0.0f);
	GroundEase simulation;                              // the simulation is the limit
	for (int i = 0; i < 40; ++i) simulation.Frame({100.0f, 85.0f, 0.0f, 10.0f}, CLOSE);
	KT1_CHECK(simulation.Slow());
	GroundEase capped;                                  // a cap at 30: the rate alone counts, and it does not swing
	Run(capped, 60.0f, 5.0f, 33.3f);
	KT1_CHECK(capped.Slow());
	KT1_CHECK_EQ(capped.Changes(), 1);
}

KT1_CASE("ACUT-GROUND-CALM", "one hitch or a pause turns nothing; a rate that swings turns it less and less often") {
	GroundEase g;
	Run(g, 5.0f, 8.0f, 0.0f);
	g.Frame({300.0f, 0.0f, 0.0f, 8.0f}, CLOSE);
	KT1_CHECK(!Run(g, 5.0f, 8.0f, 0.0f));
	g.Frame({5000.0f, 0.0f, 0.0f, 8.0f}, CLOSE);
	KT1_CHECK(!Run(g, 5.0f, 8.0f, 0.0f));
	for (int i = 0; i < 40; ++i) {                      // ten minutes, slow and quick in turn
		Run(g, 5.0f, 20.0f, 0.0f);
		Run(g, 10.0f, 10.0f, 0.0f);
	}
	KT1_CHECK(g.Changes() >= 2 && g.Changes() <= 30);
}

KT1_CASE("ACUT-GROUND-PARTS", "each rule has its own switch; off, the player's own ground is back") {
	GroundEase g;
	g.SetParts(ByZoom);
	KT1_CHECK(!Run(g, 10.0f, 30.0f, 0.0f));
	KT1_CHECK_EQ(g.Now(), 0.0f);
	g.SetParts(ByRate);
	Run(g, 10.0f, 8.0f, 0.0f, 8000.0f);
	KT1_CHECK_EQ(g.Now(), 0.0f);
	Run(g, 10.0f, 30.0f, 0.0f);
	KT1_CHECK_EQ(g.Now(), 1.0f);
	g.SetParts(0);
	Run(g, 10.0f, 30.0f, 0.0f, 8000.0f);
	KT1_CHECK_EQ(g.Now(), 0.0f);
}
