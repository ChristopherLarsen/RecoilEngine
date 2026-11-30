/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the shield look of scripts/pm/work.lua ShieldTick.

#include "Game/KT1/Core/UnitAnim/Shield.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
const ShieldLook LOOK{0.1f, 0.6f, 0.45f};   // DESIGN: shield_fx.lua CFG idleOpacity, rippleLife, powerDownLife (test values)
}

KT1_CASE("ANM-SHIELD-01", "opacity: idle at full health, rising as health falls, 1 when empty; clamped") {
	KT1_CHECK(Shield::Opacity(1, 0.1f) == 0.1f);
	KT1_CHECK(Shield::Opacity(0, 0.1f) == 1.0f);
	KT1_CHECK(Shield::Opacity(2, 0.1f) == 0.1f && Shield::Opacity(-1, 0.1f) == 1.0f);
	KT1_CHECK(Shield::Opacity(0.5f, 0.1f) == 0.1f + (1 - 0.1f) * (1 - 0.5f));
}

KT1_CASE("ANM-SHIELD-02", "hits count flashes and set the impact mark; it is live for the impact life") {
	ShieldTrack t;
	Shield::Step(t, true, 1, 100, 30, LOOK);
	KT1_CHECK(t.visible && t.flash == 0 && t.impN == 0 && t.age == -1.0f && !t.live);
	Shield::Hit(t, 1, 2, 3, 100);
	Shield::Hit(t, 4, 5, 6, 101);
	Shield::Step(t, true, 0.5f, 110, 30, LOOK);
	KT1_CHECK(t.flash == 2 && t.impN == 2 && t.ix == 4 && t.iy == 5 && t.iz == 6 && t.live && t.age == float(110 - 101) / 30);
	Shield::Step(t, true, 0.5f, 101 + 18, 30, LOOK);   // 0.6 s: no longer live
	KT1_CHECK(!t.live);
}

KT1_CASE("ANM-SHIELD-03", "down: 0 at once after a collapse; else a fade from the last opacity over the power-down life; 0 before any down") {
	ShieldTrack t;
	Shield::Step(t, false, 1, 10, 30, LOOK);
	KT1_CHECK(!t.visible && t.op == 0);
	Shield::Step(t, true, 0, 20, 30, LOOK);
	KT1_CHECK(t.op == 1.0f);
	Shield::Down(t, false, 30);
	Shield::Step(t, false, 0, 30, 30, LOOK);
	KT1_CHECK(t.op == 1.0f);
	Shield::Step(t, false, 0, 36, 30, LOOK);
	KT1_CHECK(t.op == 1.0f * std::max(0.0f, 1 - float(6) / 30 / 0.45f));
	Shield::Step(t, false, 0, 60, 30, LOOK);
	KT1_CHECK(t.op == 0);
	Shield::Step(t, true, 0, 70, 30, LOOK);
	Shield::Down(t, true, 71);
	Shield::Step(t, false, 0, 71, 30, LOOK);
	KT1_CHECK(t.op == 0);
}
