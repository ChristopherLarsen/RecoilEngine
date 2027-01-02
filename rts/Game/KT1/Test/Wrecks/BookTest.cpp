/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core, engine-free: the arithmetic of the ECO-009 cases on the SF-ECO-9 fixture, the delays at both sim
// rates, held cargo wrecks, the order of the pass, damage to a wreck, poses, and the live unit cost
// (the reported values: ReportTest.cpp).

#include "Game/KT1/Core/Wrecks/Book.h"
#include "Game/KT1/Core/Wrecks/WrecksConfig.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

using KT1::Test::Is;
using KT1::Test::Race;

namespace {

using namespace KT1::Core::Wrecks;

// unit defs of the cases
constexpr int T1 = 0, T2 = 1, T3 = 2, GIANT = 3, STRUCTURE = 4, SHIP = 5, NOLEAVE = 6, OWN = 7, SPIDER = 8, WALKSHIP = 9;
constexpr int WRECK_DEF = 90, OWN_DEF = 91;
constexpr int LAND = 20;       // our own unit ids from here
constexpr int PAST = 100;      // steps: past every delay of the cases

struct Fake: World {
	struct Feat {
		int def = 0, heading = 0;
		float x = 0, y = 0, z = 0, health = 100;
		float metal = 1, maxMetal = 1, energy = 1, maxEnergy = 1;
		float maxHealth = 100;
		Angles angles{};
		bool laid = false;
	};
	std::map<int, UnitFacts> units;
	std::optional<KT1::Core::OffMap::Rect> bounds;
	std::optional<KT1::Core::OffMap::Rect> ReturnBounds(int) override { return bounds; }
	std::map<int, Feat> features;
	std::vector<std::string> log;
	std::vector<int> costAsked;
	float ground = 0;
	float groundWest = 0;     // the ground where x is below 0
	int nextFeature = 0;
	bool full = false;

	UnitFacts Unit(int id) override {
		const auto it = units.find(id);
		return it == units.end() ? UnitFacts{} : it->second;
	}
	Cost cost{100, 400};      // REQ ECO-009 cases: every def's cost
	Cost UnitCost(int def) override {
		costAsked.push_back(def);
		return cost;
	}
	Cost added{};
	Cost AddedCost(int) override { return added; }
	float Ground(float x, float) override { return x < 0 ? groundWest : ground; }
	std::vector<float> draws;   // handed out in turn, then the middle
	size_t drawn = 0;
	float Random() override { return drawn < draws.size() ? draws[drawn++] : (++drawn, 0.5f); }
	DeathVariants::Draw death;
	DeathVariants::Draw DeathDraw(int) override { return death; }
	FeatureFacts Feature(int id) override {
		const auto it = features.find(id);
		if (it == features.end()) return {};
		const Feat& f = it->second;
		return {true, f.health, f.metal, f.maxMetal, f.energy, f.maxEnergy, f.maxHealth};
	}
	int Make(const Creation& c) override {
		log.push_back("make " + std::to_string(c.unit));
		if (full) return NONE;
		Feat f;
		f.def = c.def;
		f.heading = c.heading;
		f.x = c.x;
		f.y = c.y;
		f.z = c.z;
		f.angles = {0, 1, 0};
		features[nextFeature] = f;
		return nextFeature++;
	}
	void Block(int, const Creation& c) override { log.push_back("block " + std::to_string(c.unit)); }
	Angles Rotation(int id) override { return features[id].angles; }
	void Lay(int id, int, const Angles& a) override {
		features[id].angles = a;
		features[id].laid = true;
		log.push_back("lay " + std::to_string(id));
	}
	void Keep(int id, const Angles& a) override {
		features[id].angles = a;
		log.push_back("keep " + std::to_string(id));
	}
	void Finish(int id, const Wreck& w) override {
		Feat& f = features[id];
		f.health = f.maxHealth = w.health;
		f.metal = f.maxMetal = w.metal;
		f.energy = f.maxEnergy = w.energy;
		log.push_back("finish " + std::to_string(w.unit));
	}
	void Remove(int id) override {
		log.push_back("remove " + std::to_string(id));
		features.erase(id);
	}
	void Shrink(int id, float m, float e, float mm, float me) override {
		Feat& f = features[id];
		f.metal = m;
		f.energy = e;
		f.maxMetal = mm;
		f.maxEnergy = me;
	}
};

std::vector<DefFacts> Defs() {
	std::vector<DefFacts> defs(10);
	for (DefFacts& d : defs) {
		d.leaves = true;
		d.wreck = WRECK_DEF;
	}
	defs[T2].tier = 2;
	defs[T3].tier = 3;
	defs[GIANT].tier = 4;
	defs[STRUCTURE].structure = true;
	defs[SHIP].ship = true;
	defs[NOLEAVE].leaves = false;
	defs[OWN].ownModel = true;
	defs[OWN].wreck = OWN_DEF;
	defs[SPIDER].tier = 4;
	defs[SPIDER].overkill = 0.1f;
	defs[WALKSHIP].ship = true;
	defs[WALKSHIP].overkillAshore = 0.0f;
	return defs;
}

// REQ ECO-009: the SF-ECO-9 fixture
Values Fixture() {
	Values v;
	v.eco = true;
	v.massFactor = 0.8f;
	v.energyFactor = 0.25f;
	v.healthFactor = 0.5f;
	v.tierFactor = {1.0f, 0.75f, 0.5f, 0.4f};
	v.waterFactor = 0.5f;
	v.overkillLimit = 1;
	v.minBuilt = 0.5f;
	v.delay = 0.2f;
	return v;
}

struct Game {
	Fake world;
	Book book;
	int rate;

	explicit Game(int sps = 30, Values values = Fixture(), bool rateFix = true, int maxWrecks = 0): rate(sps) {
		Settings s;
		s.stepsPerSecond = sps;
		s.rateFix = rateFix;
		s.damageScale = 0.25f;     // our own test value
		s.maxWrecks = maxWrecks;
		s.poseHold = 2;
		s.posePeriod = 1;
		book.Reset(s, Defs(), true, -1);
		book.SetValues(values);
	}
	void Spawn(int unit, float progress = 1, float y = 0) {
		UnitFacts u;
		u.exists = true;
		u.health = 600;            // REQ ECO-009 cases
		u.maxHealth = 600;         // REQ ECO-009 cases
		u.progress = progress;
		u.x = 1600;
		u.y = y;
		u.z = 1000;
		u.heading = 77;
		u.wet = world.ground < 0 || y < 0;
		world.units[unit] = u;
	}
	// the killing hit leaves the unit `over` of its maximum below zero, then it dies
	Result Kill(int unit, int def, int frame, float over = 0, Death death = {}) {
		const float damage = world.units[unit].health + over * world.units[unit].maxHealth;
		world.units[unit].health -= damage;
		book.Damaged(unit, damage, false, world);
		death.unit = unit;
		death.def = def;
		death.frame = frame;
		return book.Died(death, world);
	}
	// runs one step; returns the wrecks placed
	std::vector<Placed> Step(int frame, const DeathPose& pose = {}, const std::vector<PoseNow>& poses = {}) {
		std::vector<Placed> placed;
		book.Begin(frame);
		for (;;) {
			const Pause p = book.Next(world);
			if (p.kind == Pause::Kind::None) return placed;
			if (p.kind == Pause::Kind::Poses) book.Poses(poses, world);
			else if (p.kind == Pause::Kind::Pose) book.Pose(pose, world);
			else placed.push_back(p.placed);
		}
	}
	// the step at which the next wreck appears, from `from`
	int Appears(int from) {
		for (int f = from; f <= from + PAST * rate; ++f) {
			if (!Step(f).empty()) return f;
		}
		return NONE;
	}
};

bool Near(float a, float b) { return std::fabs(a - b) <= 1e-3f; }

struct Row {
	const char* id;
	int def;
	float over, built;
	bool water;
	float metal, energy;
};

} // namespace

