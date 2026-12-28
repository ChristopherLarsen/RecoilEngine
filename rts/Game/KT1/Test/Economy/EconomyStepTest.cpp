/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core cases (S17): a whole settle through the ledger: income, upkeep, grants, refunds, fields, a unit lost
// during the settle. Rate cases run the same seconds at both sim rates.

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
	std::set<int> computers;
	Amounts stored[2] = {{100, 100}, {0, 0}};
	Amounts storage[2] = {{1000, 1000}, {1000, 1000}};
	bool Active(UnitId u) const override { return off.count(u) == 0; }
	int32_t Team(UnitId u) const override {
		const auto it = team.find(u);
		return it == team.end() ? -1 : it->second;
	}
	bool Free(int32_t) const override { return false; }
	bool Human(int32_t t) const override { return computers.count(t) == 0; }
	Amounts Stored(int32_t t) const override { return stored[t]; }
	Amounts Storage(int32_t t) const override { return storage[t]; }
	bool Passes(int32_t) const override { return false; }
	bool Takes(int32_t, int32_t) const override { return false; }
};

struct Allies: Game {
	bool Passes(int32_t) const override { return true; }
	bool Takes(int32_t, int32_t) const override { return true; }
};

StepValues At(int stepsPerSecond) {
	StepValues v;
	v.stepsPerSecond = static_cast<float>(stepsPerSecond);
	v.stepsPerSettle = stepsPerSecond / 10;
	v.settlesPerSecond = v.stepsPerSecond / static_cast<float>(v.stepsPerSettle);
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

DefEconomy Generator() {
	DefEconomy d;
	d.production = {1, 20};
	return d;
}

DefEconomy Radar() {
	DefEconomy d;
	d.upkeep = {0, 40};
	d.radar = 1000;
	return d;
}

// REQ ECO-003 v10 R5(c): a store run empty by a standing shortfall is empty, whatever the grants round to. One field of 100 energy
// a second on an income of `income`, from a store of 100; nothing is reset, so any remainder is carried on.
void DryField(KT1::Test::Case& testCase, float income) {
	const int sps = testCase.StepsPerSecond(), tick = sps / 10;
	EconomyStep e;
	e.Init(10, 1, At(sps));
	Game game;
	game.team[3] = game.team[4] = 0;
	DefEconomy field = Radar(), generator;
	field.upkeep = {0, 100};
	generator.production = {0, income};
	e.Units().Finished(3, field);
	e.Units().Finished(4, generator);
	const int funded = static_cast<int>(100.0f / ((100.0f - income) / 10.0f));   // whole settles the store can pay
	int now = 0;
	for (int n = 1; n <= funded; ++n, ++now) {
		Settle(e, game, now * tick);
		if (n < funded) KT1_CHECK(!e.Depleted(0) && e.FieldScale(3) == 1.0f);
	}
	Settle(e, game, now++ * tick);              // the rest of the store and the income are both needed in full
	KT1_CHECK_EQ(game.stored[0].e, 0.0f);
	KT1_CHECK(e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);
	bool dry = true;
	for (int n = 0; n < 600; ++n, ++now) {      // a minute of the same shortfall never reaches the return level
		Settle(e, game, now * tick);
		dry = dry && e.Depleted(0) && e.FieldScale(3) == 0.0f;
	}
	KT1_CHECK(dry);
}

} // namespace

KT1_RATE_CASE("ECOS-DISPLAY-RATES", "HUD uses charged upkeep, income and accepted work per second") {
	const auto speed = At(testCase.StepsPerSecond());
	EconomyStep e;
	e.Init(100, 2, speed);
	Game game;
	game.team[7] = game.team[8] = 0;
	auto& units = e.Units();
	units.Finished(7, Generator());
	units.AddUpkeep(7, {0, 40});
	units.SetAdjacency(7, {.mass=1.25f, .upkeep=0.75f});
	e.Request({0, {1, 2}, 8});
	e.Request({0, {5, 6}, 8});
	e.Request({0, {2, 1}, 8});
	e.Open(0, game);
	Grant g;
	KT1_CHECK(e.Next(g));
	e.Done(true);
	KT1_CHECK(e.Next(g));
	e.Done(false);
	KT1_CHECK(e.Next(g));
	e.Done(true);
	e.Close(0, game);
	const auto a = units.Rates(7, 2, false);
	KT1_CHECK(a.running && Near(a.powerDemand, 30) && Near(a.used.e, 30) && Near(a.made.m, 2.5f));
	const auto b = units.Rates(8, 1, false);
	KT1_CHECK(Near(b.used.m, 30) && Near(b.used.e, 30));
	KT1_CHECK(Near(units.Rates(7, 1, true).used.e, 0));
	game.off.insert(7);
	Settle(e, game, speed.stepsPerSettle);
	const auto off = units.Rates(7, 1, false);
	KT1_CHECK(!off.running && Near(off.made.m, 0) && Near(off.used.e, 0) && Near(off.powerDemand, 30));
	KT1_CHECK(Near(units.Rates(8, 1, false).used.m, 0));
}

