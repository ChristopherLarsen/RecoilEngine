/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 F2 (docs/pathing/factory-exit-rally-investigation.md): single-click priority between a factory and the unit in
// or on it. Original: FAF 3840 factory pilot P5, three single clicks, each selected the factory. Distances are ray
// lengths into the selection volumes; both hit orders are checked since the quad walk has no fixed order.

#include "../KT1Test.h"
#include "Game/KT1/Core/BuildSteps/Rolloff.h"
#include "Game/KT1/Core/HudSelect/ClickHit.h"

using namespace KT1::Core::HudSelect;
namespace CB = KT1::Core::BuildSteps;

namespace {

// the winner of a factory and a unit under one ray, either hit first
bool FactoryWins(KT1::Test::Case& testCase, const RayHit& factory, const RayHit& unit, bool held) {
	const bool unitFirst = !ClickReplaces(&unit, factory, held);          // unit kept: unit wins
	const bool factoryFirst = !ClickReplaces(&factory, unit, held);       // factory kept: factory wins
	KT1_CHECK(unitFirst == !factoryFirst);   // the order of the walk does not change the pick
	return factoryFirst;
}

const RayHit FACTORY = {10, 40, true};
const RayHit INSIDE = {20, 30, false};   // the tank's volume inside the factory's (the factory centre)
const RayHit ABOVE = {5, 25, false};     // the tank's volume poking above the factory's (a click over the tank)

// a factory at (1000, 1000) watching unit 7 until it is 40 clear of its centre
CB::Rolloff Watched() {
	CB::Rolloff r;
	CB::RolloffTimes t;
	t.stepsPerSecond = 10;
	t.checkS = 0.1f;
	r.Init(16, t);
	CB::Watch w;
	w.unit = 7;
	w.x = 1000;
	w.z = 1000;
	w.radius = 40;
	r.ReleasedOnGround(3, w);
	return r;
}

} // namespace

KT1_CASE("CLICK-HIT-STOCK", "with nothing held the stock rule stands: a unit in or over a factory wins it") {
	KT1_CHECK(!FactoryWins(testCase, FACTORY, INSIDE, false));
	KT1_CHECK(!FactoryWins(testCase, FACTORY, ABOVE, false));
	KT1_CHECK(ClickReplaces(nullptr, FACTORY, false));
}

KT1_CASE("CLICK-HIT-BUILD-CENTRE", "F2, P5 building-center: a click on the factory centre during the build selects the factory") {
	KT1_CHECK(FactoryWins(testCase, FACTORY, INSIDE, true));
}

KT1_CASE("CLICK-HIT-BUILD-OVER", "F2, P5 building-child: a click directly over the unit being built selects the factory") {
	KT1_CHECK(FactoryWins(testCase, FACTORY, ABOVE, true));
}

KT1_CASE("CLICK-HIT-PAD-READY", "F2, P5 ready-child: a finished unit the factory's roll-off still watches loses to the factory") {
	const CB::Rolloff r = Watched();
	KT1_CHECK_EQ(r.Watching(3), 7);
	KT1_CHECK(FactoryWins(testCase, FACTORY, ABOVE, r.Watching(3) == 7));
	KT1_CHECK(FactoryWins(testCase, FACTORY, INSIDE, r.Watching(3) == 7));
}

KT1_CASE("CLICK-HIT-ROLLED-OFF", "control: once the roll-off sees the unit clear of the pad it is picked as stock") {
	CB::Rolloff r = Watched();
	const auto away = [](CB::UnitId, float& x, float& z) { x = 1050; z = 1000; return true; };
	r.Holding(3, 1, away);
	KT1_CHECK_EQ(r.Watching(3), -1);
	KT1_CHECK(!FactoryWins(testCase, FACTORY, ABOVE, r.Watching(3) == 7));
	KT1_CHECK(!FactoryWins(testCase, FACTORY, INSIDE, r.Watching(3) == 7));
	KT1_CHECK_EQ(r.Watching(-1), -1);
	KT1_CHECK_EQ(r.Watching(99), -1);
}

KT1_CASE("CLICK-HIT-FACINGS", "F2 #6: for each facing (S, E, N, W) the unit still on the pad loses, and wins once it rolls 50 out") {
	const float dirs[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
	for (const auto& d: dirs) {
		CB::Rolloff r = Watched();
		const float ox = d[0], oz = d[1];
		const auto onPad = [ox, oz](CB::UnitId, float& x, float& z) { x = 1000 + ox * 20; z = 1000 + oz * 20; return true; };
		r.Holding(3, 1, onPad);
		KT1_CHECK_EQ(r.Watching(3), 7);
		KT1_CHECK(FactoryWins(testCase, FACTORY, ABOVE, r.Watching(3) == 7));
		const auto out = [ox, oz](CB::UnitId, float& x, float& z) { x = 1000 + ox * 50; z = 1000 + oz * 50; return true; };
		r.Holding(3, 2, out);
		KT1_CHECK_EQ(r.Watching(3), -1);
		KT1_CHECK(!FactoryWins(testCase, FACTORY, ABOVE, r.Watching(3) == 7));
		KT1_CHECK(!FactoryWins(testCase, FACTORY, INSIDE, r.Watching(3) == 7));
	}
}

KT1_CASE("CLICK-HIT-PAD-CLEARED-STAYS", "F2 #6: after the pad clears, the unit stays selectable even when it comes back over the factory") {
	CB::Rolloff r = Watched();
	const auto away = [](CB::UnitId, float& x, float& z) { x = 1000; z = 1060; return true; };
	r.Holding(3, 1, away);
	const auto back = [](CB::UnitId, float& x, float& z) { x = 1000; z = 1000; return true; };
	r.Holding(3, 2, back);
	KT1_CHECK_EQ(r.Watching(3), -1);
	KT1_CHECK(!FactoryWins(testCase, FACTORY, INSIDE, r.Watching(3) == 7));
}
