/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: adjacency bonuses. Footprints and fractions are the tests' own.

#include "Game/KT1/Core/EconomyRules/Adjacency.h"
#include "Game/KT1/Test/KT1Test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::EconomyRules::Adjacency;

enum Def { PLANT, STORE, MAKER, PLAIN, NO_ENERGY, STORE_TWIN };

// every footprint 2 by 2 map units
std::vector<DefInput> Defs() {
	std::vector<DefInput> d(6);
	for (DefInput& in : d) in.width = in.depth = 2;
	d[PLANT].code = "plant";                       // makes energy, takes upkeep off its neighbours
	d[PLANT].productionEnergy = 10;
	d[PLANT].gives.upkeep = 0.25f;
	d[STORE].code = "store";                       // raises energy and mass production
	d[STORE].gives.energy = 0.125f;
	d[STORE].gives.mass = 0.5f;
	d[MAKER].code = "maker";                       // makes mass and pays upkeep
	d[MAKER].productionMass = 2;
	d[MAKER].upkeepEnergy = 5;
	d[PLAIN].code = "plain";
	d[NO_ENERGY].code = "deaf";
	d[NO_ENERGY].productionEnergy = 10;
	d[NO_ENERGY].productionMass = 10;
	d[NO_ENERGY].getsEnergy = false;
	d[STORE_TWIN].code = "store";                  // shares the code and gives nothing: its structures give too
	d[STORE_TWIN].upkeepEnergy = 1;
	return d;
}

struct Log {
	std::vector<std::string> rows;
	auto Set() {
		return [this](int unit, const Factors& f) {
			char text[64];
			std::snprintf(text, sizeof(text), "%d %g %g %g", unit, static_cast<double>(f.energy),   // KT1 lint: allow double printf
				static_cast<double>(f.mass), static_cast<double>(f.upkeep));                       // KT1 lint: allow double printf
			rows.push_back(text);
		};
	}
	std::vector<std::string> Take() {
		std::vector<std::string> out;
		out.swap(rows);
		return out;
	}
};

Structure At(float x, float z) {
	Structure s;
	s.x = x;
	s.z = z;
	s.hx = s.hz = 1;
	return s;
}

} // namespace

KT1_CASE("ECOR-ADJ-TOUCH", "a full edge must fit and a whole cell of clearance breaks contact") {
	KT1_CHECK(Touching(At(0, 0), At(2, 0), 0));
	KT1_CHECK(Touching(At(0, 0), At(0, -2), 0));
	KT1_CHECK(!Touching(At(0, 0), At(3, 0), 1));
	KT1_CHECK(Touching(At(0, 0), At(2.5f, 0), 1));
	KT1_CHECK(!Touching(At(0, 0), At(3.001f, 0), 1));
	KT1_CHECK(!Touching(At(0, 0), At(2, 1.999f), 0));
	auto wide = At(0, 0);
	wide.hz = 2;
	KT1_CHECK(Touching(wide, At(2, 1), 0));
	KT1_CHECK(Touching(At(2, 1), wide, 0));
	KT1_CHECK(!Touching(wide, At(2, 1.5f), 0));
	KT1_CHECK(!Touching(At(0, 0), At(2, 2), 0));          // a corner
	KT1_CHECK(!Touching(At(0, 0), At(3, 3), 1));          // diagonally across the gap
	KT1_CHECK(!Touching(At(0, 0), At(1, 0), 0));          // overlapping footprints
	KT1_CHECK(!Touching(At(0, 0), At(0, 3.001f), 1));
}