KT1_RATE_CASE("ECOS-UPGRADE-DRAIN", "an upgrading extractor keeps producing and pays maintenance plus only its accepted work") {
	const auto speed = At(testCase.StepsPerSecond());
	EconomyStep e;
	e.Init(10, 1, speed);
	Game game;
	game.team[7] = 0;
	DefEconomy mex;
	mex.production.m = 10;
	mex.upkeep.e = 20;
	e.Units().Finished(7, mex);
	e.Units().SetWorkSuspended(7, true);
	e.Request({0, {10, 14}, 7, 1, 1});   // cancelled between request and settlement
	e.Request({0, {2, 4}, 7, 1, 2});
	e.Open(0, game);
	Grant grant;
	KT1_CHECK(e.Next(grant) && grant.tag == 1 && e.AwaitingDone());
	e.Done(false);
	KT1_CHECK(!e.AwaitingDone());
	KT1_CHECK(e.Next(grant) && grant.tag == 2 && e.AwaitingDone());
	e.Done(true);
	KT1_CHECK(!e.AwaitingDone() && !e.Next(grant));
	e.Close(0, game);
	KT1_CHECK_EQ(e.RequestedAsked(0, 7).m, 12.0f);
	KT1_CHECK_EQ(e.ArmyOf(0).drawn.m, 2.0f);
	KT1_CHECK_EQ(e.ArmyOf(0).drawn.e, 6.0f);
	game.stored[0] = e.Store(0);
	KT1_CHECK(game.stored[0].m == 99 && game.stored[0].e == 94);
	const auto working = e.Units().Rates(7, 1, false);
	KT1_CHECK(working.running && working.made.m == 10 && working.used.m == 20 && working.used.e == 60);
	e.Units().SetWorkSuspended(7, false);
	Settle(e, game, speed.stepsPerSettle);
	const auto idle = e.Units().Rates(7, 1, false);
	KT1_CHECK(idle.running && idle.made.m == 10 && idle.used.m == 0 && idle.used.e == 20);
	KT1_CHECK(game.stored[0].m == 100 && game.stored[0].e == 92);
}

KT1_RATE_CASE("ECOS-STEP-IDLE", "an idle army clears spending and ages out its previous shortfall without writing stores") {
	const auto speed = At(testCase.StepsPerSecond());
	EconomyStep e;
	e.Init(10, 2, speed);
	Game game;
	game.stored[0] = {8, 1};
	e.Request({0, {4, 2}, 1});
	Settle(e, game, 0);
	KT1_CHECK(e.SpendOf(0).granted.m > 0 && e.SpendOf(0).requested.e > 0);
	KT1_CHECK(e.PowerFraction(0) < 1);
	const auto balance = game.stored[0];
	for (int i = 1; i <= 10; ++i) Settle(e, game, i * speed.stepsPerSettle);
	KT1_CHECK(!e.ArmyOf(0).active && game.stored[0].m == balance.m && game.stored[0].e == balance.e);
	KT1_CHECK_EQ(e.SpendOf(0).granted.m, 0.0f);
	KT1_CHECK_EQ(e.SpendOf(0).requested.e, 0.0f);
	KT1_CHECK_EQ(e.PowerFraction(0), 1.0f);
}

KT1_RATE_CASE("ECOS-STEP-INCOME", "a second of settles books a second of production at either sim rate") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps));
	Game game;
	game.team[7] = 0;
	e.Units().Finished(7, Generator());
	for (int step = 0; step < sps; step += sps / 10) Settle(e, game, step);
	KT1_CHECK(Near(game.stored[0].m, 101));
	KT1_CHECK(Near(game.stored[0].e, 120));
	KT1_CHECK_EQ(e.Units().BookedSettles(7), 10);
	KT1_CHECK_EQ(e.Income(0, ENERGY, game), 20.0f);
}