KT1_CASE("WRECK-VALUES", "ECO-009 A to D and I: mass, energy and health by tier, water and overkill") {
	const Row rows[] = {{"A", T1, 0, 1, false, 80, 100}, {"B", T1, 0.25f, 1, false, 60, 75}, {"C", T2, 0, 1, false, 60, 100},
		{"D", T3, 0, 1, true, 20, 50}, {"built", T1, 0, 0.6f, false, 48, 60}, {"half", T1, 0, 0.5f, false, 40, 50},
		{"overkill 1", T1, 1, 1, false, 0, 0}, {"giant", GIANT, 0, 1, false, 32, 100}, {"all", T2, 0.25f, 0.6f, true, 13.5f, 22.5f}};
	for (const Row& r : rows) {
		Game g;
		g.world.ground = r.water ? -40.0f : 0.0f;
		g.Spawn(LAND, r.built, r.water ? -40.0f : 0.0f);
		const Result got = g.Kill(LAND, r.def, 0, r.over);
		KT1_CHECK_MSG(got.outcome == Outcome::Pending, r.id);
		KT1_CHECK_MSG(Near(got.wreck.metal, r.metal) && Near(got.wreck.energy, r.energy), r.id);
		KT1_CHECK_MSG(Near(got.wreck.health, 300), r.id);
		KT1_CHECK(got.wreck.water == r.water && got.wreck.heading == 77);
	}
}

KT1_CASE("WRECK-OWN-OVERKILL", "a death script's own overkill share counts instead of the hit's: always, or ashore only (URL0402_script.lua:244, URS0201_script.lua:129-160)") {
	const Row rows[] = {{"spider, no overkill", SPIDER, 0, 1, false, 28.8f, 90}, {"spider, any overkill", SPIDER, 3, 1, false, 28.8f, 90},
		{"ship ashore", WALKSHIP, 3, 1, false, 80, 100}, {"ship at sea", WALKSHIP, 0.25f, 1, true, 30, 37.5f}};
	for (const Row& r : rows) {
		Game g;
		g.world.ground = r.water ? -40.0f : 0.0f;
		g.Spawn(LAND, r.built, r.water ? -40.0f : 0.0f);
		g.world.units[LAND].sinks = r.water;
		const Result got = g.Kill(LAND, r.def, 0, r.over);
		KT1_CHECK_MSG(got.outcome == Outcome::Pending, r.id);
		KT1_CHECK_MSG(Near(got.wreck.metal, r.metal) && Near(got.wreck.energy, r.energy), r.id);
	}
	Game sunk;
	sunk.world.ground = -40;
	sunk.Spawn(LAND, 1, -40);
	sunk.world.units[LAND].sinks = true;
	KT1_CHECK(sunk.Kill(LAND, WALKSHIP, 0, 3).outcome == Outcome::Overkill);
}

KT1_CASE("WRECK-LAYER-MASS", "a wreck keeps less on the water, sub and sea-floor layers alone: in the shallows it is worth what it is ashore") {
	// PARITY: lua/sim/Unit.lua:1795-1798; T1 is worth 80 metal and 100 energy ashore, half in our fixture's water
	struct Place { const char* layer; float ground, share; };     // elmos
	for (const Place& place : {Place{"land", 0, 1}, Place{"land", -4, 1}, Place{"air", -80, 1}, Place{"water", -80, 0.5f},
			Place{"sub", -80, 0.5f}, Place{"seabed", -80, 0.5f}}) {
		Game g;
		g.world.ground = place.ground;
		g.Spawn(LAND, 1, place.ground);
		g.world.units[LAND].sinks = Timing::Sinks(place.layer);
		g.world.units[LAND].wet = Timing::Wet(place.layer);
		const Wreck w = g.Kill(LAND, T1, 0).wreck;
		KT1_CHECK_MSG(Near(w.metal, 80 * place.share) && Near(w.energy, 100 * place.share) && w.water == (place.share < 1), place.layer);
	}
	Game g;                                   // the walking destroyer: no overkill ashore, the shallows too
	g.world.ground = -4;
	g.Spawn(LAND, 1, -4);
	g.world.units[LAND].sinks = g.world.units[LAND].wet = false;
	KT1_CHECK(Near(g.Kill(LAND, WALKSHIP, 0, 3).wreck.metal, 80));
}

KT1_CASE("WRECK-VETERAN-HEALTH", "DS-000172: a veteran's raised maximum does not reach its wreck; overkill still reads it") {
	Game plain, veteran;
	plain.Spawn(LAND);
	veteran.Spawn(LAND);
	plain.world.units[LAND].baseHealth = 600;
	veteran.world.units[LAND].baseHealth = 600;
	veteran.world.units[LAND].health = veteran.world.units[LAND].maxHealth = 900;
	const Wreck a = plain.Kill(LAND, T1, 0, 0.25f).wreck;
	const Wreck b = veteran.Kill(LAND, T1, 0, 0.25f).wreck;   // 225 below zero, a quarter of the live maximum
	KT1_CHECK(Near(a.health, 300) && Near(b.health, 300));
	KT1_CHECK(Near(a.overkill, 0.25f) && Near(b.overkill, 0.25f));
	KT1_CHECK(Near(a.metal, 60) && Near(b.metal, 60));
}

KT1_CASE("WRECK-NONE", "ECO-009 E, F, H and R1: each reason for no wreck, in the Lua's order") {
	Game g;
	const auto outcome = [&](int def, float over, float built, Death death = {}) {
		g.Spawn(LAND, built);
		return g.Kill(LAND, def, 0, over, death).outcome;
	};
	KT1_CHECK(outcome(T1, 1.2f, 1) == Outcome::Overkill);
	KT1_CHECK(outcome(T1, 0, 0.4f) == Outcome::HalfBuilt);
	KT1_CHECK(outcome(NOLEAVE, 0, 1) == Outcome::LeavesFalse);
	KT1_CHECK(outcome(STRUCTURE, 0, 0.9f) == Outcome::UnfinishedStructure);
	KT1_CHECK(outcome(STRUCTURE, 0, 1) == Outcome::Pending);
	Death factory;
	factory.inFactory = true;
	KT1_CHECK(outcome(T1, 0, 0.4999f, factory) == Outcome::HalfBuilt);
	KT1_CHECK(outcome(T1, 0, 0.5f, factory) == Outcome::UnfinishedStructure);   // DS-000099
	KT1_CHECK(outcome(GIANT, 0, 0.5f, factory) == Outcome::UnfinishedGiant);
	KT1_CHECK(outcome(GIANT, 0, 1, factory) == Outcome::Pending);
	KT1_CHECK(outcome(T1, 0, 0.9f, factory) == Outcome::UnfinishedStructure);
	KT1_CHECK(outcome(T1, 0, 0.9f) == Outcome::Pending);   // the same unit outside a factory leaves one
	KT1_CHECK(outcome(T1, 0, 1, factory) == Outcome::Pending);
	KT1_CHECK(outcome(GIANT, 0, 0.9f) == Outcome::UnfinishedGiant);
	Death cargo;
	cargo.cargo.kind = Cargo::Kind::None;
	KT1_CHECK(outcome(NOLEAVE, 0, 1, cargo) == Outcome::Cargo);
	Death removed;
	removed.noWreck = true;
	KT1_CHECK(outcome(NOLEAVE, 0, 1, removed) == Outcome::Removed);
	KT1_CHECK(std::string(Reason(Outcome::Overkill)) == "overkill" && Reason(Outcome::Cargo) == nullptr);
}