KT1_CASE("ECOR-ADJ-BONUS", "bonuses add per neighbour of the same army and end when it goes") {
	Adjacency a;
	a.Reset(Defs());
	Log log;
	KT1_CHECK(a.Any());
	a.Add(10, PLANT, 0, 80, 80, 1, log.Set());            // elmos: map units 10, 10
	KT1_CHECK(log.Take() == std::vector<std::string>{"10 1 1 1"});
	a.Add(11, STORE, 0, 96, 80, 1, log.Set());            // touching east
	KT1_CHECK(log.Take() == (std::vector<std::string>{"10 1.125 1 1", "11 1 1 1"}));
	a.Add(9, STORE, 0, 64, 80, 1, log.Set());             // a second one west: they add, in ascending unit id
	KT1_CHECK(log.Take() == (std::vector<std::string>{"9 1 1 1", "10 1.25 1 1", "11 1 1 1"}));
	a.Add(12, STORE, 1, 80, 96, 1, log.Set());            // another army: gives nothing
	KT1_CHECK(log.Take() == (std::vector<std::string>{"9 1 1 1", "10 1.25 1 1", "11 1 1 1", "12 1 1 1"}));
	a.Remove(9, 1, log.Set());
	KT1_CHECK(log.Take() == (std::vector<std::string>{"9 1 1 1", "10 1.125 1 1", "11 1 1 1", "12 1 1 1"}));
	a.Remove(9, 1, log.Set());
	KT1_CHECK(log.Take().empty());
}

KT1_CASE("ECOR-ADJ-KINDS", "mass producers, upkeep takers, units that take none and defs that are not relevant") {
	Adjacency a;
	a.Reset(Defs());
	Log log;
	a.Add(1, MAKER, 0, 80, 80, 0, log.Set());
	a.Add(2, STORE, 0, 96, 80, 0, log.Set());
	log.Take();
	a.Add(3, PLANT, 0, 64, 80, 0, log.Set());
	// the maker: mass 1.5 from the store, upkeep 0.75 from the plant; no energy, it makes none
	KT1_CHECK(log.Take().front() == "1 1 1.5 0.75");
	a.Add(4, NO_ENERGY, 0, 80, 96, 0, log.Set());
	log.Take();
	a.Add(5, STORE, 0, 96, 96, 0, log.Set());
	const std::vector<std::string> rows = log.Take();
	KT1_CHECK(std::find(rows.begin(), rows.end(), "4 1 1.5 1") != rows.end());
	a.Add(6, PLAIN, 0, 80, 64, 0, log.Set());             // not relevant: no structure
	KT1_CHECK(log.Take().empty() && a.All().count(6) == 0);
}

KT1_CASE("ECOR-ADJ-FLOOR", "the upkeep factor never goes below 0, and a shared code gives what its giver gives") {
	std::vector<DefInput> d = Defs();
	d[PLANT].gives.upkeep = 0.75f;
	Adjacency a;
	a.Reset(d);
	Log log;
	a.Add(1, MAKER, 0, 80, 80, 0, log.Set());
	a.Add(2, PLANT, 0, 64, 80, 0, log.Set());
	log.Take();
	a.Add(3, PLANT, 0, 96, 80, 0, log.Set());             // two of 0.75 off: the maker's upkeep factor stops at 0
	KT1_CHECK(log.Take() == (std::vector<std::string>{"1 1 1 0", "2 1 1 1", "3 1 1 1"}));
	KT1_CHECK(a.Bonus(a.All().at(1), 0).upkeep == 0);
	a.Add(4, STORE_TWIN, 0, 80, 96, 0, log.Set());
	KT1_CHECK(a.Bonus(a.All().at(1), 0).mass == 1.5f);
}

KT1_CASE("ECOR-ADJ-UPGRADE", "an upgrade removes the old structure and adds the new one in the same place: the contact forms again") {
	Adjacency a;
	a.Reset(Defs());
	Log log;
	a.Add(10, PLANT, 0, 80, 80, 1, log.Set());
	a.Add(11, STORE, 0, 96, 80, 1, log.Set());            // touching east
	log.Take();
	a.Remove(11, 1, log.Set());                           // the old one is destroyed
	KT1_CHECK(log.Take() == (std::vector<std::string>{"11 1 1 1", "10 1 1 1"}));   // the one that goes is written first, then its neighbours
	a.Add(12, STORE_TWIN, 0, 96, 80, 1, log.Set());       // the new one takes its place under a new id
	KT1_CHECK(log.Take() == (std::vector<std::string>{"10 1.125 1 1", "12 1 1 0.75"}));   // it pays upkeep, so the plant takes a quarter off
	KT1_CHECK(a.All().size() == 2);
}

