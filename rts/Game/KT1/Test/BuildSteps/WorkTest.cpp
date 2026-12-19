/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core cases (S18): the set-up latency, a settle's build, repair and reclaim, the paid-so-far ledger, the
// factory roll-off and the capture ledger. Amounts are chosen to be exact in float where a case compares for equality.

#include <cmath>
#include <vector>

#include "Game/KT1/Core/BuildSteps/Capture.h"
#include "Game/KT1/Core/BuildSteps/Rolloff.h"
#include "Game/KT1/Core/BuildSteps/Work.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::BuildSteps;

bool Near(float a, float b, float slack = 0.001f) { return std::fabs(a - b) <= slack; }

Latency::Call At(int32_t now, int32_t target, bool moving = false) {
	Latency::Call c;
	c.key = {WorkKind::Site, target};
	c.now = now;
	c.settleSteps = 3;
	c.moving = moving;
	c.latencySteps = 6;
	return c;
}

} // namespace

KT1_CASE("ECOB-LATENCY", "work starts a latency after the builder stands at it; moving, a gap or a new target start over") {
	Latency l;
	l.Init(8);
	KT1_CHECK(!l.Done(1, At(0, 5)));
	KT1_CHECK(!l.Done(1, At(3, 5)));
	KT1_CHECK(l.Done(1, At(6, 5)));
	KT1_CHECK(l.Done(1, At(10, 5)));          // a gap of one settle and a step is still the same work
	KT1_CHECK(!l.Done(1, At(15, 5)));         // a longer gap is new work
	KT1_CHECK(!l.Done(1, At(18, 5, true)));   // moving restarts the clock
	KT1_CHECK(!l.Done(1, At(21, 5)));         // the first standing settle after the move is the start (ORD-006 v3 R2)
	KT1_CHECK(!l.Done(1, At(24, 5)));
	KT1_CHECK(l.Done(1, At(27, 5)));
	KT1_CHECK(!l.Done(1, At(30, 6)));         // another target
	Latency::Call factory = At(33, 7, true);
	factory.anySpeed = true;
	factory.immediate = true;
	KT1_CHECK(l.Done(1, factory));
}

KT1_CASE("ECOB-BUILD", "a build adds rate over build time a settle; health grows with it and damage is kept") {
	const float part = BuildPart(10, 100, 10);
	KT1_CHECK(Near(part, 0.01f, 1e-6f));
	float health = 40;       // 10 under the 50 its progress gives
	float progress = 0.5f;
	Advance(0.25f, 0, 100, health, progress);
	KT1_CHECK_EQ(progress, 0.75f);
	KT1_CHECK_EQ(health, 65.0f);
	Advance(0.5f, 0, 100, health, progress);
	KT1_CHECK_EQ(progress, 1.0f);
	KT1_CHECK_EQ(health, 90.0f);
	const Repair r = RepairStep(10, 100, 200, 0.75f, 10);
	KT1_CHECK(Near(r.costPart, 0.0075f, 1e-6f));
	KT1_CHECK(Near(r.health, 2.0f, 1e-5f));
	KT1_CHECK_EQ(Repaired(199.5f, 200, 2), 200.0f);
	KT1_CHECK_EQ(Repaired(100, 200, 2), 102.0f);
}

KT1_CASE("ECOB-WRECK", "a wreck is used up mass and energy evenly; the last step takes exactly what is left") {
	const Amounts value = WreckValue({100, 50}, {80, 50});
	KT1_CHECK_EQ(value.m, 100.0f);
	// factor 4, rate 25, multiplier 1, 10 settles a second: a tenth of the wreck a settle
	Taken t = WreckStep(value, {100, 50}, 25, 4, 1, 10);
	KT1_CHECK(Near(t.gain.m, 10) && Near(t.gain.e, 5) && !t.gone && t.changed);
	KT1_CHECK(Near(t.progress, 0.9f));
	t = WreckStep(value, {10, 5}, 25, 4, 1, 10);
	KT1_CHECK(t.gone && t.gain.m == 10.0f && t.gain.e == 5.0f);
	t = WreckStep(value, {0, 0.0001f}, 25, 4, 1, 10);
	KT1_CHECK(t.gone && t.gain.e == 0.0001f);
	t = WreckStep({0, 0}, {0, 0}, 25, 4, 1, 10);
	KT1_CHECK(t.gone && t.gain.m == 0.0f);
}

