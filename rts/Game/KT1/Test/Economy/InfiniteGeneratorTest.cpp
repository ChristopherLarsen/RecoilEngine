/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core cases (SPC-014): an infinite generator books what its army will draw each settle, up to its caps;
// switched off or destroyed it books nothing and other producers are unaffected; the caps of two are filled in unit id
// order.

#include <cmath>
#include <map>
#include <set>

#include "Game/KT1/Core/Economy/EconomyStep.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Economy;

bool Near(float a, float b, float slack = 0.002f) { return std::fabs(a - b) <= slack; }

struct Game: World {
	std::map<UnitId, int> team;
	std::set<UnitId> off;
	Amounts stored[2] = {{0, 0}, {0, 0}};
	Amounts storage[2] = {{1000, 1000}, {1000, 1000}};
	bool Active(UnitId u) const override { return off.count(u) == 0; }
	int32_t Team(UnitId u) const override {
		const auto it = team.find(u);
		return it == team.end() ? -1 : it->second;
	}
	bool Free(int32_t) const override { return false; }
	Amounts Stored(int32_t t) const override { return stored[t]; }
	Amounts Storage(int32_t t) const override { return storage[t]; }
	bool Passes(int32_t) const override { return false; }
	bool Takes(int32_t, int32_t) const override { return false; }
};

// the settle's averaging time is one settle: a seeded draw is its per-second spend at once
StepValues At(int stepsPerSecond, float spendSeconds) {
	StepValues v;
	v.stepsPerSecond = static_cast<float>(stepsPerSecond);
	v.stepsPerSettle = stepsPerSecond / 10;
	v.settlesPerSecond = v.stepsPerSecond / static_cast<float>(v.stepsPerSettle);
	v.spendSeconds = spendSeconds;
	return v;
}

// one settle, every grant accepted; the store is carried into the game
void Settle(EconomyStep& e, Game& game, Step now) {
	e.Open(now, game);
	Grant g;
	while (e.Next(g)) e.Done(true);
	e.Close(now, game);
	for (int t = 0; t < e.Teams(); ++t)
		if (e.ArmyOf(t).active) game.stored[t] = e.Store(t);
}

DefEconomy Generator(float mass, float energy) {
	DefEconomy d;
	d.production = {mass, energy};
	return d;
}

DefEconomy Infinite(float massCap, float energyCap) {
	DefEconomy d;
	d.infinite = true;
	d.productionCap = {massCap, energyCap};
	return d;
}

} // namespace

KT1_RATE_CASE("ECOS-INFINITE-DEMAND", "an infinite generator books the army's demand: its room and spend, less other income") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps, 0.1f));
	Game game;
	game.team[2] = 0;
	game.team[7] = 0;
	e.Units().Finished(2, Generator(10000, 10000));
	e.Units().Finished(7, Infinite(105, 1050));
	e.Request({0, {5, 5}, NO_UNIT, 1, 1});       // 5 a settle at ten settles a second: 50 a second averaged
	Settle(e, game, 0);
	KT1_CHECK(Near(e.SpendOf(0).granted.m, 50));
	game.stored[0] = {0, 0};
	Settle(e, game, sps / 10);                   // 10000 of room plus 50, less the other producer's 10000 a second
	KT1_CHECK(Near(e.Units().Booked(7).m, 50));
	KT1_CHECK(Near(e.Units().Booked(7).e, 50));
	KT1_CHECK(Near(e.Income(0, MASS, game), 10050));
	Settle(e, game, 2 * (sps / 10));             // the store is full and nothing drawn: no demand
	KT1_CHECK(Near(e.Units().Booked(7).m, 0));
	KT1_CHECK(Near(e.Units().Booked(7).e, 0));
}

KT1_RATE_CASE("ECOS-INFINITE-CAP", "demand above the caps books exactly the caps; two generators share it first-fit in unit id order") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep capped;
	capped.Init(100, 2, At(sps, 0.1f));
	Game alone;
	alone.team[7] = 0;
	capped.Units().Finished(7, Infinite(105, 1050));
	Settle(capped, alone, 0);                    // 10000 of room against caps of 105 and 1050
	KT1_CHECK(Near(capped.Units().Booked(7).m, 105));
	KT1_CHECK(Near(capped.Units().Booked(7).e, 1050));

	EconomyStep shared;
	shared.Init(100, 2, At(sps, 0.1f));
	Game game;
	game.team[2] = 0;
	game.team[3] = 0;
	game.team[4] = 0;
	shared.Units().Finished(2, Generator(9870, 8700));
	shared.Units().Finished(3, Infinite(105, 1050));
	shared.Units().Finished(4, Infinite(105, 1050));
	Settle(shared, game, 0);                     // 130 and 1300 of demand under 210 and 2100 of caps
	KT1_CHECK(Near(shared.Units().Booked(3).m, 105));
	KT1_CHECK(Near(shared.Units().Booked(3).e, 1050));
	KT1_CHECK(Near(shared.Units().Booked(4).m, 25));
	KT1_CHECK(Near(shared.Units().Booked(4).e, 250));
}

KT1_RATE_CASE("ECOS-INFINITE-OFF", "an infinite generator switched off or destroyed books nothing; ordinary producers go on") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps, 0.1f));
	Game game;
	game.team[2] = 0;
	game.team[7] = 0;
	e.Units().Finished(2, Generator(20, 30));
	e.Units().Finished(7, Infinite(105, 1050));
	Settle(e, game, 0);
	KT1_CHECK(Near(e.Units().Booked(7).m, 105));   // room far over the caps, the other producer netted out
	KT1_CHECK(Near(e.Units().Booked(7).e, 1050));
	e.Units().SetProductionOff(7, true);
	game.stored[0] = {0, 0};
	Settle(e, game, sps / 10);
	KT1_CHECK(Near(e.Units().Booked(7).m, 0));
	KT1_CHECK(Near(e.Units().Booked(7).e, 0));
	KT1_CHECK(Near(e.Income(0, MASS, game), 20));
	KT1_CHECK(Near(e.Income(0, ENERGY, game), 30));
	e.Destroyed(7);
	game.stored[0] = {0, 0};
	Settle(e, game, 2 * (sps / 10));
	KT1_CHECK(Near(e.Units().Booked(7).m, 0));
	KT1_CHECK(Near(e.Income(0, MASS, game), 20));
	KT1_CHECK(Near(e.Income(0, ENERGY, game), 30));
}