KT1_CASE("ECOR-ADJ-REACH", "only structures near the one that changed are written; no giver: nothing at all") {
	Adjacency a;
	a.Reset(Defs());
	Log log;
	a.Add(1, PLANT, 0, 80, 80, 1, log.Set());
	a.Add(2, PLANT, 0, 80 + 19 * 8, 80, 1, log.Set());    // 19 map units: reach 1 + 16 plus both half extents is 19
	KT1_CHECK(log.Take().size() == 3);
	a.Add(3, PLANT, 0, 80, 80 + 20 * 8, 1, log.Set());    // 20: too far
	KT1_CHECK(log.Take() == std::vector<std::string>{"3 1 1 1"});
	std::vector<DefInput> none(2);
	none[0].productionEnergy = 5;
	a.Reset(none);
	a.Add(1, 0, 0, 80, 80, 1, log.Set());
	KT1_CHECK(!a.Any() && log.Take().empty() && a.All().empty());
}

KT1_CASE("ECOR-ADJ-FACING", "turning a non-square structure changes which sides can receive the bonus") {
	auto defs = Defs();
	defs[MAKER].depth = 4;
	Adjacency a;
	a.Reset(defs);
	Log log;
	a.Add(1, STORE, 0, 0, 0, 0, log.Set());
	a.Add(2, MAKER, 0, 24, 0, 0, log.Set());
	KT1_CHECK_EQ(a.Bonus(a.All().at(2), 0).mass, 1.0f);
	a.Remove(2, 0, log.Set());
	a.Add(2, MAKER, 0, 24, 0, 0, log.Set(), true);
	KT1_CHECK_EQ(a.Bonus(a.All().at(2), 0).mass, 1.5f);
}

KT1_CASE("ECOR-ADJ-SIZE", "a bonus is picked by the receiver size class; build and reload go only to those who use them") {
	std::vector<DefInput> d(3);
	d[0].code = "giver";
	d[0].width = d[0].depth = 2;
	d[0].gives.buildMass.v[0] = 0.5f;
	d[0].gives.buildMass.v[1] = 0.25f;
	d[0].gives.reload.v[1] = 0.125f;
	d[1].code = "small";
	d[1].width = d[1].depth = 2;
	d[1].builds = true;
	d[2].code = "large";
	d[2].width = d[2].depth = 4;
	d[2].armed = true;
	KT1_CHECK_EQ(SizeClass(d[1]), 0);
	KT1_CHECK_EQ(SizeClass(d[2]), 1);
	Adjacency a;
	a.Reset(d);
	Factors small, large;
	const auto set = [&](int unit, const Factors& f) {
		if (unit == 2) small = f;
		if (unit == 3) large = f;
	};
	a.Add(1, 0, 0, 0, 0, 0, set);              // x, z in elmos, gap 0
	a.Add(2, 1, 0, 16, 0, 0, set);
	a.Add(3, 2, 0, -24, 0, 0, set);
	KT1_CHECK_EQ(small.buildMass, 0.5f);
	KT1_CHECK_EQ(small.reload, 1.0f);
	KT1_CHECK_EQ(large.buildMass, 1.0f);                 // it builds nothing
	KT1_CHECK_EQ(large.reload, 0.875f);
}

