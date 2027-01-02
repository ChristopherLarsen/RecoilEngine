/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core cases (LUA-FREE H06 part 2): a step saved between settles and loaded into a fresh one settles on bit
// for bit as the unbroken step does; another unit limit or team count, and a cut chunk, are refused.

#include <map>
#include <set>

#include "Game/KT1/Core/Economy/EconomySave.h"
#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Economy;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

struct Game: World {
	std::map<UnitId, int> team;
	std::set<UnitId> off;
	Amounts stored[2] = {{100, 100}, {0, 0}};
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

StepValues Values() {
	StepValues v;
	v.stepsPerSecond = 30;
	v.stepsPerSettle = 3;
	v.settlesPerSecond = 10;
	return v;
}

void Settle(EconomyStep& e, Game& game, Step now) {
	e.Open(now, game);
	Grant g;
	while (e.Next(g)) e.Done(true);
	e.Close(now, game);
	for (int t = 0; t < e.Teams(); ++t)
		if (e.ArmyOf(t).active) game.stored[t] = e.Store(t);
}

// a generator, a radar with upkeep and a builder's request, settled a while
void Busy(EconomyStep& e, Game& game) {
	e.Init(100, 2, Values());
	game.team[7] = 0;
	game.team[9] = 0;
	DefEconomy gen;
	gen.production = {1, 20};
	e.Units().Finished(7, gen);
	DefEconomy radar;
	radar.upkeep = {0, 40};
	radar.radar = 1000;
	e.Units().Finished(9, radar);
	for (Step s = 0; s < 60; s += 3) {
		Request q;
		q.team = 0;
		q.amount = {2, 15};
		q.unit = 7;
		q.consumer = 1;
		q.tag = static_cast<uint32_t>(s);
		e.Request(q);
		Settle(e, game, s);
	}
	// between settles, as a real save: a builder's request pending and a reclaim gain booked
	Request q;
	q.team = 0;
	q.amount = {3, 7};
	q.unit = 7;
	q.consumer = 1;
	q.tag = 99;
	e.Request(q);
	e.Gain(0, MASS, 4);
}

std::string Saved(const EconomyStep& e) {
	Writer w;
	SaveAccess::Save(e, w);
	return w.Bytes();
}

} // namespace