KT1_RATE_CASE("ECOS-STEP-STALL-BONUS", "a producer's bonus follows its upkeep share without an adjacency multiplier") {
	const int sps = testCase.StepsPerSecond();
	StepValues values = At(sps);
	values.accountingUnit = 0.125f;
	EconomyStep e;
	e.Init(10, 1, values);
	Game game;
	game.team[7] = 0;
	game.stored[0] = {0, 1};
	DefEconomy mex;
	mex.production = {4, 0};
	mex.upkeep = {0, 20};
	e.Units().Finished(7, mex);
	e.Units().SetAdjacency(7, {.mass = 1.5f});
	e.Units().SetExtra(7, {2, 0});
	KT1_CHECK_EQ(e.Income(0, MASS, game), 8.0f);
	Settle(e, game, 0);   // one energy covers half of this settle's upkeep
	KT1_CHECK_EQ(e.Income(0, MASS, game), 4.0f);
	const float before = game.stored[0].m;
	Settle(e, game, sps / 10);
	KT1_CHECK(Near(game.stored[0].m - before, 0.4f));
	KT1_CHECK_EQ(e.Income(0, MASS, game), 0.0f);
}

KT1_RATE_CASE("ECO-002-I", "an extractor of 2 mass a second whose energy is granted at half makes 1 a second") {
	const int sps = testCase.StepsPerSecond();
	StepValues values = At(sps);
	values.accountingUnit = 0.001f;
	EconomyStep e;
	e.Init(10, 1, values);
	Game game;
	game.team[7] = 0;
	game.stored[0] = {0, 0};
	DefEconomy mex;
	mex.production = {2, 0};
	mex.upkeep = {0, 3};
	e.Units().Finished(7, mex);
	for (int i = 0; i < 10; ++i) {
		game.stored[0].e = 0.15f;   // half of this settle's 0.3
		Settle(e, game, i * values.stepsPerSettle);
		KT1_CHECK(Near(e.Income(0, MASS, game), 1.0f));
	}
	// the share of a settle pays the next one's income: nine of the ten at half
	KT1_CHECK(game.stored[0].m > 0.89f && game.stored[0].m < 1.21f);
}

KT1_CASE("ECOS-STORAGE-LOSS", "resources displaced by a capacity loss cannot pay requests or overflow to an ally") {
	Allies game;
	EconomyStep e;
	e.Init(10, 2, At(10));
	game.stored[0] = {100, 100};
	game.storage[0] = {40, 60};
	e.Request({0, {80, 0}, NO_UNIT, 1, 1});
	Settle(e, game, 0);
	KT1_CHECK_EQ(e.ArmyOf(0).drawn.m, 40.0f);
	KT1_CHECK_EQ(game.stored[0].m, 0.0f);
	KT1_CHECK_EQ(game.stored[0].e, 60.0f);
	KT1_CHECK_EQ(e.OverflowGiven(0).e, 0.0f);
	KT1_CHECK_EQ(game.stored[1].e, 0.0f);
}

KT1_CASE("ECOS-STORAGE-GRANT", "storage completed or removed during a grant changes room before surplus sharing") {
	Allies game;
	EconomyStep e;
	e.Init(10, 2, At(10));
	game.storage[0] = {100, 100};
	game.storage[1] = {0, 100};
	e.Gain(0, MASS, 20);
	e.Gain(0, ENERGY, 5);
	e.Request({0, {0, 1}, NO_UNIT, 1, 1});
	e.Open(0, game);
	Grant grant;
	KT1_CHECK(e.Next(grant));
	game.storage[0] = {115, 70};
	game.storage[1] = {3, 100};
	e.Done(true);
	e.Close(0, game);
	KT1_CHECK_EQ(e.Store(0).m, 115.0f);
	KT1_CHECK_EQ(e.Store(0).e, 70.0f);
	KT1_CHECK_EQ(e.OverflowGiven(0).m, 3.0f);
	KT1_CHECK_EQ(e.OverflowGiven(0).e, 4.0f);   // five made less one spent, no displaced storage
	KT1_CHECK(e.ArmyOf(1).active);
	KT1_CHECK_EQ(e.Store(1).m, 3.0f);
	KT1_CHECK_EQ(e.Store(1).e, 4.0f);
}

KT1_CASE("ECOS-STEP-GRANT", "grants come one at a time in the order asked; a failed one is not charged; later asks wait") {
	EconomyStep e;
	e.Init(100, 2, At(30));
	Game game;
	e.Request({0, {10, 0}, NO_UNIT, 1, 101});
	e.Request({0, {5, 0}, NO_UNIT, 2, 102});
	e.Gain(0, MASS, 3);
	e.Open(0, game);
	Grant g;
	KT1_CHECK(e.Next(g));
	KT1_CHECK(g.tag == 101 && g.share == 1);
	KT1_CHECK(!e.Next(g));                       // not until the first is done
	e.Request({0, {1, 0}, NO_UNIT, 3, 103});     // asked from inside a grant
	e.Done(false);
	KT1_CHECK(e.Next(g));
	KT1_CHECK_EQ(g.tag, uint32_t(102));
	e.Done(true);
	KT1_CHECK(!e.Next(g));
	e.Close(0, game);
	KT1_CHECK_EQ(e.Store(0).m, 98.0f);           // 100 + 3 - 5
	KT1_CHECK_EQ(e.RequestedDrawn(0).m, 15.0f);  // counted when granted, as mch_alliance counts
	e.Open(3, game);
	KT1_CHECK(e.Next(g));
	KT1_CHECK_EQ(g.tag, uint32_t(103));
}