KT1_CASE("WRECK-REBUILD", "09-013 exact blueprint and position, proportional to remaining mass with no second discount") {
	Game g;
	const auto share = [&](int def, float x, float z, float metal, float left) {
		return g.book.RebuildShare(STRUCTURE, 100, 200, def, x, z, metal, 72, left, g.world);
	};
	KT1_CHECK(Near(share(STRUCTURE, 100, 200, 72, 1), 0.45f));
	KT1_CHECK(Near(share(STRUCTURE, 100, 200, 36, 0.5f), 0.225f));
	KT1_CHECK(Near(share(STRUCTURE, 100, 200, 18, 1), 0.1125f));
	KT1_CHECK(share(STRUCTURE, 100, 200, 72, 0) == 0);
	KT1_CHECK(share(STRUCTURE, 101, 200, 72, 1) == 0);
	KT1_CHECK(share(STRUCTURE, 100, 201, 72, 1) == 0);
	KT1_CHECK(share(T1, 100, 200, 72, 1) == 0);
	g.world.cost.metal = 0;
	KT1_CHECK(share(STRUCTURE, 100, 200, 72, 1) == 0);
}

KT1_CASE("BLD-001-Z2", "a wreck of another kind of the line on the exact spot goes with the new frame; other kinds and off the spot stay") {
	const auto next = [](int d) { return d == 1 ? 2 : (d == 2 ? 3 : -1); };       // 1 upgrades into 2, 2 into 3
	KT1_CHECK(RebuildsOver(1, 100, 200, 1, 100, 200, next));                       // the same kind
	KT1_CHECK(RebuildsOver(1, 100, 200, 2, 100, 200, next));
	KT1_CHECK(RebuildsOver(1, 100, 200, 3, 100, 200, next));                       // two upgrades on
	KT1_CHECK(!RebuildsOver(2, 100, 200, 1, 100, 200, next));                      // never back down the line
	KT1_CHECK(!RebuildsOver(1, 100, 200, 4, 100, 200, next));
	KT1_CHECK(!RebuildsOver(1, 100, 200, 2, 100, 201, next));
	KT1_CHECK(!RebuildsOver(1, 100, 200, 4, 100, 200, [](int d) { return d == 1 ? 2 : 1; }));   // a loop in the data ends
}

KT1_CASE("BLD-001-Z3", "a factory, an extractor and the first Cybran station take the wreck of their own kind only; radar, sonar and T2 shields of their line") {
	for (const auto& is : {Is("T1-BLD-FAC-LAND"), Is("T2-BLD-FAC-NAV", Race::Hadean), Is("T2-BLD-ANNEX-AIR", Race::Arachnid), Is("T1-BLD-MEX", Race::Grey), Is("T2-BLD-MEX"), Is("T2-BLD-ENGSTN", Race::Arachnid), Is("T3-BLD-SHIELD", Race::Arachnid)}) KT1_CHECK(RebuildsOwnKindOnly(is));
	for (const auto& is : {Is("T1-BLD-RADAR"), Is("T1-BLD-SONAR", Race::Grey), Is("T2-BLD-SHIELD", Race::Arachnid), Is("T2-BLD-ENGSTN"), Is("T1-BLD-PGEN"), KT1::Core::Ident::Unit{}}) KT1_CHECK(!RebuildsOwnKindOnly(is));
	const auto next = [](int d) { return d == 1 ? 2 : (d == 2 ? 3 : -1); };
	KT1_CHECK(RebuildsOver(1, 100, 200, 1, 100, 200, next, true));
	KT1_CHECK(!RebuildsOver(1, 101, 200, 1, 100, 200, next, true));
	KT1_CHECK(!RebuildsOver(1, 100, 200, 2, 100, 200, next, true));
	KT1_CHECK(RebuildsOver(1, 100, 200, 3, 100, 200, next, false));                // an own-kind kind further up does not cut the line
}

KT1_CASE("WRECK-RETURN", "off-map deaths return to the playable rectangle without changing the material share") {
	Game g;
	g.world.bounds = KT1::Core::OffMap::Rect{200, 100, 1200, 1000};
	g.Spawn(LAND);
	const Result a = g.Kill(LAND, T1, 1);
	KT1_CHECK(a.wreck.x == 1160 && a.wreck.z == 1000);
	g.Spawn(LAND + 1, 1, -5);
	g.world.units[LAND + 1].x = 120;
	g.world.units[LAND + 1].z = 20;
	const Result b = g.Kill(LAND + 1, T1, 2);
	KT1_CHECK(b.wreck.x == 240 && b.wreck.z == 140 && b.wreck.water && Near(b.wreck.metal, 40));
	g.world.bounds.reset();
	g.Spawn(LAND + 2);
	KT1_CHECK(g.Kill(LAND + 2, T1, 3).wreck.x == 1600);
}

KT1_CASE("WRECK-HALF-BUILT-HEIGHT", "a half-built unit's wreck stays at the unit's height; a finished unit's lands on the ground") {
	Game g;
	g.world.ground = 0;
	g.Spawn(LAND, 0.5f, 40);
	const Result a = g.Kill(LAND, T1, 1);
	KT1_CHECK(a.wreck.keepY && a.wreck.y == 40);
	g.Spawn(LAND + 1, 1, 40);
	KT1_CHECK(!g.Kill(LAND + 1, T1, 2).wreck.keepY);
	for (int f = 1; f < 400; ++f) g.Step(f);
	int half = 0, whole = 0;
	for (const auto& [id, feature] : g.world.features) {
		if (feature.y == 40) ++half;
		else if (feature.y == 0) ++whole;
	}
	KT1_CHECK(half == 1 && whole == 1);
}

// PARITY: lua/sim/Unit.lua CreateWreckageProp (categories.NAVAL - categories.STRUCTURE); film of the original 2026-12-24, death/t2_sfac_nav_z
KT1_CASE("WRECK-BUILDING-AFLOAT", "a building's wreck in water stays at the building's height; a ship's goes to the sea floor") {
	Game g;
	g.world.ground = -48;
	g.Spawn(LAND, 1, 0);
	const Result building = g.Kill(LAND, STRUCTURE, 1);
	KT1_CHECK(building.wreck.keepY && building.wreck.y == 0 && building.wreck.water);
	g.Spawn(LAND + 1, 1, 0);
	KT1_CHECK(!g.Kill(LAND + 1, T1, 2).wreck.keepY);
	for (int f = 1; f < 1200; ++f) g.Step(f);
	int afloat = 0, sunk = 0;
	for (const auto& [id, feature] : g.world.features) {
		if (feature.y == 0) ++afloat;
		else if (feature.y == -48) ++sunk;
	}
	KT1_CHECK(afloat == 1 && sunk == 1);
	g.world.ground = 0;   // on land it lies on the ground, as before
	g.Spawn(LAND + 2, 1, 0);
	KT1_CHECK(!g.Kill(LAND + 2, STRUCTURE, 1300).wreck.keepY);
}

KT1_CASE("WRECK-AIR-LAYER", "an aircraft above deep water keeps its dry resources and settles on the seabed") {
	Game g;
	g.world.ground = -48;
	g.Spawn(LAND, 1, 90);
	g.world.units[LAND].airborne = true;
	g.world.units[LAND].wet = g.world.units[LAND].sinks = false;
	const Result r = g.Kill(LAND, T1, 0);
	KT1_CHECK(!r.wreck.water && Near(r.wreck.metal, 80) && Near(r.wreck.energy, 100));
	g.Step(r.wreck.at);
	KT1_CHECK(g.world.features.size() == 1 && g.world.features.begin()->second.y == -48);
}

KT1_CASE("WRECK-NOFEATURE", "no values or no wreck feature: nothing is decided") {
	Game g(30, Values{});
	g.Spawn(LAND);
	KT1_CHECK(g.Kill(LAND, T1, 0).outcome == Outcome::NoFeature);
	Game other;
	Settings s;
	s.stepsPerSecond = 30;
	other.book.Reset(s, Defs(), false, -1);
	other.book.SetValues(Fixture());
	other.Spawn(LAND);
	KT1_CHECK(other.Kill(LAND, T1, 0).outcome == Outcome::NoFeature);
}