KT1_CASE("ECOS-SAVE-ROUNDTRIP", "a loaded step writes the same bytes and settles on exactly as the unbroken one") {
	EconomyStep a;
	Game ga;
	Busy(a, ga);
	const std::string bytes = Saved(a);

	EconomyStep b;
	b.Init(100, 2, StepValues{});
	Reader r(bytes);
	KT1_CHECK(SaveAccess::Load(b, r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(Saved(b) == bytes);

	Game gb = ga;
	for (Step s = 60; s < 120; s += 3) { Settle(a, ga, s); Settle(b, gb, s); }
	KT1_CHECK(ga.stored[0].m == gb.stored[0].m && ga.stored[0].e == gb.stored[0].e);
	KT1_CHECK(a.PowerFraction(0) == b.PowerFraction(0));
	KT1_CHECK(a.FieldScale(9) == b.FieldScale(9));
	KT1_CHECK(Saved(a) == Saved(b));
}

KT1_CASE("ECOS-SAVE-FREE-SENSORS", "DS-000251: sensors that need no upkeep still need none after a load, and the two matches settle alike") {
	EconomyStep a, b;
	Game ga;
	a.Init(8, 2, Values());
	ga.team[1] = 0;
	ga.stored[0] = {100, 0};   // no energy: the upkeep gets nothing
	DefEconomy unit;
	unit.upkeep = {0, 40};
	unit.radar = 1000;
	unit.freeSensors = true;
	a.Units().Finished(1, unit);
	for (Step s = 3; s < 30; s += 3) Settle(a, ga, s);
	const auto bytes = Saved(a);
	Reader r(bytes);
	b.Init(8, 2, Values());
	KT1_CHECK(SaveAccess::Load(b, r) && r.AtEnd());
	KT1_CHECK(b.Units().At(1).def.freeSensors && !b.Units().At(1).def.Field());
	Game gb = ga;
	for (Step s = 30; s < 120; s += 3) {
		if (s == 60) ga.stored[0].e = gb.stored[0].e = 500;   // power returns: only a field skips the unit's own wait
		Settle(a, ga, s);
		Settle(b, gb, s);
		KT1_CHECK(a.FieldWrites().size() == b.FieldWrites().size());
	}
	KT1_CHECK(Saved(a) == Saved(b));
}

KT1_CASE("ECOS-NATURAL", "09-012/013: losing upkeep never takes down a command unit's own production") {
	EconomyStep a, b;
	a.Init(8, 2, Values());
	DefEconomy unit;
	unit.engineMake = {1, 20};
	unit.natural = true;
	a.Units().Finished(1, unit);
	unit.natural = false;
	unit.converter = true;
	a.Units().Finished(2, unit);
	for (const auto id : {1, 2}) {
		a.Units().AddUpkeep(id, {0, 40});
		auto& upkeep = a.Units().At(id).upkeep;
		upkeep.on = true;
		upkeep.hasShare = true;
		upkeep.share = 0.25f;
	}
	const auto bytes = Saved(a);
	Reader r(bytes);
	b.Init(8, 2, Values());
	KT1_CHECK(SaveAccess::Load(b, r) && r.AtEnd());
	auto& units = b.Units();
	KT1_CHECK(units.At(1).def.natural && !units.At(1).def.converter);
	KT1_CHECK(!units.At(2).def.natural && units.At(2).def.converter);
	KT1_CHECK(units.Booked(1).e == 20 && units.Booked(2).e == 5);
	for (const auto id : {1, 2}) units.At(id).upkeep.on = false;
	KT1_CHECK(units.Produces(1) && !units.Produces(2));
	units.SetProductionOff(1, true);
	KT1_CHECK(units.Booked(1).e == 0);
}

KT1_CASE("ECOS-V2-PRODUCER", "version 2 producers regain their definition flags and settle through a blackout") {
	EconomyStep old, loaded;
	old.Init(8, 2, Values());
	DefEconomy def;
	def.engineMake = {1, 20};
	old.Units().Finished(1, def);
	def.converter = true;
	old.Units().Finished(2, def);
	for (const auto id : {1, 2}) {
		old.Units().AddUpkeep(id, {0, 40});
		old.Units().At(id).upkeep.on = false;
	}
	// A clear natural bit gives exactly the two original v2 converter encodings.
	loaded.Init(8, 2, Values());
	const auto why = KT1::Core::Registry::RestoreChunk({{"Economy", 2, Saved(old)}}, "Economy", MIN_SAVE_VERSION, SAVE_VERSION,
		[&](Reader& r, uint32_t version) {
			if (!SaveAccess::Load(loaded, r)) return false;
			SaveAccess::RestoreProducerFlags(loaded, version, [](UnitId id) { return id == 1; });
			return true;
		});
	KT1_CHECK(why.empty());
	SaveAccess::RestoreProducerFlags(loaded, SAVE_VERSION, [](UnitId) { return false; });
	KT1_CHECK(loaded.Units().Produces(1) && !loaded.Units().Produces(2) && loaded.Units().At(2).def.converter);
	Game game;
	game.team = {{1, 0}, {2, 0}};
	game.stored[0] = {};
	Settle(loaded, game, 3);
	KT1_CHECK(loaded.Units().BookedSettles(1) == 1 && loaded.Units().BookedSettles(2) == 0);
	KT1_CHECK(game.stored[0].m > 0.09f && game.stored[0].m < 0.11f);
}

KT1_CASE("ECOS-SAVE-REFUSE", "a step with another unit limit or team count, or a cut chunk, is refused") {
	EconomyStep a;
	Game ga;
	Busy(a, ga);
	const std::string bytes = Saved(a);
	EconomyStep fewer;
	fewer.Init(50, 2, StepValues{});
	Reader r1(bytes);
	KT1_CHECK(!SaveAccess::Load(fewer, r1));
	EconomyStep teams;
	teams.Init(100, 3, StepValues{});
	Reader r2(bytes);
	KT1_CHECK(!SaveAccess::Load(teams, r2));
	EconomyStep cut;
	cut.Init(100, 2, StepValues{});
	const std::string half = bytes.substr(0, bytes.size() / 2);
	Reader r3(half);
	KT1_CHECK(!SaveAccess::Load(cut, r3) || !r3.Ok());
}