KT1_RATE_CASE("ECOS-STEP-FIELD", "a radar whose store runs empty goes off, and a unit lost mid-settle is not charged") {
	const int sps = testCase.StepsPerSecond();
	EconomyStep e;
	e.Init(100, 2, At(sps));
	Game game;
	game.team[3] = 0;
	game.team[4] = 0;
	game.stored[0] = {0, 4};
	e.Units().Finished(3, Radar());
	Settle(e, game, 0);
	KT1_CHECK_EQ(e.FieldWrites().size(), size_t(1));
	KT1_CHECK_EQ(e.FieldWrites()[0].range, 0.0f);   // REQ ECO-003 v9 R5: the store ran empty this settle: off
	KT1_CHECK(Near(game.stored[0].e, 0));
	KT1_CHECK(e.Depleted(0));
	Settle(e, game, sps / 10);                   // nothing left
	KT1_CHECK(!e.Units().UpkeepOn(3));
	KT1_CHECK(e.FieldWrites().empty() || e.FieldWrites()[0].range == 0.0f);
	KT1_CHECK(e.PowerFraction(0) < 1);
	game.stored[0] = {0, 100};
	e.Units().Finished(4, Radar());
	e.Request({0, {0, 1}, NO_UNIT, 1, 1});
	e.Open(2 * (sps / 10), game);
	Grant g;
	KT1_CHECK(e.Next(g));
	e.Destroyed(4);                              // dies inside a grant
	e.Done(true);
	e.Close(2 * (sps / 10), game);
	KT1_CHECK(Near(e.Store(0).e, 100 - 1 - 8));   // at full supply the army's standing sum is drawn whole, as the Lua
}

KT1_RATE_CASE("ECOS-FIELD-POWER", "radar keeps full range through a short grant, but a manual pause or suspended work cuts range at once") {
	const int sps = testCase.StepsPerSecond();
	const int tick = sps / 10;
	EconomyStep e;
	e.Init(10, 1, At(sps));
	Game game;
	game.team[3] = 0;
	game.stored[0] = {};
	e.Units().Finished(3, Radar());
	Settle(e, game, 0);
	KT1_CHECK(!e.Units().UpkeepOn(3));
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);   // REQ ECO-003 v9 R5: an empty store switches maintained intel off
	game.off.insert(3);
	Settle(e, game, tick);
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);
	game.off.clear();
	game.stored[0].e = 200;                // above the return level (10 % of 1000)
	e.Units().SetWorkSuspended(3, true);
	Settle(e, game, tick * 2);
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);
	e.Units().SetWorkSuspended(3, false);
	Settle(e, game, tick * 3);
	KT1_CHECK_EQ(e.FieldScale(3), 1.0f);   // full radius, never a fraction
}

KT1_RATE_CASE("ECOS-FIELD-DEPLETED", "maintained intel goes off when the store is empty and back on only at the return level") {
	const int sps = testCase.StepsPerSecond();
	const int tick = sps / 10;
	EconomyStep e;
	e.Init(10, 1, At(sps));
	Game game;
	game.team[3] = 0;
	e.Units().Finished(3, Radar());            // draws 4 energy a settle
	game.stored[0] = {0, 300};
	Settle(e, game, 0);
	KT1_CHECK(!e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 1.0f);
	game.stored[0].e = 0;                      // REQ ECO-003 v9 R5: the original's EnergyDepleted (ratio <= 0)
	Settle(e, game, tick);
	KT1_CHECK(e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);
	game.stored[0].e = 50;                     // 5 % of 1000: below the return level, stays off
	Settle(e, game, tick * 2);
	KT1_CHECK(e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);
	game.stored[0].e = 150;                    // 10 % of 1000 reached: back on at full radius
	Settle(e, game, tick * 3);
	KT1_CHECK(!e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 1.0f);
	game.stored[0].e = 30;                     // above zero but under the return level: stays on (hysteresis)
	Settle(e, game, tick * 4);
	KT1_CHECK(!e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 1.0f);
	game.storage[0].e = 200000;                // DS-000009: a store of 100000 or more comes back at the fixed amount (10000), not at 10 %
	game.stored[0].e = 0;
	Settle(e, game, tick * 5);
	KT1_CHECK(e.Depleted(0));
	// The return rule reads the store after the radar's 4 is paid, as FAF's stats trigger reads Economy_Stored_Energy
	game.stored[0].e = 9999 + 4;               // 9999 after the drain: under the fixed amount, stays off
	Settle(e, game, tick * 6);
	KT1_CHECK(e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 0.0f);
	game.stored[0].e = 10000 + 4;              // 10000 after the drain: back on
	Settle(e, game, tick * 7);
	KT1_CHECK(!e.Depleted(0));
	KT1_CHECK_EQ(e.FieldScale(3), 1.0f);
}