KT1_CASE("WRECK-FACTORS", "the unit's own factors, a tier the list does not hold, and no water factor") {
	Values v = Fixture();
	v.waterFactor.reset();
	Game g(30, v);
	std::vector<DefFacts> defs = Defs();
	defs[T1].massFactor = 0.5f;
	defs[T1].energyFactor = 0.0f;
	defs[T1].healthFactor = 1.0f;
	defs[T2].tier = 1.5f;
	Settings s;
	s.stepsPerSecond = 30;
	g.book.Reset(s, defs, true, -1);
	g.book.SetValues(v);
	g.world.ground = -10;
	g.Spawn(LAND);
	const Result own = g.Kill(LAND, T1, 0);
	KT1_CHECK(Near(own.wreck.metal, 50) && own.wreck.energy == 0 && Near(own.wreck.health, 600) && own.wreck.water);
	g.Spawn(LAND + 1);
	KT1_CHECK(Near(g.Kill(LAND + 1, T2, 0).wreck.metal, 80));
}

KT1_CASE("WRECK-OVERKILL-ABOVE-ONE", "an overkill above 1 leaves no wreck even under a limit above 1 (ECO-009 v2 R1, case E)") {
	Values v = Fixture();
	v.overkillLimit = 2;   // the design data's limit
	Game g(30, v);
	g.Spawn(LAND);
	KT1_CHECK(g.Kill(LAND, T1, 0, 1.5f).outcome == Outcome::Overkill);
	g.Spawn(LAND + 1);
	KT1_CHECK(g.Kill(LAND + 1, T1, 0, 1.0f).outcome == Outcome::Pending);   // exactly 1 still makes one, as the original's > test
}

KT1_CASE("WRECK-HIT", "overkill is the last damaging hit's; a paralyzer is no hit; the hit is forgotten at the death") {
	Game g;
	g.Spawn(LAND);
	g.world.units[LAND].health = -900;
	g.book.Damaged(LAND, 1000, false, g.world);        // 900 beyond the 100 left: 1.5 of the maximum
	g.book.Damaged(LAND, 5000, true, g.world);
	Death d;
	d.unit = LAND;
	d.def = T1;
	KT1_CHECK(g.book.Died(d, g.world).outcome == Outcome::Overkill);
	KT1_CHECK(g.book.Died(d, g.world).outcome == Outcome::Pending);
	KT1_CHECK(!g.book.Damaged(LAND + 5, 1, false, g.world).set);
}

KT1_CASE("WRECK-MARKS", "death flags expire before the unit ID can be reused") {
	Game g;
	g.book.MarkNoOverkill(LAND);
	g.Spawn(LAND);
	// A refusal before the overkill check must also clear the mark.
	KT1_CHECK(!g.Kill(LAND, NOLEAVE, 0, 3).usedNoOverkill);
	g.Spawn(LAND);
	KT1_CHECK(g.Kill(LAND, T1, 0, 3).outcome == Outcome::Overkill);
	g.book.MarkNoOverkill(LAND);
	g.Spawn(LAND);
	const Result r = g.Kill(LAND, T1, 0, 3);
	KT1_CHECK(r.outcome == Outcome::Pending && r.usedNoOverkill && Near(r.wreck.metal, 80));
	g.Spawn(LAND);
	KT1_CHECK(g.Kill(LAND, T1, 0, 3).outcome == Outcome::Overkill);
	g.book.MarkNoWreck(LAND);
	g.Spawn(LAND);
	KT1_CHECK(g.Kill(LAND, T1, 0).outcome == Outcome::Removed);
	g.Spawn(LAND);
	KT1_CHECK(g.Kill(LAND, T1, 0).outcome == Outcome::Pending);
}

KT1_RATE_CASE("WRECK-RECLAIMED", "a unit reclaimed to the end leaves its wreck on the next step, a ship's too: no death and no sinking to wait for") {
	Values v = Fixture();
	v.shipDelay = 3;   // our own test value
	for (const int def : {T1, SHIP}) {
		Game g(testCase.StepsPerSecond(), v);
		g.Spawn(LAND);
		g.book.MarkNoOverkill(LAND);
		const Result r = g.Kill(LAND, def, 10);
		KT1_CHECK(r.outcome == Outcome::Pending);
		KT1_CHECK_EQ(r.wreck.at, 11);
		KT1_CHECK_EQ(g.Appears(10), 11);
	}
}

KT1_RATE_CASE("WRECK-DELAYS", "the land, ship, own and cargo delays in steps at both rates") {
	const int sps = testCase.StepsPerSecond();
	const auto steps = [&](float s) { return static_cast<int>(std::floor(s * static_cast<float>(sps) + 0.5f)); };
	const auto run = [&](Values v, int def, Cargo::Kind kind, std::optional<float> own = std::nullopt) {
		Game g(sps, v);
		std::vector<DefFacts> defs = Defs();
		defs[def].deathDelay = own;
		Settings s;
		s.stepsPerSecond = sps;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(v);
		g.Spawn(LAND);
		Death d;
		d.cargo.kind = kind;
		d.cargo.x = 1600;
		const Result r = g.Kill(LAND, def, 10, 0, d);
		KT1_CHECK_EQ(g.Appears(10), r.wreck.at);
		return r.wreck.at - 10;
	};
	Values v = Fixture();      // wreck_delay 0.2 s
	v.deathTicks = 4;          // our own test value: 0.4 s
	v.shipDelay = 3;           // our own test value
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::Absent), steps(0.2f));
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::At), steps(4 * TICK_SECONDS));
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::Plain), steps(4 * TICK_SECONDS));
	KT1_CHECK_EQ(run(v, SHIP, Cargo::Kind::Absent), steps(3));
	KT1_CHECK_EQ(run(v, SHIP, Cargo::Kind::At), steps(4 * TICK_SECONDS));
	KT1_CHECK_EQ(run(v, SHIP, Cargo::Kind::Absent, 1.0f), steps(3));       // as the Lua: a ship's own delay is not read
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::Absent, 1.0f), steps(1));
	v.landDeathDelay = 0.7f;
	v.deathDelay = 0.7f;
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::Absent), steps(0.7f));
	KT1_CHECK_EQ(run(v, SHIP, Cargo::Kind::Absent), steps(0.7f));
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::At), steps(0.7f));
	v = Fixture();
	v.delay = 0;
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::Absent), 1);                      // at least one step
	KT1_CHECK_EQ(run(v, SHIP, Cargo::Kind::Absent), 1);
	KT1_CHECK_EQ(run(v, T1, Cargo::Kind::At), 1);
}

KT1_CASE("WRECK-ORDER", "wrecks due together appear in the order of the deaths, each fed to the engine as the Lua does") {
	Game g;
	Values v = Fixture();
	for (const int unit : {30, 10, 20}) {          // our own ids, not in id order
		v.delay = unit == 30 ? 0.3f : 0.2f;        // the first dies with a longer delay
		g.book.SetValues(v);
		g.Spawn(unit);
		g.Kill(unit, T1, 0);
	}
	KT1_CHECK(g.Step(5).empty());
	// steps 6 to 9 are not run: all three are due, in the order made
	const std::vector<Placed> placed = g.Step(9);
	KT1_CHECK_EQ(placed.size(), 3u);
	KT1_CHECK(placed[0].wreck.unit == 30 && placed[1].wreck.unit == 10 && placed[2].wreck.unit == 20);
	const std::vector<std::string> expected = {"make 30", "block 30", "finish 30", "make 10", "block 10", "finish 10",
		"make 20", "block 20", "finish 20"};
	KT1_CHECK(g.world.log == expected);
	KT1_CHECK(g.world.features[0].def == WRECK_DEF && g.world.features[0].heading == 77 && g.world.features[0].y == 0);
	int feature = NONE;
	KT1_CHECK(g.book.MadeOf(10, feature) == Made::Placed && feature == 1 && g.book.Ours(1) && g.book.Pending() == 0);
	g.world.log.clear();
	g.Step(9);                                      // the same step again does nothing
	KT1_CHECK(g.world.log.empty());
}