KT1_CASE("ECOR-ADJ-WEAPON-ENERGY", "a power generator takes the original's share off an armed structure's energy per shot, by size class") {
	// PARITY: lua.nx2 lua/sim/AdjacencyBuffs.lua T1/T2/T3PowerGenerator EnergyWeapon
	const float t1[SIZES] = {0.025f, 0.0125f, 0.0083f, 0.00625f, 0.005f};
	const BySize t2(0.05f), t3(0.075f);
	for (int tier = 0; tier < 3; ++tier) {
		for (int c = 0; c < SIZES; ++c) {
			std::vector<DefInput> d(3);
			d[0].code = "power";
			d[0].width = d[0].depth = 2;
			d[0].productionEnergy = 1;
			for (int k = 0; k < SIZES; ++k) d[0].gives.weaponEnergy.v[k] = tier == 0 ? t1[k] : (tier == 1 ? t2 : t3).v[k];
			d[1].code = "gun";
			d[1].width = d[1].depth = static_cast<float>(2 * (c + 1));   // width + depth 4, 8, .. 20: class c
			d[1].armed = true;
			d[2].code = "unarmed";
			d[2].width = d[2].depth = d[1].width;
			d[2].builds = true;
			KT1_CHECK_EQ(SizeClass(d[1]), c);
			Adjacency a;
			a.Reset(d);
			Factors gun, plain;
			const auto set = [&](int unit, const Factors& f) {
				if (unit == 2) gun = f;
				if (unit == 3) plain = f;
			};
			const float edge = 8 * (1 + d[1].width / 2);   // elmos: the two footprints touch
			a.Add(1, 0, 0, 0, 0, 0, set);
			a.Add(2, 1, 0, edge, 0, 0, set);
			a.Add(3, 2, 0, -edge, 0, 0, set);
			KT1_CHECK_EQ(gun.weaponEnergy, 1 - d[0].gives.weaponEnergy.v[c]);
			KT1_CHECK_EQ(gun.reload, 1.0f);
			KT1_CHECK_EQ(plain.weaponEnergy, 1.0f);           // no weapon, no bonus
		}
	}
}

KT1_CASE("ECOR-ADJ-GIVER-OFF", "a giver that is off gives nothing; on again, it gives; its neighbours are written each time") {
	Adjacency a;
	a.Reset(Defs());
	Log log;
	a.Add(10, PLANT, 0, 80, 80, 1, log.Set());
	a.Add(11, STORE, 0, 96, 80, 1, log.Set());
	a.Add(12, STORE, 0, 64, 80, 1, log.Set());
	log.Take();
	KT1_CHECK(a.HasGives(STORE));
	KT1_CHECK(!a.HasGives(PLAIN));
	KT1_CHECK(a.SetGiving(11, false, 1, log.Set()));
	KT1_CHECK(log.Take() == (std::vector<std::string>{"10 1.125 1 1", "11 1 1 1", "12 1 1 1"}));
	KT1_CHECK(!a.SetGiving(11, false, 1, log.Set()));    // no change: nothing written
	KT1_CHECK(log.Take().empty());
	a.Add(13, PLANT, 0, 112, 80, 1, log.Set());          // a new neighbour of the one that is off gets nothing from it
	KT1_CHECK(log.Take() == (std::vector<std::string>{"10 1.125 1 1", "11 1 1 1", "12 1 1 1", "13 1 1 1"}));
	KT1_CHECK(a.SetGiving(11, true, 1, log.Set()));
	KT1_CHECK(log.Take() == (std::vector<std::string>{"10 1.25 1 1", "11 1 1 1", "12 1 1 1", "13 1.125 1 1"}));
	KT1_CHECK(!a.SetGiving(99, false, 1, log.Set()));    // not placed
}


KT1_CASE("ECOR-ADJ-GIVERS-ONLY", "a crowd of structures, few of which give: summed over the givers alone, every write is the same as over all") {
	const int before = KT1::Core::Move::matchSpeed.listenAhead;
	std::vector<std::string> took[2];
	for (const int listed : {0, 1}) {
		KT1::Core::Move::matchSpeed.listenAhead = listed != 0 ? KT1::Core::Move::LISTEN_GIVERS : 0;
		Adjacency a;
		a.Reset(Defs());
		Log log;
		uint32_t roll = 7;
		const auto next = [&roll](uint32_t n) { roll = roll * 1103515245u + 12345u; return static_cast<int>((roll >> 16) % n); };
		const auto keep = [&] { for (const std::string& line : log.Take()) took[listed].push_back(line); };
		for (int i = 0; i < 600; ++i) {
			const int unit = next(80), def = next(6);
			switch (next(4)) {
				case 0: a.Remove(unit, 1, log.Set()); break;
				case 1: a.SetGiving(unit, next(2) == 0, 1, log.Set()); break;
				default: a.Add(unit, def, next(2), static_cast<float>(next(12) * 16), static_cast<float>(next(12) * 16), 1, log.Set()); break;
			}
			keep();
		}
	}
	KT1::Core::Move::matchSpeed.listenAhead = before;
	KT1_CHECK(took[0].size() > 1000);
	KT1_CHECK(took[0] == took[1]);
}

