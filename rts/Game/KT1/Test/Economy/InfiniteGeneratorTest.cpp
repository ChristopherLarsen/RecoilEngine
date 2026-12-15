/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY:09-034. The generator follows the demand not covered by the rest of its army.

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

KT1_RATE_CASE("ECOS-INFINITE-DEMAND", "current requests beyond other income add to base production, independent of storage") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps, 0.1f));
	Game game;
	game.team[2] = game.team[7] = 0;
	game.team[4] = 1;
	e.Units().Finished(2, Generator(20, 30));
	e.Units().Finished(4, Generator(1000, 1000)); // another army never reduces this army's need
	auto gen = Infinite(105, 1050);
	gen.production = {5, 10};
	e.Units().Finished(7, gen);
	Settle(e, game, 0);
	KT1_CHECK(Near(e.Units().Booked(7).m, 5) && Near(e.Units().Booked(7).e, 10));
	game.stored[0] = game.storage[0];
	for (int i = 1; i <= 2; ++i) {
		e.Request({0, {5, 2}, NO_UNIT, 1, 1});
		Settle(e, game, i * (sps / 10));
		KT1_CHECK(Near(e.Units().Booked(7).m, 35) && Near(e.Units().Booked(7).e, 10));
		KT1_CHECK(Near(e.Income(0, MASS, game), 55));
	}
	Settle(e, game, 3 * (sps / 10));
	KT1_CHECK(Near(e.Units().Booked(7).m, 5));
}

KT1_RATE_CASE("ECOS-INFINITE-CAP", "each generator accounts for peer income, standing upkeep and its own caps") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps, 0.1f));
	Game game;
	game.team[2] = game.team[3] = game.team[4] = 0;
	DefEconomy consumer;
	consumer.upkeep = {0, 250};
	e.Units().Finished(2, consumer);
	e.Units().Finished(3, Infinite(105, 150));
	e.Units().Finished(4, Infinite(85, 110));
	e.Request({0, {30, 0}, NO_UNIT, 1, 1});
	Settle(e, game, 0);
	KT1_CHECK(Near(e.Units().Booked(3).m, 105) && Near(e.Units().Booked(3).e, 150));
	KT1_CHECK(Near(e.Units().Booked(4).m, 85) && Near(e.Units().Booked(4).e, 110));
	Settle(e, game, sps / 10);
	KT1_CHECK(Near(e.Units().Booked(3).e, 140) && Near(e.Units().Booked(4).e, 100));
}

KT1_RATE_CASE("ECOS-INFINITE-OFF", "a disabled or destroyed generator books nothing without affecting ordinary producers") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps, 0.1f));
	Game game;
	game.team[2] = game.team[7] = 0;
	e.Units().Finished(2, Generator(20, 30));
	e.Units().Finished(7, Infinite(105, 1050));
	e.Request({0, {20, 0}, NO_UNIT, 1, 1});
	Settle(e, game, 0);
	KT1_CHECK(Near(e.Units().Booked(7).m, 105));
	e.Units().SetProductionOff(7, true);
	Settle(e, game, sps / 10);
	KT1_CHECK(Near(e.Units().Booked(7).m, 0) && Near(e.Units().Booked(7).e, 0));
	KT1_CHECK(Near(e.Income(0, MASS, game), 20));
	e.Destroyed(7);
	Settle(e, game, 2 * (sps / 10));
	KT1_CHECK(Near(e.Units().Booked(7).m, 0));
	KT1_CHECK(Near(e.Income(0, ENERGY, game), 30));
}
