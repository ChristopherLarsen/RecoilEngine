// DS-000054, CO1: the unit-wide weapon Busy flag
#include "../KT1Test.h"
#include "Game/KT1/Core/Projectiles/WeaponBusy.h"

#include <vector>

using namespace Core::Projectiles;

namespace {
struct W { int salvoLeft; bool notExclusive; BusyHold hold = {}; };
}

KT1_CASE("WPN-DS54-BUSY-LOCK", "DS-000054: another weapon's salvo blocks firing unless that weapon is NotExclusive") {
	constexpr int F = 100;
	const auto holds = [](const W& w) { return HoldsBusy(w.salvoLeft, false, w.notExclusive, w.hold, F); };
	KT1_CHECK(HoldsBusy(3, false, false, {}, F));
	KT1_CHECK(!HoldsBusy(0, false, false, {}, F));
	KT1_CHECK(!HoldsBusy(3, false, true, {}, F));
	KT1_CHECK(!HoldsBusy(3, true, false, {}, F));           // a burning beam
	std::vector<W> racks{{9, false}, {0, false}};          // rack 0 mid-salvo
	KT1_CHECK(BusyByOther(racks, 1, holds));                // rack 1 waits
	KT1_CHECK(!BusyByOther(racks, 0, holds));               // its own salvo does not count
	racks[0].notExclusive = true;
	KT1_CHECK(!BusyByOther(racks, 1, holds));               // NotExclusive never holds the unit
	std::vector<W> idle{{0, false}, {0, false}};
	KT1_CHECK(!BusyByOther(idle, 1, holds));
}

KT1_CASE("WPN-CO1-BUSY-CYCLE", "CO1: a gun holds its unit through charge, salvo and rack reload") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	// the T2 bot's gatling: charge 30 frames, 15 shots 6 frames apart, rack reload 60
	BusyHold h;
	ExtendHold(h, 100, 130, false);
	KT1_CHECK(!HoldsBusy(0, false, false, h, 102));         // the other guns of this tick still go
	KT1_CHECK(HoldsBusy(0, false, false, h, 103) && HoldsBusy(0, false, false, h, 129));
	KT1_CHECK(!HoldsBusy(0, false, false, h, 130));         // charged: ready
	StartHold(h, 130);
	KT1_CHECK(!HoldsBusy(14, false, false, h, 132) && HoldsBusy(14, false, false, h, 133));
	RackHold(h, 214, 6, 60, 274);
	KT1_CHECK(HoldsBusy(0, false, false, h, 214) && HoldsBusy(0, false, false, h, 279));
	ExtendHold(h, 274, 304, true);                          // the next charge joins on without a gap
	KT1_CHECK(HoldsBusy(0, false, false, h, 280) && HoldsBusy(0, false, false, h, 303));
	KT1_CHECK(!HoldsBusy(0, false, false, h, 304));
	BusyHold plain;
	RackHold(plain, 214, 6, 0, 221);
	// no rack reload: free one salvo delay after the last shot (DefaultProjectileWeapon.lua 1130-1139), a reload that ends then adds nothing
	KT1_CHECK(HoldsBusy(0, false, false, plain, 214) && HoldsBusy(0, false, false, plain, 219));
	KT1_CHECK(!HoldsBusy(0, false, false, plain, 220));
	KT1_CHECK(!HoldsBusy(0, false, true, plain, 215));      // a NotExclusive weapon frees the unit for the wait
	BusyHold single;
	RackHold(single, 214, 0, 0, 283);
	KT1_CHECK(!HoldsBusy(0, false, false, single, 214));    // one shot, no delay: free at once
	// the parity data's reload of 5.1 s (cycle 61 ticks less the charge) ends a tick after the rack: held until then
	BusyHold clock;
	RackHold(clock, 214, 6, 60, 283);
	KT1_CHECK(HoldsBusy(0, false, false, clock, 280) && HoldsBusy(0, false, false, clock, 282));
	KT1_CHECK(!HoldsBusy(0, false, false, clock, 283));
	ExtendHold(clock, 283, 313, true);
	KT1_CHECK(HoldsBusy(0, false, false, clock, 283) && !HoldsBusy(0, false, false, clock, 313));
	// a reload well past the rack: the weapon stands ready, the unit is free
	BusyHold slow;
	RackHold(slow, 214, 6, 60, 400);
	KT1_CHECK(!HoldsBusy(0, false, false, slow, 280));
}

KT1_CASE("WPN-CO1-BUSY-RESET", "CO1: a gun kept waiting past its reload and three seconds fires anyway") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(!PastHold(300, 27, 416));
	KT1_CHECK(PastHold(300, 27, 417));
	KT1_CHECK(PastHold(0, 0, 1000));                        // never fired: a new target clears the flag
}

KT1_RATE_CASE("WPN-BUSY-RATE", "RR-27: the other guns have a tenth of a second to join a shot, and a ready gun waits three seconds") {
	const int sps = testCase.StepsPerSecond();
	BusyHold h;
	StartHold(h, 0);
	int free = 0;
	while (!HoldsBusy(1, false, false, h, free)) ++free;
	KT1_CHECK_EQ(free * 10, sps);
	KT1_CHECK(!PastHold(0, 0, 3 * sps - 1) && PastHold(0, 0, 3 * sps));
	BusyHold rack;
	RackHold(rack, 0, 0, 2 * sps, 2 * sps + sps / 10);   // the reload ends a tick after the rack: held until then
	KT1_CHECK(HoldsBusy(0, false, false, rack, 2 * sps) && !HoldsBusy(0, false, false, rack, 2 * sps + sps / 10));
}