KT1_CASE("WRECK-FULL", "a wreck the engine cannot make is dropped; its pose is still asked for") {
	Game g;
	g.world.full = true;
	g.Spawn(LAND);
	g.Kill(LAND, T1, 0);
	g.book.Begin(6);
	const Pause p = g.book.Next(g.world);
	KT1_CHECK(p.kind == Pause::Kind::Pose && p.unit == LAND);
	g.book.Pose({true, 1, 1}, g.world);
	KT1_CHECK(g.book.Next(g.world).kind == Pause::Kind::None);
	int feature = NONE;
	KT1_CHECK(g.book.MadeOf(LAND, feature) == Made::Unknown && g.book.Pending() == 0);   // nothing recorded, as the Lua
}

KT1_CASE("WRECK-RECORD", "a pending wreck cannot give a rebuilder a previous incarnation's feature") {
	Game g;
	g.Spawn(LAND);
	g.Kill(LAND, T1, 0);
	g.Step(6);
	int feature = NONE;
	g.Spawn(LAND);
	KT1_CHECK(g.book.MadeOf(LAND, feature) == Made::Placed && feature == 0);
	g.Kill(LAND, T1, 10);
	KT1_CHECK(g.book.MadeOf(LAND, feature) == Made::Unknown && g.book.PendingFor(LAND));
	g.Step(16);
	KT1_CHECK(!g.book.PendingFor(LAND) && g.book.MadeOf(LAND, feature) == Made::Placed && feature == 1);
	g.Spawn(LAND);
	g.Kill(LAND, T1, 20);
	g.world.full = true;
	g.Step(26);
	KT1_CHECK(!g.book.PendingFor(LAND) && g.book.MadeOf(LAND, feature) == Made::Unknown);
}

KT1_CASE("WRECK-CARGO", "ORD-014: held until the contact, placed there, released or dropped once") {
	Game g;
	Values v = Fixture();
	v.deathTicks = 3;
	g.book.SetValues(v);
	g.world.groundWest = -40;
	Death hold;
	hold.cargo.kind = Cargo::Kind::Hold;
	g.Spawn(LAND);
	const Result r = g.Kill(LAND, T1, 0, 0, hold);
	int feature = NONE;
	KT1_CHECK(r.outcome == Outcome::Held && g.book.Holds(LAND) && g.book.MadeOf(LAND, feature) == Made::Held);
	KT1_CHECK(g.Step(100).empty());
	Wreck released;
	KT1_CHECK(g.book.Release(LAND, -5, 0, 7, 101, g.world, released));
	KT1_CHECK(released.at == 101 + 9 && released.water && Near(released.metal, 40) && released.x == -5 && released.z == 7);
	KT1_CHECK(g.book.MadeOf(LAND, feature) == Made::Unknown && !g.book.Release(LAND, 0, 0, 0, 101, g.world, released));
	KT1_CHECK_EQ(g.Appears(101), 110);
	g.Spawn(LAND + 1);
	g.Kill(LAND + 1, T1, 120, 0, hold);
	KT1_CHECK(g.book.Drop(LAND + 1) && !g.book.Drop(LAND + 1) && g.book.MadeOf(LAND + 1, feature) == Made::None);
	// R7: a landed transport's cargo dies at a given place, on the ground there
	Death at;
	at.cargo.kind = Cargo::Kind::At;
	at.cargo.x = -50;
	g.Spawn(LAND + 2, 1, 30);
	const Result landed = g.Kill(LAND + 2, T1, 130, 0, at);
	KT1_CHECK(landed.wreck.water && landed.wreck.x == -50 && Near(landed.wreck.metal, 40));
}

KT1_CASE("WRECK-LATE", "a release whose contact is long past is made on the next step") {
	Game g;
	Death hold;
	hold.cargo.kind = Cargo::Kind::Hold;
	g.Spawn(LAND);
	g.Kill(LAND, T1, 0, 0, hold);
	g.Step(50);
	Wreck released;
	g.book.Release(LAND, 0, 0, 0, 20, g.world, released);
	KT1_CHECK(released.at < 50 && g.Step(50).empty());
	KT1_CHECK_EQ(g.Step(51).size(), 1u);
}

KT1_CASE("WRECK-REENTRY", "a wreck released during the pass and already due is made in the same pass, as the Lua's walk") {
	Game g;
	Death hold;
	hold.cargo.kind = Cargo::Kind::Hold;
	g.Spawn(LAND);
	g.Kill(LAND, T1, 0, 0, hold);
	g.Spawn(LAND + 1);
	g.Kill(LAND + 1, T1, 0);
	g.book.Begin(6);
	KT1_CHECK(g.book.Next(g.world).unit == LAND + 1);
	Wreck released;
	g.book.Release(LAND, 0, 0, 0, 0, g.world, released);     // due at step 6 already
	g.book.Pose({}, g.world);
	KT1_CHECK(g.book.Next(g.world).kind == Pause::Kind::Placed);
	const Pause again = g.book.Next(g.world);
	KT1_CHECK(again.kind == Pause::Kind::Pose && again.unit == LAND);
	g.book.Pose({}, g.world);
	KT1_CHECK(g.book.Next(g.world).kind == Pause::Kind::Placed);
	KT1_CHECK(g.book.Next(g.world).kind == Pause::Kind::None && g.book.Pending() == 0);
	KT1_CHECK(g.Step(7).empty());
}

KT1_CASE("WRECK-DAMAGE","ECO-009 G, R5: value in proportion to health; a weapon's damage is scaled") {
	Game g;
	g.Spawn(LAND);
	g.Kill(LAND, T1, 0);
	g.Step(6);
	KT1_CHECK(g.book.FeatureDamaged(0, 150, false, g.world) == 150);
	const Fake::Feat& f = g.world.features[0];
	KT1_CHECK(Near(f.metal, 40) && Near(f.energy, 50) && Near(f.maxMetal, 80) && Near(f.maxEnergy, 100));
	g.world.features[0].health = 150;                   // the engine takes the damage after the call
	KT1_CHECK(g.book.FeatureDamaged(0, 400, true, g.world) == 100);       // our own scale 0.25
	KT1_CHECK(Near(g.world.features[0].metal, 40.0f / 3));
	KT1_CHECK(g.book.FeatureDamaged(5, 400, true, g.world) == 400);       // not a wreck of ours
	g.world.features[0].health = 0;
	g.book.FeatureDamaged(0, 1, false, g.world);
	KT1_CHECK(g.world.features[0].metal == 0);
	g.book.FeatureDestroyed(0);
	KT1_CHECK(!g.book.Ours(0) && g.book.FeatureDamaged(0, 9, true, g.world) == 9);
}

KT1_CASE("WRECK-DAMAGE-TAKEN", "ECO-008 v4: a wreck partly reclaimed and then damaged holds the lower of the two shares, not their product") {
	Game g;
	g.Spawn(LAND);
	g.Kill(LAND, T1, 0);
	g.Step(6);
	Fake::Feat& f = g.world.features[0];                // 80 metal, 100 energy, health 300
	f.metal = 24;                                       // a builder left 30 per cent
	f.energy = 30;
	g.book.FeatureDamaged(0, 150, false, g.world);      // half its health: still 30 per cent
	KT1_CHECK(Near(f.metal, 24) && Near(f.energy, 30) && Near(f.maxMetal, 80) && Near(f.maxEnergy, 100));
	f.health = 150;
	g.book.FeatureDamaged(0, 90, false, g.world);       // a fifth of its health: 20 per cent
	KT1_CHECK(Near(f.metal, 16) && Near(f.energy, 20));
}