KT1_RATE_CASE("ECOS-CONTINUOUS-UPKEEP", "a shield keeps requesting power during recovery and stops only when switched off") {
	const int sps = testCase.StepsPerSecond();
	const int tick = sps / 10;
	EconomyStep e;
	e.Init(10, 1, At(sps));
	Game game;
	game.team[7] = 0;
	DefEconomy shield;
	shield.upkeep.e = 100;   // PARITY: T2-SHIELD-X
	shield.restartDelay = 0;   // REQ CMB-009 R2b
	e.Units().Finished(7, shield);
	game.stored[0].e = 0;
	Settle(e, game, 0);
	KT1_CHECK_EQ(e.ArmyOf(0).request.e, 10.0f);
	KT1_CHECK(!e.Units().UpkeepOn(7));
	game.stored[0].e = 100;
	for (int i = 1; i <= 3; ++i) {
		Settle(e, game, tick * i);
		KT1_CHECK(e.Units().UpkeepOn(7));
		KT1_CHECK_EQ(e.ArmyOf(0).drawn.e, 10.0f);
	}
	game.off.insert(7);
	Settle(e, game, 4 * tick);
	KT1_CHECK_EQ(e.ArmyOf(0).request.e, 0.0f);
	KT1_CHECK_EQ(game.stored[0].e, 70.0f);
}

KT1_CASE("ECOS-STEP-SWITCH", "a unit switched off pays nothing and produces nothing") {
	EconomyStep e;
	e.Init(100, 2, At(30));
	Game game;
	game.team[5] = 0;
	DefEconomy mex = Generator();
	mex.upkeep = {0, 10};
	e.Units().Finished(5, mex);
	game.off.insert(5);
	Settle(e, game, 0);
	KT1_CHECK_EQ(e.ArmyOf(0).active, false);
	KT1_CHECK(!e.Units().UpkeepOn(5));
	game.off.clear();
	Settle(e, game, 3);
	KT1_CHECK(e.Units().UpkeepOn(5));
	KT1_CHECK(Near(game.stored[0].e, 100 - 1));   // income is booked on the switch of the settle before
	Settle(e, game, 6);
	KT1_CHECK(Near(game.stored[0].e, 100 - 1 + 2 - 1));
}

KT1_CASE("ECOS-HANDLE", "request handles count up from 1 and repeat before a float would lose one") {
	KT1_CHECK_EQ(NextHandle(0), uint32_t(1));
	KT1_CHECK_EQ(NextHandle(1), uint32_t(2));
	KT1_CHECK_EQ(NextHandle(HANDLES - 1), HANDLES);
	KT1_CHECK_EQ(NextHandle(HANDLES), uint32_t(1));
	KT1_CHECK_EQ(static_cast<uint32_t>(static_cast<float>(HANDLES)), HANDLES);
	KT1_CHECK_EQ(static_cast<uint32_t>(static_cast<float>(HANDLES - 1)), HANDLES - 1);
}

KT1_CASE("ECOS-CONVERTER", "a converter goes off when energy runs low and comes back with a full store") {
	EconomyStep e;
	e.Init(100, 2, At(30));
	Game game;
	game.team[7] = 0;
	DefEconomy d;
	d.production = {1, 0};
	d.upkeep = {0, 40};
	d.converter = true;
	e.Units().Finished(7, d);
	Settle(e, game, 0);                       // 100 of 1000: off
	KT1_CHECK(e.Units().At(7).idled);
	KT1_CHECK(!e.Units().UpkeepOn(7));
	game.stored[0].e = 990;
	Settle(e, game, 3);
	KT1_CHECK(!e.Units().At(7).idled);
	KT1_CHECK(e.Units().UpkeepOn(7));
}

