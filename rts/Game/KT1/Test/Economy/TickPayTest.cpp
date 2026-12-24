/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: a one-off charge paid tick by tick (TickPay.h).

#include <cmath>
#include <cstdlib>

#include "Game/KT1/Core/Economy/TickPay.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Economy;

namespace {

// settles of three steps until one tick of `tick` is paid
int Settles(float tick, float share) {
	float rest = 0, pending = 0;
	for (int n = 1; n < 100; ++n) {
		float asked[3];
		for (float& a : asked) { a = PayAsk(rest, tick, pending, tick / 3); pending += a; }
		bool paid = false;
		for (const float a : asked) if (a > 0 && !paid) paid = PayGrant(rest, tick, pending, a, share);
		if (paid) return n;
	}
	return -1;
}

} // namespace

KT1_CASE("ECOB-TICK-PAY", "a tick takes one settle at full supply, 13 at 75 % and 25 at 50 %, and none without supply") {
	// PARITY:faf-re CEconomyEvent.cpp:714 with CEconomy.cpp:236-242, 458-459
	for (const float tick : {10.0f, 1.5f, 33.333f, 1.0f / 73}) {
		KT1_CHECK_EQ(Settles(tick, 1.0f), 1);
		KT1_CHECK(std::abs(Settles(tick, 0.75f) - 13) <= 1);
		KT1_CHECK(std::abs(Settles(tick, 0.5f) - 25) <= 1);
		KT1_CHECK_EQ(Settles(tick, 0.0f), -1);
	}
}

KT1_CASE("ECOB-TICK-WHOLE", "an event is int(seconds x 10) ticks, at least one, its cost split evenly and the last ending on the cost") {
	// PARITY:faf-re CEconomyEvent.cpp:635, 648-653
	KT1_CHECK_EQ(WholeTicks(8.37f), 83);
	KT1_CHECK_EQ(WholeTicks(10.0f), 100);
	KT1_CHECK_EQ(WholeTicks(0.05f), 1);
	KT1_CHECK_EQ(WholeTicks(0.0f), 1);
	for (const int ticks : {1, 7, 83, 1300}) {
		float paid = 0;
		int n = 0;
		while (paid < 1000 && n <= ticks) {
			const float tick = PayTick(1000, ticks, paid);
			KT1_CHECK(std::abs(tick - 1000.0f / ticks) < 0.001f);
			paid += tick;
			++n;
		}
		KT1_CHECK_EQ(n, ticks);
		KT1_CHECK_EQ(paid, 1000.0f);
	}
}