KT1_RATE_CASE("WRECK-POSE", "a posed wreck is turned back every step while young, then once a second, never while moving") {
	const int sps = testCase.StepsPerSecond();
	Game g(sps);
	g.Spawn(LAND);
	g.Kill(LAND, OWN, 0);
	const int born = g.book.Current().delay > 0 ? g.book.Steps(0.2f) : 1;
	std::vector<Placed> placed;
	placed = g.Step(born, {true, 1.4f, 0.5f});
	KT1_CHECK_EQ(placed.size(), 1u);
	KT1_CHECK(placed[0].posed && Near(placed[0].laid[0], 1.4f) && Near(placed[0].laid[1], 1) && Near(placed[0].laid[2], 0.5f));
	KT1_CHECK(g.world.features[0].def == OWN_DEF && g.world.features[0].laid && g.book.Posed() == 1);
	const std::vector<PoseNow> still = {{true, false, {1, 2, 3}}};
	int young = 0, old = 0;
	for (int f = born + 1; f < born + 6 * sps; ++f) {
		g.world.log.clear();
		g.Step(f, {}, still);
		if (g.world.log.empty()) continue;
		if (f - born < 2 * sps) ++young;
		else {
			++old;
			KT1_CHECK_EQ(f % sps, 0);
		}
	}
	KT1_CHECK_EQ(young, 2 * sps - 1);
	KT1_CHECK_EQ(old, 4);
	g.world.log.clear();
	g.Step(7 * sps, {}, {{true, true, {}}});
	KT1_CHECK(g.world.log.empty() && g.book.Posed() == 1);        // moving: left alone
	g.Step(8 * sps, {}, {{false, false, {}}});
	KT1_CHECK_EQ(g.book.Posed(), 0u);                             // no pose any more: dropped
}

KT1_CASE("WRECK-POSE-WALK", "without the rate fix every posed wreck is asked every step; an unposed model is never laid") {
	Game g(30, Fixture(), false);
	g.Spawn(LAND);
	g.Kill(LAND, OWN, 0);
	g.Spawn(LAND + 1);
	g.Kill(LAND + 1, T1, 0);
	const std::vector<Placed> placed = g.Step(6, {true, 1, 1});
	KT1_CHECK(placed.size() == 2 && placed[0].posed && !placed[1].posed && g.book.Posed() == 1);
	g.book.Begin(101);
	const Pause p = g.book.Next(g.world);
	KT1_CHECK(p.kind == Pause::Kind::Poses && p.features.size() == 1);
	Game fixed;
	fixed.Spawn(LAND);
	fixed.Kill(LAND, OWN, 0);
	fixed.Step(6, {true, 1, 1});
	fixed.Step(101, {}, {{true, false, {}}});       // young no longer, not a whole second
	fixed.book.Begin(102);
	KT1_CHECK(fixed.book.Next(fixed.world).kind == Pause::Kind::None);
}

KT1_CASE("WRECK-UPGRADES", "port 10-093: what upgrades added to a unit's cost counts in its wreck") {
	Game g;
	g.world.added = {100, 400};
	g.Spawn(LAND);
	const Result r = g.Kill(LAND, T1, 0);
	KT1_CHECK(Near(r.wreck.dryMetal, 160) && Near(r.wreck.dryEnergy, 200));
}

KT1_CASE("WRECK-COST", "a def's cost is read at each death, as it is then, and only when a wreck comes to a value") {
	Game g;
	g.Spawn(LAND);
	KT1_CHECK(Near(g.Kill(LAND, T1, 0).wreck.dryMetal, 80));
	g.world.cost = {1, 1};     // the nocost cheat's rewrite
	g.Spawn(LAND + 1);
	const Result cheap = g.Kill(LAND + 1, T1, 1);
	KT1_CHECK(Near(cheap.wreck.dryMetal, 0.8f) && Near(cheap.wreck.dryEnergy, 0.25f));
	g.world.cost = {200, 800};
	g.Spawn(LAND + 2);
	KT1_CHECK(Near(g.Kill(LAND + 2, T1, 2).wreck.dryMetal, 160));
	KT1_CHECK(g.world.costAsked == std::vector<int>({T1, T1, T1}));
	g.world.costAsked.clear();
	g.Spawn(LAND + 3);
	g.Kill(LAND + 3, NOLEAVE, 3);
	g.Spawn(LAND + 4);
	g.Kill(LAND + 4, T1, 3, 2);
	g.Spawn(LAND + 5, 0.4f);
	g.Kill(LAND + 5, T1, 3);
	KT1_CHECK(g.world.costAsked.empty());
}

// port 02-041: the cap. T1 wrecks here are worth 80 metal, T2 wrecks 60 (SF-ECO-9 tier factors).
KT1_CASE("WRECK-CAP-DEFAULT", "02-041: admit a new low-value prop after evicting the oldest queued prop at capacity") {
	const WrecksConfig defaults;
	KT1_CHECK_EQ(defaults.max_wrecks, 1000);
	Game g(30, Fixture(), true, 1);
	g.Spawn(LAND); g.Kill(LAND, T1, 0); g.Step(6);
	g.Spawn(LAND + 1); g.Kill(LAND + 1, T2, 10); g.Step(16);
	KT1_CHECK(!g.book.Ours(0) && g.book.Ours(1));
}

KT1_CASE("WRECK-CAP-AGE", "over the cap, of equal worth, the wreck placed longest ago goes, not the lowest id") {
	Game g(30, Fixture(), true, 2);
	const int ids[3] = {5, 3, 4};            // feature ids in the order of placement: 5 is the oldest
	for (int i = 0; i < 3; ++i) {
		g.Spawn(LAND + i);
		g.Kill(LAND + i, T1, i * 10);
		g.world.nextFeature = ids[i];
		g.Step(i * 10 + 6);
	}
	KT1_CHECK(!g.book.Ours(5) && g.book.Ours(3) && g.book.Ours(4));
	KT1_CHECK(g.world.features.count(5) == 0 && g.world.features.count(3) == 1);
}

KT1_CASE("WRECK-CAP-SHRUNK", "the cap compares the metal a wreck was placed with, not what damage left of it") {
	Game g(30, Fixture(), true, 2);
	for (int i = 0; i < 2; ++i) {
		g.Spawn(LAND + i);
		g.Kill(LAND + i, T1, i * 10);
		g.Step(i * 10 + 6);
	}
	g.book.FeatureDamaged(1, 150, false, g.world);          // the newer one shrinks
	KT1_CHECK(g.world.features[1].metal < g.world.features[0].metal);
	g.Spawn(LAND + 2);
	g.Kill(LAND + 2, T1, 20);
	g.Step(26);
	KT1_CHECK(!g.book.Ours(0) && g.book.Ours(1) && g.book.Ours(2));   // equal worth: the oldest goes, not the shrunk one
}

KT1_CASE("WRECK-CAP-WORTH", "over the cap the wreck worth least goes, never the one just placed; at the cap none goes") {
	Game g(30, Fixture(), true, 2);
	const int defs[3] = {T1, T2, T1};
	for (int i = 0; i < 2; ++i) {
		g.Spawn(LAND + i);
		g.Kill(LAND + i, defs[i], i * 10);
		g.Step(i * 10 + 6);
	}
	KT1_CHECK(g.book.Ours(0) && g.book.Ours(1));            // two wrecks at a cap of two
	g.Spawn(LAND + 2);
	g.Kill(LAND + 2, defs[2], 20);
	g.Step(26);
	KT1_CHECK(g.book.Ours(0) && !g.book.Ours(1) && g.book.Ours(2));   // the T2 wreck is worth least
	Game open;                                                          // no cap: all stay
	for (int i = 0; i < 3; ++i) {
		open.Spawn(LAND + i);
		open.Kill(LAND + i, T1, i * 10);
		open.Step(i * 10 + 6);
	}
	KT1_CHECK(open.book.Ours(0) && open.book.Ours(1) && open.book.Ours(2));
}