KT1_CASE("ECOS-CONVERTER-COMPUTER", "EC6b: a computer's converters are never switched off; short of energy they make less") {
	// PARITY: lua.nx2 lua/aibrain.lua:79-92 starts the manager for a human army only; faf-re unit/core/Unit.cpp:12746-12753 scales the output
	EconomyStep e;
	e.Init(100, 2, At(30));
	Game game;
	game.team[7] = 0;
	game.computers.insert(0);
	DefEconomy d;
	d.production = {1, 0};     // units.nx2 UEB1104_unit.bp:74
	d.upkeep = {0, 100};       // UEB1104_unit.bp:73
	d.converter = true;
	e.Units().Finished(7, d);
	game.stored[0].e = 500;                   // half full, under the human's 0.8
	Settle(e, game, 0);
	KT1_CHECK(!e.Units().At(7).idled && e.Units().UpkeepOn(7));
	KT1_CHECK_EQ(game.stored[0].e, 490.0f);
	game.stored[0].e = 5;                     // half of a settle's draw
	Settle(e, game, 3);
	KT1_CHECK(!e.Units().At(7).idled);
	const float mass = game.stored[0].m;
	Settle(e, game, 6);
	KT1_CHECK(Near(game.stored[0].m - mass, 0.05f));
	game.computers.clear();                   // the opposite case: the same army under a human player
	game.stored[0].e = 500;
	Settle(e, game, 9);
	KT1_CHECK(e.Units().At(7).idled);
}

KT1_CASE("ECOS-CONVERTER-THRESHOLDS", "converters go off under 0.8 of the store and 105000, on again at 0.9 or above 108000") {
	EconomyStep e;
	e.Init(100, 2, At(30));
	Game game;
	game.team[7] = 0;
	DefEconomy d;
	d.production = {1, 0};
	d.upkeep = {0, 40};
	d.converter = true;
	e.Units().Finished(7, d);
	uint32_t frame = 0;
	const auto idledAt = [&](float storage, float stored) {
		game.storage[0].e = storage;
		game.stored[0].e = stored;
		Settle(e, game, frame);
		frame += 3;
		return e.Units().At(7).idled;
	};
	// PARITY: lua.nx2 FabricatorBehaviorParams.lua:2-6
	KT1_CHECK(!idledAt(10000, 8100));
	KT1_CHECK(idledAt(10000, 7900));
	KT1_CHECK(idledAt(10000, 8900));
	KT1_CHECK(!idledAt(10000, 9000));
	KT1_CHECK(idledAt(200000, 104000));
	KT1_CHECK(idledAt(200000, 107000));
	KT1_CHECK(!idledAt(200000, 108500));
	KT1_CHECK(!idledAt(200000, 106000));
}

KT1_RATE_CASE("ECOS-CONVERTER-CAPACITY", "a large fabricator shuts down after storage loss and respects a manual pause on recovery") {
	const int sps = testCase.StepsPerSecond();
	const int tick = sps / 10;
	EconomyStep e;
	e.Init(10, 1, At(sps));
	Game game;
	game.team[7] = 0;
	DefEconomy fab;
	fab.converter = true;
	fab.production.m = 16;   // PARITY: T3-MFAB-A
	fab.upkeep.e = 1500;
	e.Units().Finished(7, fab);
	game.stored[0].e = 1000;
	Settle(e, game, 0);
	KT1_CHECK_EQ(game.stored[0].e, 850.0f);
	game.storage[0].e = 100;   // less than a single draw
	game.stored[0].e = 20;
	const float mass = game.stored[0].m;
	Settle(e, game, tick);
	KT1_CHECK(e.Units().At(7).idled);
	KT1_CHECK_EQ(game.stored[0].e, 20.0f);
	KT1_CHECK_EQ(game.stored[0].m, mass);
	game.stored[0].e = 100;
	Settle(e, game, tick * 2);
	KT1_CHECK(e.Units().At(7).idled);
	game.storage[0].e = game.stored[0].e = 1000;
	game.off.insert(7);
	Settle(e, game, tick * 3);
	KT1_CHECK_EQ(game.stored[0].m, mass);
	KT1_CHECK_EQ(game.stored[0].e, 1000.0f);
	game.off.clear();
	Settle(e, game, tick * 4);
	KT1_CHECK(e.Units().UpkeepOn(7));
	KT1_CHECK_EQ(game.stored[0].e, 850.0f);
	Settle(e, game, tick * 5);
	KT1_CHECK(Near(game.stored[0].m - mass, 1.6f));
}

KT1_RATE_CASE("ECOS-DRY-REMAINDER", "a field on a fifth of its power goes off when the store runs dry: no rounding remainder keeps it on") {
	DryField(testCase, 20);
}