KT1_CASE("ECOR-ADJ-GIVES", "EC5a: a switched-off extractor keeps giving while its upgrade draws, not while that is paused") {
	KT1_CHECK(StillGives(true, false, false));      // on
	KT1_CHECK(StillGives(true, true, true));        // on, upgrade paused: the upkeep still consumes
	KT1_CHECK(!StillGives(false, false, false));    // off, idle
	KT1_CHECK(StillGives(false, true, false));      // off, upgrading
	KT1_CHECK(!StillGives(false, true, true));      // off, upgrade paused: nothing is consumed
}

KT1_CASE("ECOR-ADJ-ARTILLERY", "DS-000107: a power generator shortens the smallest artillery's reload, and no point defence's or launcher's") {
	KT1_CHECK(IsArtillery("fixture,grade_2,siege", false));
	KT1_CHECK(!IsArtillery("fixture,grade_2,siege", true));      // a tactical missile launcher
	KT1_CHECK(!IsArtillery("fixture,grade_2,gunpost", false));
	KT1_CHECK(!IsArtillery("fixture,siegeworks", false));        // the whole word
	Gives power;
	power.reload.v[1] = 0.0625f;                                 // the smallest class: nothing
	power.reloadArtillery = 0.04f;
	DefInput gun;
	gun.armed = true;
	KT1_CHECK_EQ(Applicable(power, gun, 0).reload, 0.0f);
	gun.artillery = true;
	KT1_CHECK_EQ(Applicable(power, gun, 0).reload, 0.04f);
	KT1_CHECK_EQ(Applicable(power, gun, 1).reload, 0.0625f);     // larger artillery: its class's share
	gun.armed = false;
	KT1_CHECK_EQ(Applicable(power, gun, 0).reload, 0.0f);
	Gives only;
	only.reloadArtillery = 0.04f;
	KT1_CHECK(only.Any());
}

namespace {

constexpr float ELMOS = 8;       // per map unit
constexpr float RING_EPS = 1e-4f;

// A square producer of `edge` map units with `count` 2 by 2 storages flush around it (the side first, then the next side); its factors
Factors Ringed(const DefInput& producer, const BySize& energy, const BySize& mass, int count) {
	std::vector<DefInput> d(2);
	d[0] = producer;
	d[0].code = "producer";
	d[1].code = "storage";
	d[1].width = d[1].depth = 2;
	d[1].gives.energy = energy;
	d[1].gives.mass = mass;
	Adjacency a;
	a.Reset(d);
	Factors out;
	const auto set = [&](int unit, const Factors& f) { if (unit == 1) out = f; };
	const float edge = producer.width, side = edge / 2 + 1;
	const int perSide = static_cast<int>(edge) / 2;
	a.Add(1, 0, 0, 0, 0, 0, set);
	for (int i = 0; i < count; ++i) {
		const float along = -edge / 2 + 1 + 2 * static_cast<float>(i % perSide);
		const int at = i / perSide;
		const float x = at == 0 ? side : at == 1 ? -side : along, z = at < 2 ? along : at == 2 ? side : -side;
		a.Add(2 + i, 1, 0, x * ELMOS, z * ELMOS, 0, set);
	}
	return out;
}

} // namespace