KT1_CASE("WRECK-DEF-TIMING", "death-wreck-timing: the def's death animation and sea-floor time decide the wreck, not ship_s") {
	Values v = Fixture();      // wreck_delay 0.2 s
	v.shipDelay = 15;          // the old placeholder, no longer read once a def has a size
	const auto run = [&](int def, float animS, float sinkScale) {
		Game g(30, v);
		std::vector<DefFacts> defs = Defs();
		defs[def].deathAnimS = animS;
		defs[def].sinkScale = sinkScale;
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(v);
		g.world.ground = -80;      // ten map units
		g.world.draws = {0, 0.5f};
		g.Spawn(LAND);
		return g.Kill(LAND, def, 10).wreck.at - 10;
	};
	KT1_CHECK_EQ(run(T1, 0.0f, 0.0f), 6);       // 0.2 s
	KT1_CHECK_EQ(run(T1, 2.0f, 0.0f), 60);      // after a 2 s death animation
	KT1_CHECK_EQ(run(SHIP, 0.0f, 4.0f), 648);   // at the sea floor: a wait of 1.6 s and a fall of 20 s
	KT1_CHECK_EQ(run(SHIP, 9.0f, 4.0f), 270);   // its death animation decides
	KT1_CHECK_EQ(run(SHIP, 0.0f, 0.0f), 450);   // a def with no sink time keeps ship_s
}

KT1_CASE("WRECK-SHIP-FLOOR", "the same ship leaves its wreck sooner in shallow water, and never after its death animation") {
	const auto run = [](float ground) {
		Game g(30);
		std::vector<DefFacts> defs = Defs();
		defs[SHIP].deathAnimS = 20;
		defs[SHIP].floorTouch = {10, 0.5f};
		defs[SHIP].sinkScale = 4;
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(Fixture());
		g.world.ground = ground;
		g.Spawn(LAND);
		return g.Kill(LAND, SHIP, 10).wreck.at - 10;
	};
	KT1_CHECK_EQ(run(-16), 330);    // two map units: 11 s
	KT1_CHECK_EQ(run(-80), 450);    // ten: 15 s
	KT1_CHECK_EQ(run(-320), 600);   // forty: the animation ends first
}

KT1_CASE("WRECK-DEATH-VARIANT", "the wreck waits for the death animation drawn, at its own rate; a drawn one takes nothing from the random stream") {
	const auto run = [&](int def, uint32_t choice, float rate, float ground, float landS = 0.0f) {
		Game g(30);
		std::vector<DefFacts> defs = Defs();
		defs[def].deathAnimS = 20;
		defs[def].deathVariants = DeathVariants::Parse("1:1:20:0.5:1.5 2:1:10:0.5:1.5");
		defs[def].floorTouch = {10, 0.5f};
		defs[def].naval = landS > 0;
		defs[def].deathLandS = landS;
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(Fixture());
		g.world.ground = ground;
		g.world.death.choice = choice;
		g.world.death.rate = rate;
		g.Spawn(LAND);
		const int steps = g.Kill(LAND, def, 10).wreck.at - 10;
		KT1_CHECK(g.world.drawn == 0);
		return steps;
	};
	constexpr uint32_t FIRST = 0, SECOND = 0xffffffffu;
	KT1_CHECK_EQ(run(T1, FIRST, 0.5f, 0), 600);
	KT1_CHECK_EQ(run(T1, SECOND, 0.5f, 0), 300);
	KT1_CHECK_EQ(run(T1, SECOND, 0.0f, 0), 600);      // half the rate, twice the time
	KT1_CHECK_EQ(run(SHIP, FIRST, 0.5f, -16), 330);   // two map units deep: the floor at 11 s
	KT1_CHECK_EQ(run(SHIP, FIRST, 0.0f, -16), 660);   // and at 22 s at half the rate
	KT1_CHECK_EQ(run(SHIP, SECOND, 0.5f, -16), 300);  // the shorter one ends before the floor
	KT1_CHECK_EQ(run(T1, SECOND, 0.0f, 0, 3.0f), 90);   // PARITY: URS0201_script.lua, its land clip has no variants
}

KT1_CASE("WRECK-NAVAL-CLIP", "a naval unit that also walks: its death animation decides over water and plays no part ashore") {
	// PARITY: URS0201 (T2-NAV-DEST-X), Unit.lua PlayAnimationThread and DeathThread
	const auto run = [](bool naval, float ground) {
		Game g(30);
		std::vector<DefFacts> defs = Defs();
		defs[T1].naval = naval;
		defs[T1].deathAnimS = 21.7f;
		defs[T1].sinkScale = 4;
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(Fixture());
		g.world.ground = ground;
		g.world.draws = {0, 0.5f};
		g.Spawn(LAND);
		g.world.units[LAND].sinks = g.world.ground < 0;
		return g.Kill(LAND, T1, 10).wreck.at - 10;
	};
	KT1_CHECK_EQ(run(true, -80), 651);    // the clip
	KT1_CHECK_EQ(run(true, 0), 6);        // ashore: the land delay alone
	KT1_CHECK_EQ(run(false, -80), 648);   // a hover sinks by the depth
	KT1_CHECK_EQ(run(false, 0), 651);     // and plays its clip on land
}

KT1_CASE("WRECK-LAND-CLIP", "a naval unit ashore waits for its land clip; an aircraft waits for its clip on the ground and not in flight") {
	const auto run = [](bool naval, float landS, bool airborne, bool crashing = false) {
		Game g(30);
		std::vector<DefFacts> defs = Defs();
		defs[T1].naval = naval;
		defs[T1].deathAnimS = 4.0f;
		defs[T1].deathLandS = landS;
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(Fixture());
		g.Spawn(LAND);
		g.world.units[LAND].airborne = airborne;
		g.world.units[LAND].crashing = crashing;
		return g.Kill(LAND, T1, 10).wreck.at - 10;
	};
	KT1_CHECK_EQ(run(true, 3.0f, false), 90);    // PARITY: URS0201_script.lua, 3 s ashore
	KT1_CHECK_EQ(run(false, 0.0f, false), 120);
	KT1_CHECK_EQ(run(false, 0.0f, true), 6);     // PARITY: AirUnit.lua OnKilled, it falls without its animation
	KT1_CHECK_EQ(run(false, 0.0f, false, true), 6);   // and has none left when it hits the ground
}

KT1_CASE("WRECK-BUILDING-ANIM", "a building's wreck comes with the blast after its death animation; a small one's as the animation ends") {
	const auto run = [](bool blastsAfter, float animS) {
		Game g(30);
		std::vector<DefFacts> defs = Defs();
		defs[T1].deathAnimS = animS;
		defs[T1].blastsAfterAnim = blastsAfter;
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(Fixture());
		g.Spawn(LAND);
		return g.Kill(LAND, T1, 10).wreck.at - 10;
	};
	KT1_CHECK_EQ(run(true, 5.0f), 162);    // PARITY: XSB1301: 5 s, then 0.4 s
	KT1_CHECK_EQ(run(false, 5.0f), 150);
	KT1_CHECK_EQ(run(true, 0.0f), 6);      // no animation: the land delay alone
}

KT1_CASE("WRECK-SINK-DRAWS", "two draws for a sinking hull and none for any other death; the hull asks the book for the same step") {
	const auto game = [](std::vector<float> draws) {
		auto g = std::make_unique<Game>(30);
		std::vector<DefFacts> defs = Defs();
		for (DefFacts& d : defs) d.sinkScale = 4;
		Settings s;
		s.stepsPerSecond = 30;
		g->book.Reset(s, defs, true, -1);
		g->book.SetValues(Fixture());
		g->world.ground = -80;
		g->world.draws = std::move(draws);
		g->Spawn(LAND);
		return g;
	};
	const auto low = game({0, 1}), high = game({1, 0}), land = game({});
	KT1_CHECK_EQ(low->Kill(LAND, SHIP, 10).wreck.at - 10, 555);    // 1.6 s + 16.903 s
	KT1_CHECK_EQ(high->Kill(LAND, SHIP, 10).wreck.at - 10, 838);   // 0.5 s + 1.6 s + 25.820 s
	KT1_CHECK(low->world.drawn == 2 && high->world.drawn == 2);
	KT1_CHECK_EQ(low->book.DueOf(LAND), 565);
	land->Kill(LAND, T1, 10);
	KT1_CHECK(land->world.drawn == 0 && land->book.DueOf(LAND) == 16 && land->book.DueOf(LAND + 1) == NONE);
	const auto gone = game({});
	KT1_CHECK(gone->Kill(LAND, SHIP, 10, 1.2f).outcome == Outcome::Overkill);
	KT1_CHECK(gone->world.drawn == 0 && gone->book.DueOf(LAND) == NONE);   // no wreck: the hull draws its own time
}

