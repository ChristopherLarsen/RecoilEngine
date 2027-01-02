/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of how planes fight today: run, break off, turn back, trail (docs/movement/AIRCRAFT-RULES.md, "How planes fight").
// They run the engine's own UpdateCombat (PlaneFightRig.h), so they fail when that function changes.
// A check that a proposed mend will change carries its mark; on the day it is built, change the check with the code:
//   MEND-B1 after a drop on for half the reload, a slower and tighter turn, back when the bomb is ready    MEND-B2 the same look for a new order
//   MEND-B3 aims ahead by the real fall    MEND-F1 fighters known as fighters    MEND-S1 speed lost as smoothly as gained (UpdateFlight, not here)
#include <algorithm>
#include <cmath>
#include <random>
#include "Game/KT1/Core/AirAttack/AirAttackState.h"
#include "Game/KT1/Core/AirMove/BreakOff.h"
#include "Game/KT1/Core/AirMove/TargetLead.h"
#include "Game/KT1/Core/Move/ElevationControl.h"
#include "Game/KT1/Test/KT1Test.h"

#if __has_include("Game/KT1/Test/AirMove/PlaneFightRig.slice.inc")
namespace {
namespace At30 {
constexpr int STEPS = 30;
#include "Game/KT1/Test/AirMove/PlaneFightRig.h"
}
namespace At10 {
constexpr int STEPS = 10;
#include "Game/KT1/Test/AirMove/PlaneFightRig.h"
}
} // namespace

#define AT_BOTH_RATES(check) do { if (testCase.StepsPerSecond() == 30) At30::check(testCase); else At10::check(testCase); } while (false)

KT1_RATE_CASE("PLANE-FIGHT-START", "the fight starts 50 from the target, or at the bomb's own reach where that is longer") { AT_BOTH_RATES(Start); }
KT1_RATE_CASE("PLANE-FIGHT-RUN", "nose within 30 degrees: at the place the target will have reached, at top speed and at the height of the attack") { AT_BOTH_RATES(Run); }
KT1_RATE_CASE("PLANE-FIGHT-BREAK-OFF", "nearer than its trigger it flies straight on for a length partly drawn by chance") { AT_BOTH_RATES(Straight); }
KT1_RATE_CASE("PLANE-FIGHT-CLOSE-TARGET", "from a new target close by it flies away first") { AT_BOTH_RATES(Close); }
KT1_RATE_CASE("PLANE-FIGHT-TURN-BACK", "one of three turns by chance, 2.95 to 5.9 s, two at the least speed, until its nose is near the target") { AT_BOTH_RATES(Back); }
KT1_RATE_CASE("PLANE-FIGHT-LONG-TURN", "after 9.8 s of turning it flies straight on") { AT_BOTH_RATES(Long); }
KT1_RATE_CASE("PLANE-FIGHT-TRAIL", "behind an aircraft that flies its way it keeps a second of flight as gap") { AT_BOTH_RATES(Trail); }
KT1_RATE_CASE("PLANE-FIGHT-MAP-EDGE", "after an aircraft off the map it turns back to the middle until 4.9 inside") { AT_BOTH_RATES(Edge); }
KT1_RATE_CASE("PLANE-FIGHT-LOOP", "a heavy bomber is back over a standing target after about 6.6 s") { AT_BOTH_RATES(Loop); }
#else
KT1_CASE("PLANE-FIGHT", "needs the game's tools/engine/core_tests.py that cuts KT1 slices (c9c53343f7 or later)") { KT1_CHECK(false); }
#endif