KT1_CASE("ECOR-ADJ-RING", "the higher generators and the large fabricator take the storages' share by size class, one storage and a full ring") {
	// PARITY: lua.nx2 lua/sim/AdjacencyBuffs.lua T1EnergyStorage EnergyProduction, T1MassStorage MassProduction
	const BySize energy = ReadSizes("0.25,0.125,0.083334,0.0625,0.05"), mass = ReadSizes("0.125,0.0625,0.03,0.03125,0.025");
	DefInput t2, t3, fab;
	t2.productionEnergy = t3.productionEnergy = 1;
	fab.productionMass = 1;
	t2.width = t2.depth = fab.width = fab.depth = 6;     // SIZE12
	t3.width = t3.depth = 8;                             // SIZE16
	KT1_CHECK_EQ(SizeClass(t2), 2);
	KT1_CHECK_EQ(SizeClass(t3), 3);
	KT1_CHECK(std::fabs(Ringed(t2, energy, mass, 1).energy - 1.083334f) < RING_EPS);
	KT1_CHECK(std::fabs(Ringed(t2, energy, mass, 12).energy - 2.0f) < RING_EPS);
	KT1_CHECK(std::fabs(Ringed(t3, energy, mass, 1).energy - 1.0625f) < RING_EPS);
	KT1_CHECK(std::fabs(Ringed(t3, energy, mass, 16).energy - 2.0f) < RING_EPS);
	KT1_CHECK(std::fabs(Ringed(fab, energy, mass, 1).mass - 1.03f) < RING_EPS);
	KT1_CHECK(std::fabs(Ringed(fab, energy, mass, 12).mass - 1.36f) < RING_EPS);
	KT1_CHECK_EQ(Ringed(fab, energy, mass, 12).energy, 1.0f);   // it makes no energy
}

KT1_CASE("ECOR-ADJ-NAMED-SIZE", "a named size class stands in for the footprint's; without a class nothing is taken") {
	KT1_CHECK_EQ(ReadSizeClass(nullptr), BY_FOOTPRINT);
	KT1_CHECK_EQ(ReadSizeClass(""), BY_FOOTPRINT);
	KT1_CHECK_EQ(ReadSizeClass("0"), NO_CLASS);
	KT1_CHECK_EQ(ReadSizeClass("4"), 0);
	KT1_CHECK_EQ(ReadSizeClass("16"), 3);
	KT1_CHECK_EQ(ReadSizeClass("20"), 4);
	Gives g;
	g.buildEnergy = ReadSizes("0.0625,0.03125,0.0208,0.01563,0.0025");
	DefInput yard;
	yard.builds = true;
	yard.width = 9;
	yard.depth = 11;
	KT1_CHECK_EQ(Applicable(g, yard, SizeClass(yard)).buildEnergy, 0.0025f);
	yard.size = ReadSizeClass("16");                     // a naval factory is SIZE16 in the original
	KT1_CHECK_EQ(Applicable(g, yard, SizeClass(yard)).buildEnergy, 0.01563f);
	yard.size = ReadSizeClass("0");
	KT1_CHECK_EQ(Applicable(g, yard, SizeClass(yard)).buildEnergy, 0.0f);
}

KT1_CASE("ECOR-ADJ-BESIDE", "one that gives nothing changes no factor beside it: Beside names whom Add would write, as they are, and places nothing") {
	Adjacency a;
	Log log;
	auto defs = Defs();
	defs[PLAIN].armed = true;              // as a sight mark's def reads: it takes part, and gives nothing
	a.Reset(defs);
	constexpr float GAP = 1, SIDE = 16, FAR = 800;   // elmos: next to each other, and out of reach
	a.Add(1, PLANT, 0, 0, 0, GAP, log.Set());
	a.Add(2, STORE, 0, SIDE, 0, GAP, log.Set());
	a.Add(3, PLANT, 0, FAR, 0, GAP, log.Set());
	log.Take();
	const auto beside = a.Beside(PLAIN, SIDE, SIDE, GAP);
	KT1_CHECK_EQ(a.All().size(), size_t{3});
	std::vector<std::string> now;
	{
		Log told;
		const auto set = told.Set();
		for (const auto& [unit, f] : beside) set(unit, f);
		now = told.Take();
	}
	KT1_CHECK_EQ(now.size(), size_t{2});
	a.Add(4, PLAIN, 0, SIDE, SIDE, GAP, log.Set());
	auto added = log.Take();
	KT1_CHECK_EQ(added.size(), size_t{3});  // the two beside it, then itself
	added.pop_back();
	KT1_CHECK(added == now);
	a.Remove(4, GAP, log.Set());
	auto gone = log.Take();
	gone.erase(gone.begin());              // itself, first
	KT1_CHECK(gone == now);
}