KT1_CASE("WRECK-FLOAT-SINKS", "recheck 02-082: a hover or floating-amphibious unit dying over water gets the ship's sea-floor delay, on land the land delay") {
	Values v = Fixture();      // wreck_delay 0.2 s
	v.shipDelay = 3;           // our own test value
	const auto run = [&](float ground) {
		Game g(30, v);
		std::vector<DefFacts> defs = Defs();
		Settings s;
		s.stepsPerSecond = 30;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(v);
		g.world.ground = ground;
		g.Spawn(LAND);
		g.world.units[LAND].sinks = ground < 0;
		return g.Kill(LAND, T1, 10).wreck.at - 10;
	};
	KT1_CHECK_EQ(run(-40.0f), 90);   // 3 s at 30 steps
	KT1_CHECK_EQ(run(0.0f), 6);      // 0.2 s
}

KT1_RATE_CASE("WRECK-HULL-LAYER", "without a death animation the hull goes on the step its wreck comes: ashore, in the shallows, on the sea floor and sinking") {
	// PARITY: Unit.lua:1980-1987 ShallSink, 2016-2047 DeathThread: only a hull on the Water or Sub layer waits to sink
	struct Place { const char* layer; float y, ground; };     // elmos
	const int sps = testCase.StepsPerSecond();
	for (const Place& place : {Place{"land", 0, 0}, Place{"land", -4, -4}, Place{"land", -0.4f, -0.4f},
			Place{"seabed", -80, -80}, Place{"water", 0, -80}}) {
		const Values v = Fixture();      // wreck_delay 0.2 s
		Game g(sps, v);
		std::vector<DefFacts> defs = Defs();
		defs[T1].sinkScale = 4;
		Settings s;
		s.stepsPerSecond = sps;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(v);
		g.world.ground = place.ground;
		g.world.draws = {0.5f, 0.5f};
		g.Spawn(LAND, 1, place.y);
		const bool sinks = Timing::Sinks(place.layer);
		g.world.units[LAND].sinks = sinks;
		const int wreck = g.Kill(LAND, T1, 10).wreck.at - 10;
		const float sea = Timing::SinkSeconds(4, Timing::SinkDepth(place.y, place.ground), 0.5f, 0.5f);
		KT1_CHECK_EQ(Timing::Steps(Timing::HullSeconds(sinks, v.delay, sea, 0), sps), wreck);
		KT1_CHECK_EQ(wreck > sps, sinks);
	}
}

KT1_RATE_CASE("WRECK-PLANE-SINKS", "a plane shot down over water leaves its wreck when its hull reaches the sea floor, ashore after the death delay") {
	// PARITY: lua/sim/units/AirUnit.lua:122-155, Unit.lua:2031-2041: no death animation, so the made-up sinking, then the wreck
	const int sps = testCase.StepsPerSecond();
	const auto run = [&](std::string_view layer, float ground, bool airborne) {
		Game g(sps, Fixture());
		std::vector<DefFacts> defs = Defs();
		defs[T1].sinkScale = 1;
		defs[T1].deathAnimS = 30;      // PARITY: AirUnit.lua OnKilled: it falls without its animation
		Settings s;
		s.stepsPerSecond = sps;
		g.book.Reset(s, defs, true, -1);
		g.book.SetValues(Fixture());
		g.world.ground = ground;
		g.world.draws = {0.5f, 0.5f};
		g.Spawn(LAND);
		UnitFacts& u = g.world.units[LAND];
		u.crashing = !airborne;
		u.airborne = airborne;
		u.sinks = Timing::Sinks(layer);
		u.wet = Timing::Wet(layer);
		const Wreck w = g.Kill(LAND, T1, 10).wreck;
		return std::pair<int, float>(w.at - 10, w.metal);
	};
	const int land = Timing::Steps(0.2f, sps);     // Fixture's wreck_delay
	KT1_CHECK(run("land", 0, false) == std::pair(land, 80.0f));
	KT1_CHECK(run("air", -80, true) == std::pair(land, 80.0f));     // destroyed in the air: no fall, no sinking (02-112)
	const auto [at, metal] = run("water", -80, false);
	KT1_CHECK_EQ(at, Timing::Steps(Timing::SinkSeconds(1, Timing::SinkDepth(0, -80), 0.5f, 0.5f), sps));
	KT1_CHECK(at > 10 * sps / 2 && Near(metal, 40));
}

KT1_CASE("WRECK-UNFINISHED", "ECO-009 R1: a structure or an experimental leaves a wreck only when complete, any other unit from half built") {
	// PARITY: Unit.lua CreateWreckage (none under 0.5; none under 1 for EXPERIMENTAL and STRUCTURE)
	const auto dies = [](int def, float built) {
		Game g;
		g.Spawn(LAND, built);
		return g.Kill(LAND, def, 0).outcome;
	};
	for (const int def : {T1, STRUCTURE, GIANT}) KT1_CHECK(dies(def, 0.49f) == Outcome::HalfBuilt);
	for (const float built : {0.5f, 0.99f}) {
		KT1_CHECK(dies(T1, built) == Outcome::Pending);
		KT1_CHECK(dies(STRUCTURE, built) == Outcome::UnfinishedStructure);
		KT1_CHECK(dies(GIANT, built) == Outcome::UnfinishedGiant);
	}
	for (const int def : {T1, STRUCTURE, GIANT}) KT1_CHECK(dies(def, 1.0f) == Outcome::Pending);
}

KT1_CASE("SHARE-4-REFUND", "an unfinished unit no army has room for leaves cost x progress in metal when more than half built, structures and giants too") {
	const auto dies = [](int def, float progress, bool inFactory = false, float ground = 0) {
		Game g;
		g.world.ground = ground;
		g.Spawn(LAND, progress, ground);
		g.book.MarkRefund(LAND);
		Death death;
		death.inFactory = inFactory;
		return g.Kill(LAND, def, 0, 0, death);
	};
	for (const int def : {T1, T2, STRUCTURE, GIANT}) {
		const Result r = dies(def, 0.75f);
		KT1_CHECK(r.outcome == Outcome::Pending && Near(r.wreck.metal, 75) && Near(r.wreck.energy, 0));
	}
	KT1_CHECK(Near(dies(STRUCTURE, 0.75f, false, -40).wreck.metal, 75));                 // no water loss
	KT1_CHECK(dies(STRUCTURE, 0.5f).outcome == Outcome::HalfBuilt && dies(T1, 0.5f).outcome == Outcome::HalfBuilt);
	KT1_CHECK(dies(T1, 0.75f, true).outcome == Outcome::UnfinishedStructure);           // in its factory
	KT1_CHECK(dies(NOLEAVE, 0.75f).outcome == Outcome::LeavesFalse);
	KT1_CHECK(Near(dies(T1, 1).wreck.metal, 80) && Near(dies(T1, 1).wreck.energy, 100));   // a finished one: the usual wreck
	Game g;                                                                               // the mark ends with the death
	g.Spawn(LAND, 0.75f);
	g.book.MarkRefund(LAND);
	KT1_CHECK(g.Kill(LAND, STRUCTURE, 0).outcome == Outcome::Pending);
	g.Spawn(LAND, 0.75f);
	KT1_CHECK(g.Kill(LAND, STRUCTURE, 1).outcome == Outcome::UnfinishedStructure);
}
