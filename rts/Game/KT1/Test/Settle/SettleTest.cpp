/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Settle core cases: the wait, an end at once, what is not standing still, the income that follows, and the saved state.

#include <string>

#include "Game/KT1/Core/Economy/Ledger.h"
#include "Game/KT1/Core/Settle/Settle.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Settle;
constexpr int32_t WAIT = 90;
constexpr Input At(float x, float z) { return {true, false, x, z}; }
constexpr Input STILL = At(100, 200), BUSY{true, true, 100, 200}, OFF{false, false, 100, 200};
}

KT1_CASE("SETTLE-WAIT", "a new unit's first step is reported, unsettled; it settles once, when it has stood for the whole wait") {
	State s;
	KT1_CHECK(s.Step(1, STILL, 10, WAIT) && !s.Settled(1));
	KT1_CHECK(!s.Step(1, STILL, 11, WAIT) && !s.Step(1, STILL, 99, WAIT) && !s.Settled(1));
	KT1_CHECK(s.Step(1, STILL, 100, WAIT) && s.Settled(1));
	KT1_CHECK(!s.Step(1, STILL, 101, WAIT) && s.Settled(1));
	KT1_CHECK(!s.Settled(2));
}

KT1_CASE("SETTLE-END", "on the way it ends at once; the wait starts again at the full stop") {
	State s;
	s.Step(1, STILL, 0, WAIT);
	s.Step(1, STILL, 90, WAIT);
	KT1_CHECK(s.Step(1, BUSY, 91, WAIT) && !s.Settled(1));
	KT1_CHECK(!s.Step(1, BUSY, 92, WAIT));
	KT1_CHECK(!s.Step(1, At(300, 200), 200, WAIT) && !s.Step(1, At(300, 200), 289, WAIT));
	KT1_CHECK(s.Step(1, At(300, 200), 290, WAIT) && s.Settled(1));
	s.Step(1, BUSY, 291, WAIT);
	s.Step(1, STILL, 292, WAIT);
	s.Step(1, BUSY, 350, WAIT);                              // a second order during the wait
	s.Step(1, STILL, 351, WAIT);
	KT1_CHECK(!s.Step(1, STILL, 440, WAIT) && s.Step(1, STILL, 441, WAIT));
}

KT1_CASE("SETTLE-PUSH", "a push with no speed of its own counts, also one of many small steps; less than the drift does not") {
	State s;
	s.Step(1, At(0, 0), 0, WAIT);
	s.Step(1, At(0, 0), 90, WAIT);
	KT1_CHECK(!s.Step(1, At(0.3f, 0.3f), 91, WAIT) && s.Settled(1));
	KT1_CHECK(s.Step(1, At(0.4f, 0.4f), 92, WAIT) && !s.Settled(1));
	KT1_CHECK(!s.Step(1, At(0.4f, 0.4f), 93, WAIT));         // from where the push left it
	KT1_CHECK(s.Step(1, At(0.4f, 0.4f), 183, WAIT) && s.Settled(1));
}

KT1_CASE("SETTLE-READY", "unfinished, stunned or carried is not settled, and each starts the wait again") {
	KT1_CHECK(Ready(false, false, false));
	KT1_CHECK(!Ready(true, false, false) && !Ready(false, true, false) && !Ready(false, false, true));
	State s;
	KT1_CHECK(s.Step(1, OFF, 0, WAIT) && !s.Step(1, OFF, 500, WAIT) && !s.Settled(1));
	KT1_CHECK(!s.Step(1, STILL, 501, WAIT) && !s.Step(1, STILL, 590, WAIT) && s.Step(1, STILL, 591, WAIT));
	KT1_CHECK(s.Step(1, OFF, 592, WAIT) && !s.Settled(1));
}

KT1_CASE("SETTLE-INCOME", "the ledger books all it makes while settled and nothing else") {
	using namespace KT1::Core::Economy;
	Ledger ledger;
	ledger.Init(8);
	DefEconomy def;
	def.production = {7, 300};                               // any amounts: they are the data's
	State s;
	const auto step = [&](const Input& in, int32_t at) { if (s.Step(1, in, at, WAIT)) ledger.SetProductionOff(1, !s.Settled(1)); };
	step(OFF, 0);                                            // under construction
	ledger.Finished(1, def);
	KT1_CHECK(ledger.Booked(1).m == 0 && ledger.Booked(1).e == 0 && !ledger.Rates(1, 1, false).running);
	step(STILL, 1);
	step(STILL, 91);
	KT1_CHECK(ledger.Booked(1).m == 7 && ledger.Booked(1).e == 300 && ledger.Rates(1, 1, false).made.e == 300);
	step(BUSY, 92);
	KT1_CHECK(ledger.Booked(1).m == 0 && ledger.Booked(1).e == 0 && ledger.Rates(1, 1, false).made.e == 0);
}

KT1_CASE("SETTLE-SAVE", "the saved state comes back, writes the same bytes and goes on in step; a cut chunk is refused") {
	State a;
	a.Step(3, STILL, 0, WAIT); a.Step(3, STILL, 90, WAIT); a.Step(7, At(5, 6), 50, WAIT); a.Step(9, BUSY, 90, WAIT);
	KT1::Core::Registry::Writer w; a.Save(w);
	const std::string bytes = w.Bytes();
	State b;
	KT1::Core::Registry::Reader r(bytes);
	KT1_CHECK(b.Load(r) && r.AtEnd());
	KT1_CHECK(b.Settled(3) && !b.Settled(7) && !b.Settled(9));
	KT1::Core::Registry::Writer w2; b.Save(w2);
	KT1_CHECK(w2.Bytes() == bytes);
	KT1_CHECK(!b.Step(7, At(5, 6), 139, WAIT) && b.Step(7, At(5, 6), 140, WAIT) && !b.Step(3, STILL, 140, WAIT));
	State c;
	const std::string part = bytes.substr(0, bytes.size() - 3);
	KT1::Core::Registry::Reader cut(part);
	KT1_CHECK(!c.Load(cut));
}

KT1_RATE_CASE("SETTLE-RATE", "three seconds are three seconds, and a unit moves above 0.3 elmos a second, at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	KT1_CHECK(WaitSteps(3.0f, sps) == 3 * sps && WaitSteps(0.001f, sps) == 1);
	const auto moves = [sps](float elmosPerSecond) { return Moves(elmosPerSecond / sps * (elmosPerSecond / sps), sps); };
	KT1_CHECK(!moves(0) && !moves(0.25f) && moves(0.35f));
}
