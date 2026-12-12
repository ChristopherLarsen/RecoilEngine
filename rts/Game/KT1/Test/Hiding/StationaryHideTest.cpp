/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 stationary hide cases (12-007).
#include "Game/KT1/Core/Hiding/StationaryHide.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Hiding;
HideConfig Cfg() { HideConfig c; c.waitSteps = 5; c.hiddenSightMult = 0.5f; return c; }   // test values
}

KT1_CASE("STHIDE-WAIT", "a built unit that stands still and quiet hides after the wait, not before") {
	StationaryHide h; HideInput in; in.built = true;
	for (int i = 0; i < 4; ++i) KT1_CHECK(!h.Step(Cfg(), in));
	KT1_CHECK(h.Step(Cfg(), in));
	KT1_CHECK_EQ(h.SightMult(Cfg()), 0.5f);
}

KT1_CASE("STHIDE-REVEAL", "moving or firing shows it at once and restarts the wait") {
	StationaryHide h; HideInput in; in.built = true;
	for (int i = 0; i < 5; ++i) h.Step(Cfg(), in);
	KT1_CHECK(h.Hidden());
	in.moving = true;
	KT1_CHECK(!h.Step(Cfg(), in));
	in.moving = false;
	for (int i = 0; i < 4; ++i) KT1_CHECK(!h.Step(Cfg(), in));
	KT1_CHECK(h.Step(Cfg(), in));
	in.fired = true;
	KT1_CHECK(!h.Step(Cfg(), in));
	KT1_CHECK_EQ(h.Waited(), 0);
	KT1_CHECK_EQ(h.SightMult(Cfg()), 1.0f);
}

KT1_CASE("STHIDE-SWITCH", "an unbuilt unit or one with the switch off never hides; save round-trips") {
	StationaryHide h; HideInput in;
	for (int i = 0; i < 9; ++i) KT1_CHECK(!h.Step(Cfg(), in));   // not built
	in.built = true; in.allowed = false;
	for (int i = 0; i < 9; ++i) KT1_CHECK(!h.Step(Cfg(), in));
	in.allowed = true;
	for (int i = 0; i < 5; ++i) h.Step(Cfg(), in);
	KT1::Core::Registry::Writer w; h.Save(w);
	KT1::Core::Registry::Reader r(w.Bytes()); StationaryHide g;
	KT1_CHECK(g.Load(r)); KT1_CHECK(g.Hidden());
}