KT1_RATE_CASE("ECOS-DRY-EVEN", "control: the same field on a quarter of its power goes off when the store runs dry") {
	DryField(testCase, 25);
}

KT1_RATE_CASE("ECOS-DRY-HALF", "ECO-003-L: a store emptied once, then half the power: off at one and at two seconds") {
	const int sps = testCase.StepsPerSecond(), tick = sps / 10;
	EconomyStep e;
	e.Init(10, 1, At(sps));
	Game game;
	game.team[3] = game.team[4] = 0;
	e.Units().Finished(3, Radar());
	e.Units().Finished(4, Generator());
	game.stored[0] = {0, 900};
	int now = 0;
	for (; now < 20; ++now) Settle(e, game, now * tick);
	KT1_CHECK_EQ(e.FieldScale(3), 1.0f);
	game.stored[0].e = 0;
	for (int n = 1; n <= 20; ++n, ++now) {
		Settle(e, game, now * tick);
		if (n % 10 == 0) KT1_CHECK(e.Depleted(0) && e.FieldScale(3) == 0.0f);
	}
}

KT1_CASE("ECOS-DRY-SURPLUS", "control: a remainder of real income is kept and the field stays on") {
	EconomyStep e;
	e.Init(10, 1, At(10));
	Game game;
	game.team[3] = game.team[4] = 0;
	DefEconomy field = Radar(), generator;
	field.upkeep = {0, 100};
	generator.production = {0, 100.005f};
	e.Units().Finished(3, field);
	e.Units().Finished(4, generator);
	game.stored[0] = {0, 0};
	for (int n = 0; n < 50; ++n) Settle(e, game, n);
	KT1_CHECK(game.stored[0].e > 0 && !e.Depleted(0) && e.FieldScale(3) == 1.0f);
}

KT1_CASE("ECOS-DEPLETED-INTEL-OFF", "DS-000008: energy-run intel is off while the store is depleted, even with a positive share from income") {
	KT1_CHECK(EnergyIntelOff(false, true, true));     // store 0, income keeps the share: off (FAF EnergyDepleted)
	KT1_CHECK(EnergyIntelOff(true, true, false));     // no share: off, as before
	KT1_CHECK(!EnergyIntelOff(false, true, false));   // powered, store above the return level: on
	KT1_CHECK(!EnergyIntelOff(false, false, true));   // no energy upkeep (maintenance-free): not touched
	{   // DS-000251: free radar/sonar keep full range when the unit's paid fields go off
		DefEconomy d; d.radar = 44;
		KT1_CHECK(d.Field());
		d.freeSensors = true;
		KT1_CHECK(!d.Field());
		KT1_CHECK(FreeSensorScale(true, 0.0f) == 1.0f && FreeSensorScale(false, 0.0f) == 0.0f && FreeSensorScale(false, 1.0f) == 1.0f);
	}
}

KT1_CASE("ECOS-CARRIED-SHIELD-UPKEEP", "a carried bubble shield stops paying; a personal shield and other upkeep keep paying") {
	KT1_CHECK(CarriedShieldUpkeepStops(true, true, 80));      // bubble on a transport
	KT1_CHECK(!CarriedShieldUpkeepStops(false, true, 80));    // on the ground
	KT1_CHECK(!CarriedShieldUpkeepStops(true, false, 10));    // personal shield stays on
	KT1_CHECK(!CarriedShieldUpkeepStops(true, true, 0));      // the ledger's upkeep is not the shield's (installed by upgrade)
}

KT1_CASE("ECOS-ENERGY-RETURN-PARITY", "DS-000009: intel fields come back at FAF's level, 10 % of the store, at most 10000 (store of 100000 or more)") {
	const KT1::Core::Economy::EnergyReturn r;
	KT1_CHECK(!r.Reached(2009, 20100) && r.Reached(2010, 20100));        // two storages: 10 %, not 1000
	KT1_CHECK(!r.Reached(9999, 100100) && r.Reached(10000, 100100));     // large store: 10000, not 1000
	KT1_CHECK(!r.Reached(9, 100) && r.Reached(10, 100));                 // no storage: 10 %
}