KT1_CASE("ECOB-PROP", "a prop is used up in mult x max(mass, energy) / (factor x rate) seconds, both paid evenly; mass that does not fit is lost") {
	// factor 4, rate 5, mult 0.5, 10 settles a second: max 40 -> a tenth of 40 x ... part = 4*5/(0.5*40)/10 = 0.1
	Taken t = PropStep({20, 40}, {20, 40}, 5, 4, 0.5f, 10, 100);
	KT1_CHECK(Near(t.gain.m, 2) && Near(t.gain.e, 4) && Near(t.left.m, 18) && Near(t.left.e, 36) && !t.gone);
	t = PropStep({20, 40}, {20, 40}, 5, 4, 0.5f, 10, 0.5f);
	KT1_CHECK(Near(t.gain.m, 0.5f) && Near(t.left.m, 18));
	// energy-heavy tree: time follows the energy, not the mass
	t = PropStep({1, 40}, {1, 40}, 5, 4, 0.5f, 10, 100);
	KT1_CHECK(Near(t.gain.e, 4) && Near(t.gain.m, 0.1f));
	t = PropStep({0, 3}, {0, 40}, 5, 4, 0.5f, 10, 100);       // energy only: 4 a settle, 3 left
	KT1_CHECK(Near(t.gain.e, 3) && t.gone);
	t = PropStep({0, 40}, {0, 40}, 5, 4, 0.5f, 10, 100);
	KT1_CHECK(Near(t.gain.e, 4) && Near(t.left.e, 36) && !t.gone);
	t = PropStep({0, 0}, {0, 0}, 5, 4, 0.5f, 10, 100);
	KT1_CHECK(t.gone);
	// whole job: 10 mass / 20 energy, factor 5, rate 1, mult 0.5: 20/(10) = 2 s = 20 settles at 10 a second
	Amounts left{10, 20};
	int settles = 0;
	while (settles < 100) {
		t = PropStep(left, {10, 20}, 1, 5, PROP_TIME_MULT, 10, 100);
		++settles;
		if (t.gone) break;
		left = t.left;
	}
	KT1_CHECK(settles >= 19 && settles <= 21);
}

KT1_CASE("ECOB-UNITRECLAIM", "a unit takes multiplier x cost / (factor x rate) seconds, at least one settle") {
	KT1_CHECK(Near(UnitReclaimStep(100, 40, 10, 2, 1, 10).step, 0.02f, 1e-6f));
	KT1_CHECK_EQ(UnitReclaimStep(1, 1, 100, 2, 1, 10).step, 1.0f);
}

KT1_CASE("ECOB-PAID", "what a target was paid starts with the progress it has, adds each grant and gives back a reclaim") {
	Paid p;
	p.Init(4);
	Amounts out;
	KT1_CHECK(!p.Of(2, out));
	p.Start(2, {100, 200}, 0.25f);
	p.Start(2, {100, 200}, 0.5f);          // only the first step counts it
	p.Add(2, {100, 200}, 0.1f, 0.5f);
	KT1_CHECK(p.Of(2, out) && Near(out.m, 30) && Near(out.e, 60));
	p.Take(2, {100, 200}, 0.5f);
	KT1_CHECK(p.Of(2, out) && out.m == 0.0f && out.e == 0.0f);
	p.Forget(2);
	p.Add(2, {100, 200}, 0.1f, 1);         // a grant after the target is gone adds nothing
	KT1_CHECK(!p.Of(2, out));
}

KT1_CASE("ECOB-ROLLOFF", "a factory holds until the finished unit is clear, then the extra hold and the restart") {
	Rolloff r;
	r.Init(4, {30, 6, 0.1f, 0.5f, 0});     // 30 steps a second, 6 steps of animation, checks every 3, restart 15
	float x = 100;
	auto where = [&](UnitId, float& ux, float& uz) {
		ux = x;
		uz = 0;
		return true;
	};
	r.ReleasedOnGround(1, {7, 100, 0, 50, 1.0f, -1, 300});
	KT1_CHECK(r.Holding(1, 306, where));
	x = 160;                               // clear, seen at the next check
	KT1_CHECK(r.Holding(1, 308, where));
	Cleared cleared;
	KT1_CHECK(r.Holding(1, 309, where, &cleared));
	KT1_CHECK_EQ(cleared.at, 309.0f);
	KT1_CHECK(r.Holding(1, 353, where));
	KT1_CHECK(!r.Holding(1, 354, where));  // 309 + 30 extra + 15 restart
	r.Started(1, 400);
	KT1_CHECK(r.Holding(1, 414, where) && !r.Holding(1, 415, where));
	r.ReleasedFixed(2, 100, 2);
	KT1_CHECK(r.Holding(2, 159, where) && !r.Holding(2, 160, where));
	r.ReleasedAir(3, 100, 1);              // 100 + 6 + (0 + 1 + 0.5) x 30
	KT1_CHECK(r.Holding(3, 150, where) && !r.Holding(3, 151, where));
}

