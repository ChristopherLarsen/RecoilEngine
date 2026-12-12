/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 vision spot and remote viewing cases (12-049/050/051/060/061).
#include "Game/KT1/Core/VizSpots/VizSpots.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::VizSpots;
RemoteConfig Cfg() { RemoteConfig c; c.radius = 25; c.reactivateSteps = 3; return c; }   // test values
}

KT1_CASE("VIZ-LIFE", "a timed spot is gone at its end step; a lifetime of -1 stays until removed") {
	SpotBook b;
	const int32_t t = b.Add(1, 10, 20, 30, 100, 5);
	const int32_t f = b.Add(1, 0, 0, 30, 100, FOREVER);
	b.Expire(104); KT1_CHECK(b.Find(t) != nullptr);
	b.Expire(105); KT1_CHECK(b.Find(t) == nullptr); KT1_CHECK(b.Find(f) != nullptr);
	KT1_CHECK(b.Remove(f)); KT1_CHECK(!b.Remove(f));
}

KT1_CASE("VIZ-DEATH", "a unit that dies leaves a spot for its duration; none with no duration") {
	SpotBook b;
	KT1_CHECK_EQ(b.OnUnitDeath(2, 1, 1, 28, 50, 0), NO_SPOT);
	const int32_t s = b.OnUnitDeath(2, 1, 1, 28, 50, 20);
	KT1_CHECK(b.Find(s) != nullptr);
	b.Expire(69); KT1_CHECK(b.Find(s) != nullptr);
	b.Expire(70); KT1_CHECK(b.Find(s) == nullptr);
}

KT1_CASE("VIZ-REMOTE", "remote viewing: asks for the energy, shows after it is paid, a later choice moves the spot") {
	SpotBook b; RemoteViewer v; RemoteInput in;
	in.hasRequest = true; in.reqX = 5; in.reqZ = 6;
	KT1_CHECK(v.Step(b, Cfg(), 1, 0, in) == RemoteWant::PayInitial);
	KT1_CHECK_EQ(b.CountEnabled(), 0);
	in.hasRequest = false; in.initialPaid = true;
	KT1_CHECK(v.Step(b, Cfg(), 1, 1, in) == RemoteWant::None);
	const Spot* s = b.Find(v.SpotId());
	KT1_CHECK(s && s->enabled && s->x == 5 && s->z == 6 && s->radius == 25 && s->endStep == FOREVER);
	in.initialPaid = false; in.hasRequest = true; in.reqX = 9; in.reqZ = 9;
	v.Step(b, Cfg(), 1, 2, in);
	KT1_CHECK(b.Find(v.SpotId())->x == 5);          // the old place stays until the new one is paid
	in.hasRequest = false; in.initialPaid = true;
	v.Step(b, Cfg(), 1, 3, in);
	KT1_CHECK(b.Find(v.SpotId())->x == 9);
	KT1_CHECK_EQ(static_cast<int32_t>(b.All().size()), 1);
}

KT1_CASE("VIZ-UPKEEP", "short upkeep switches the view off for the recharge, then it comes back; death removes it") {
	SpotBook b; RemoteViewer v; RemoteInput in;
	in.hasRequest = true; in.initialPaid = true; in.reqX = 1; in.reqZ = 1;
	v.Step(b, Cfg(), 1, 0, in);
	in.hasRequest = false; in.initialPaid = false;
	KT1_CHECK(v.WantsUpkeep());
	in.upkeepMet = false; v.Step(b, Cfg(), 1, 1, in);
	KT1_CHECK_EQ(b.CountEnabled(), 0); KT1_CHECK(v.Charging());
	in.upkeepMet = true;
	v.Step(b, Cfg(), 1, 2, in); v.Step(b, Cfg(), 1, 3, in);
	KT1_CHECK_EQ(b.CountEnabled(), 0);
	v.Step(b, Cfg(), 1, 4, in);
	KT1_CHECK_EQ(b.CountEnabled(), 1);
	in.alive = false; v.Step(b, Cfg(), 1, 5, in);
	KT1_CHECK_EQ(static_cast<int32_t>(b.All().size()), 0);
}

KT1_CASE("VIZ-SWITCH", "switching intel off hides the view, switching on shows the kept place; save round-trips") {
	SpotBook b; RemoteViewer v; RemoteInput in;
	in.hasRequest = true; in.initialPaid = true; in.reqX = 1; in.reqZ = 2;
	v.Step(b, Cfg(), 1, 0, in);
	in.hasRequest = false; in.initialPaid = false; in.switchedOn = false;
	v.Step(b, Cfg(), 1, 1, in); KT1_CHECK_EQ(b.CountEnabled(), 0);
	in.switchedOn = true; v.Step(b, Cfg(), 1, 2, in); KT1_CHECK_EQ(b.CountEnabled(), 1);
	KT1::Core::Registry::Writer w; b.Save(w); v.Save(w);
	KT1::Core::Registry::Reader r(w.Bytes()); SpotBook b2; RemoteViewer v2;
	KT1_CHECK(b2.Load(r)); KT1_CHECK(v2.Load(r));
	KT1_CHECK_EQ(v2.SpotId(), v.SpotId()); KT1_CHECK_EQ(b2.CountEnabled(), 1);
}