KT1_RATE_CASE("ECOS-REQUESTED-RATE", "DS-000215: the requested rate is what consumers and upkeep ask per second, whatever they are granted") {
	const auto speed = At(testCase.StepsPerSecond());
	EconomyStep e;
	e.Init(100, 2, speed);
	Game game;
	game.team[7] = game.team[8] = 0;
	game.stored[0] = {0, 0};                                   // nothing stored: requests are rationed
	e.Units().Finished(7, Generator());
	e.Units().AddUpkeep(7, {0, 5});
	const Amounts ask = {2 / speed.settlesPerSecond, 40 / speed.settlesPerSecond};
	const int settles = static_cast<int>(speed.settlesPerSecond) * 10;
	for (int i = 0; i < settles; ++i) {
		e.Request({0, ask, 8});
		Settle(e, game, i * speed.stepsPerSettle);
	}
	KT1_CHECK(std::abs(e.SpendOf(0).requested.m - 2) < 0.01f);
	KT1_CHECK(std::abs(e.SpendOf(0).requested.e - 45) < 0.1f);
	KT1_CHECK(e.SpendOf(0).granted.e < 25);
}

KT1_CASE("ECOS-UPGRADING-EXTRACTOR", "an upgrading extractor's output takes the lower share and the energy factor; out of mass the mass factor goes") {
	const Amounts full = {100, 100}, empty = {0, 0}, per = {10, 20}, in = {5, 10}, asked = {10, 20};
	KT1_CHECK_EQ(UpgradingFeed(false, 1, 1, 1, full, per, in, asked), 1.0f);
	KT1_CHECK_EQ(UpgradingFeed(false, 1, 0.5f, 1, full, per, in, asked), 0.5f);   // mass short, store not yet empty
	KT1_CHECK_EQ(UpgradingFeed(false, 1, 0.5f, 1, {0, 100}, per, in, asked), 1.0f);   // out of mass: divided out
	KT1_CHECK_EQ(UpgradingFeed(false, 0.5f, 1, 0.5f, empty, per, in, asked), 1.0f);   // no mass held: the mass factor goes, energy's stays in low
	KT1_CHECK_EQ(UpgradingFeed(false, 0.5f, 1, 0.5f, {100, 0}, per, in, asked), 0.25f);   // energy: script's factor and the engine's
	KT1_CHECK_EQ(UpgradingFeed(true, 0.5f, 0, 1, {0, 0}, per, in, asked), 0.25f);    // paused: no mass asked
}

KT1_CASE("ECOS-BUILD-UPKEEP-ONE", "a unit that builds has its upkeep drawn at the lower share and still counts as fed; another's draws at its own") {
	Settlement s;
	s.Init(1, 4, 4);
	std::vector<Request> asks = {{0, {10, 10}, 7}};
	const auto Settle = [&](bool join) {
		s.Begin();
		s.SetStore(0, {0, 0}, {100, 100});
		s.AddStanding(7, 0, {0, 10});
		s.AddStanding(9, 0, {0, 10});
		s.AddIncome(0, MASS, 5);
		s.AddIncome(0, ENERGY, 100);
		s.AddRequests(asks);
		if (join) s.Join(0, 7);
		s.Share();
		s.Draw(0);
		s.DrawStanding();
	};
	const auto Drawn = [&](size_t i) {
		const float before = s.ArmyOf(0).drawn.e;
		KT1_CHECK_EQ(s.ShareOfStanding(i), 1.0f);
		return s.ArmyOf(0).drawn.e - before;
	};
	Settle(false);
	KT1_CHECK_EQ(Drawn(0), 10.0f);
	Settle(true);
	KT1_CHECK_EQ(Drawn(0), 5.0f);
	KT1_CHECK_EQ(Drawn(1), 10.0f);
}

KT1_RATE_CASE("ECOS-DRY-RETURN", "short grants shut a field off until the post-draw return level") {
	const auto speed = At(testCase.StepsPerSecond());
	EconomyStep e;
	e.Init(10, 1, speed);
	Game game;
	game.team[3] = game.team[4] = 0;
	e.Units().Finished(3, Radar());
	e.Units().Finished(4, Generator());
	game.stored[0].e = 0;
	Settle(e, game, 0);
	KT1_CHECK_EQ(e.ArmyOf(0).drawn.e, 2.0f);
	KT1_CHECK_EQ(game.stored[0].e, 0.0f);
	KT1_CHECK(e.Depleted(0) && e.FieldScale(3) == 0);
	game.stored[0].e = 101;
	Settle(e, game, speed.stepsPerSettle);
	KT1_CHECK(game.stored[0].e == 99 && e.Depleted(0) && e.FieldScale(3) == 0);
	game.stored[0].e = 102;
	Settle(e, game, 2 * speed.stepsPerSettle);
	KT1_CHECK(game.stored[0].e == 100 && !e.Depleted(0) && e.FieldScale(3) == 1);
	game.stored[0].e = 2.0005f;
	Settle(e, game, 3 * speed.stepsPerSettle);
	KT1_CHECK(game.stored[0].e > 0 && game.stored[0].e < 0.001f && !e.Depleted(0));
}