KT1_CASE("ECOB-CAPTURE", "each captor advances its own counter and the first finisher wins") {
	Capture c;
	c.Init(16, 90);
	float next = 0;
	const float a = c.Offer(1, 1, 9, 0, 2, 4, next);
	const float b = c.Offer(2, 0, 9, 0, 2, 8, next);
	KT1_CHECK(a == 0.5f && b == 0.25f);
	c.Grant(1, 9, a);
	c.Grant(2, 9, b);
	float p = 0;
	KT1_CHECK(c.Progress(9, p) && p == 0.5f);
	std::vector<CaptureResult> seen;
	auto team = [](UnitId captor, int32_t& out) {
		out = captor == 1 ? 1 : 0;
		return true;
	};
	auto apply = [&](const CaptureResult& r) { seen.push_back(r); };
	c.Settle(3, team, apply);
	KT1_CHECK(seen.size() == 1 && seen[0].end == CaptureEnd::Running && seen[0].progress == 0.5f);
	c.Grant(1, 9, c.Offer(1, 1, 9, 3, 2, 4, next));
	seen.clear();
	c.Settle(6, team, apply);
	KT1_CHECK(seen.size() == 1 && seen[0].end == CaptureEnd::Done && seen[0].team == 1);
	KT1_CHECK_EQ(c.Of(1), -1);
	KT1_CHECK(!c.Progress(9, p));
}

KT1_CASE("ECOB-CAPTURE-LOSS", "a captor given another order takes its work back; unattended work is lost after the grace") {
	Capture c;
	c.Init(16, 90);
	float next = 0;
	c.Grant(1, 9, c.Offer(1, 0, 9, 0, 2, 4, next));
	c.Grant(2, 9, c.Offer(2, 0, 9, 0, 2, 8, next));
	KT1_CHECK(!c.Drop(1, 9));
	float p = 0;
	KT1_CHECK(c.Progress(9, p) && p == 0.25f);
	c.Grant(1, 9, 0.25f);                       // dropped: its grant counts for nothing
	KT1_CHECK(c.Progress(9, p) && p == 0.25f);
	CaptureEnd end = CaptureEnd::Done;
	auto team = [](UnitId, int32_t& out) {
		out = 0;
		return true;
	};
	auto apply = [&](const CaptureResult& r) { end = r.end; };
	c.Settle(90, team, apply);
	KT1_CHECK(end == CaptureEnd::Running);
	c.Settle(91, team, apply);
	KT1_CHECK(end == CaptureEnd::Lost && !c.Progress(9, p));
	c.Grant(2, 9, c.Offer(2, 0, 9, 100, 1, 4, next));
	KT1_CHECK(c.Drop(2, 9));                       // none left
}

KT1_CASE("ECOB-CAPTURE-OWNER", "transfer or death releases pending capture grants and both sides of the ledger") {
	Capture c;
	c.Init(16, 90);
	float next = 0;
	float progress = 0;
	const float step = c.Offer(1, 0, 9, 0, 1, 4, next);
	c.Given(9);
	c.Grant(1, 9, step);
	KT1_CHECK(c.Of(1) == -1 && !c.Progress(9, progress));
	c.Grant(1, 9, c.Offer(1, 0, 9, 3, 1, 4, next));
	c.Destroyed(1);
	KT1_CHECK(!c.Progress(9, progress));
	c.Offer(1, 0, 9, 6, 1, 4, next);
	c.Offer(1, 0, 8, 9, 1, 4, next);
	c.Destroyed(9);
	KT1_CHECK(c.Of(1) == 8);
	c.Given(1);
	KT1_CHECK(!c.Progress(8, progress));
}
