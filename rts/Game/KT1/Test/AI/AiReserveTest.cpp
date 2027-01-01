/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases (LUA-FREE family AI): BLD-005 v3, the per-team build reserves a queued build leaves behind.

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::AI;
namespace P = KT1::Core::Placement;

struct U { int def = 1, team = 0; Vec pos; bool built = true; bool dead = false; int commands = 0; };
struct Given { int unit, cmd; std::vector<float> params; int opts; };

class Fake final : public World {
public:
	int frame = 0;
	std::map<int, U> units;
	std::vector<Given> given;
	std::vector<Event> events;

	int Frame() override { return frame; }
	bool coast = false;
	float Height(float x, float) override { return coast && x >= 2400 ? -10 : 10; }
	int DefOf(int u) override { const auto it = units.find(u); return it != units.end() ? it->second.def : NONE; }
	bool Dead(int u) override { const auto it = units.find(u); return it != units.end() && it->second.dead; }
	int TeamOf(int u) override { return units[u].team; }
	Vec Position(int u) override { return units[u].pos; }
	bool BeingBuilt(int u) override { return !units[u].built; }
	float BuildProgress(int u) override { return units[u].built ? 1.0f : 0.5f; }
	std::vector<int> TeamUnits(int team) override {
		std::vector<int> out;
		for (const auto& [id, u] : units) if (u.team == team) out.push_back(id);
		return out;
	}
	std::vector<int> AllUnits() override {
		std::vector<int> out;
		for (const auto& [id, u] : units) out.push_back(id);
		return out;
	}
	std::vector<int> UnitsIn(float x, float z, float r, int team) override {
		std::vector<int> out;
		for (const auto& [id, u] : units)
			if ((team == NONE || u.team == team) && std::hypot(u.pos.x - x, u.pos.z - z) <= r) out.push_back(id);
		return out;
	}
	int CommandCount(int u) override { return units.count(u) != 0 ? units[u].commands : NONE; }
	bool FirstCommand(int u, Order& out) override {
		for (auto it = given.rbegin(); it != given.rend(); ++it) {
			if (it->unit != u) continue;
			if (it->cmd >= 0) return false;   // the latest order is not a build
			out = {it->cmd, false, 0};
			return true;
		}
		return false;
	}
	int FactoryCommandCount(int) override { return 0; }
	int Building(int) override { return NONE; }
	int Transporter(int) override { return NONE; }
	float Speed(int) override { return 1; }
	bool ScriptMoved(int) override { return false; }
	bool InLos(int, int) override { return true; }
	Sight Seen(int, int) override { return Sight::NoTable; }
	std::string SightName(int, int) override { return "nil"; }
	std::vector<MemoryRecord> Memory(int) override { return {}; }
	bool TestBuild(int, const Vec&) override { return true; }
	Vec BuildPos(int, const Vec& p) override { return p; }
	bool PlacementRefuses(int, const Vec&, int) override { return false; }
	bool RequestPath(const std::string&, const Vec& a, const Vec& b, float, std::vector<Vec>& out) override {
		out = {a, b};
		return true;
	}
	bool CanStand(int, const Vec&) override { return true; }
	Store Mass(int) override { return {100, 100, 5, 1}; }
	Store Energy(int) override { return {100, 100, 5, 1}; }
	float Income(int, bool) override { return 5; }
	int UnitLimit(int) override { return 500; }
	int AllyOf(int team) override { return team; }
	bool Allied(int a, int b) override { return a == b; }
	std::vector<int> Teams() override { return {0, 1}; }
	int Gaia() override { return 9; }
	std::string Side(int) override { return "x"; }
	Vec StartPos(int team) override { return team == 0 ? Vec{1000, 0, 1000} : Vec{3000, 0, 3000}; }
	bool GivenStart(int, float&, float&) override { return false; }
	int Random(int) override { return 1; }
	float Exp(float x) override { return std::exp(x); }
	float Cos(float x) override { return std::cos(x); }
	float Sin(float x) override { return std::sin(x); }
	bool Give(int u, int cmd, const std::vector<float>& p, int opts) override { given.push_back({u, cmd, p, opts}); return true; }
	void AddExtra(int, float, float) override {}
	void SelectLoad(int, const std::vector<int>&, std::vector<int>&, std::vector<int>&) override {}
	float SiloStore(int) override { return -1; }
	std::vector<int> UpgradeTasks() override { return {}; }
	bool Upgrading(int) override { return false; }
	std::string Dropped(int) override { return "nil"; }
	void Emit(const Event& e) override { events.push_back(e); }
	void Log(const std::string&) override {}
};

Def MakeDef(const char* code, Kind kind, bool moves) {
	Def d;
	d.known = d.hasCode = true;
	d.code = d.name = code;
	d.kind = kind;
	d.size = 16;
	d.canMove = moves;
	d.speed = 60;
	if (moves) d.move = "tank";
	return d;
}

// defs: 2 commander (builds the generator), 3 generator
Config MakeConfig() {
	Config c;
	c.mapX = c.mapZ = 4096;
	c.defs.resize(4);
	c.defs[1] = MakeDef("X-LAND-TANK-1", Kind::Land, true);
	c.defs[2] = MakeDef("X-CU", Kind::Other, true);
	c.defs[2].kind = Kind::Cu;
	c.defs[2].options = {3};
	c.defs[3] = MakeDef("X-PGEN-1", Kind::Gen, false);
	Values& v = c.values;
	v.open_delay = 0;
	v.engineer_retask = 1;
	v.stall_after = 0;
	v.cap_margin = 5;
	v.scan_every = 1;
	return c;
}

std::vector<const Given*> Builds(const Fake& w, int cmd) {
	std::vector<const Given*> out;
	for (const Given& g : w.given) if (g.cmd == cmd) out.push_back(&g);
	return out;
}
} // namespace

KT1_CASE("AI-TECH-BUILDERS", "14-070/075: fill the opening cap and only add a specialist when its factory exists") {
	for (const int tier : {1, 2, 3}) for (const bool full : {false, true}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		auto& c = b.config;
		c.defs.resize(10);
		c.values.engineer_cap = 4;
		for (int i = 1; i <= 3; ++i) {
			Def& plant = c.defs[i + 3];
			Def& eng = c.defs[i + 6];
			plant = MakeDef("X-FAC-LAND-A", Kind::FacLand, false);
			eng = MakeDef("X-ENG-A", Kind::Engineer, true);
			plant.tier = eng.tier = static_cast<float>(i);
			plant.options = {i + 6};
			if (i < 3) eng.options = {i + 4};
		}
		b.UseConfig();
		b.state.started = true;
		auto& t = b.state.teams[0];
		w.units[5] = {tier + 3, 0, {1000, 0, 1000}};
		w.units[6] = w.units[7] = {7, 0, {1050, 0, 1050}};
		if (tier == 3) w.units[8] = {8, 0, {1100, 0, 1100}};
		if (full) {
			w.units[9] = {7, 0, {1100, 0, 1120}};
			w.units[10] = {7, 0, {1100, 0, 1140}};
		}
		t.nextPoll[5] = 0;
		w.frame = 301;
		b.GameFrame(w.frame);
		KT1_CHECK(Builds(w, -(tier + 6)).size() == (full && tier == 1 ? 0u : 1u));
	}
}

KT1_CASE("AI-TECH-LADDER", "14-075: gate factories on an available economy upgrade and on fielded units") {
	Counts army;
	KT1_CHECK(army.CanAdvance(2));
	army.extractorCanUpgrade = true;
	KT1_CHECK(!army.CanAdvance(2));
	army.tech.eco2 = 1;
	KT1_CHECK(army.CanAdvance(2) && !army.CanAdvance(3));
	army.tech.units2 = 1;
	KT1_CHECK(army.CanAdvance(3));
}

KT1_CASE("AI-TECH-PROJECT", "14-075: two builders share one project only after the first tier-three unit completes") {
	for (const bool finished : {false, true}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		auto& c = b.config;
		c.defs.resize(9);
		c.defs[4] = MakeDef("T3-ENG-A", Kind::Engineer, true);
		c.defs[4].options = {5};
		c.defs[5] = MakeDef("T4-LAND-MEGA-A", Kind::Land, true);
		c.defs[6] = MakeDef("T3-FAC-LAND-A", Kind::FacLand, false);
		c.defs[7] = MakeDef("T2-MEX-A", Kind::Mex, false);
		c.defs[8] = MakeDef("T3-LAND-TANK-A", Kind::Land, true);
		c.defs[4].tier = c.defs[6].tier = c.defs[8].tier = 3;
		c.defs[5].tier = 4;
		c.defs[7].tier = 2;
		b.UseConfig();
		b.state.started = true;
		auto& t = b.state.teams[0];
		t.sx = t.sz = t.rx = t.rz = 1000;
		w.units[5] = w.units[6] = {4, 0, {1000, 0, 1000}};
		w.units[7] = {6, 0, {1100, 0, 1100}};
		w.units[8] = {7, 0, {1200, 0, 1200}};
		w.units[9] = {8, 0, {1300, 0, 1300}, finished};
		t.retask[5] = t.retask[6] = 0;
		w.frame = 301;
		b.GameFrame(w.frame);
		KT1_CHECK(Builds(w, -5).size() == (finished ? 1u : 0u));
	}
}

KT1_CASE("AI-STAGING-PAD", "14-068: engineers reserve one staging pad per completed air base, at most two") {
	for (int n : {0, 1, 2, 3, 4}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		auto& c = b.config;
		c.defs.resize(7);
		c.defs[4] = MakeDef("T1-ENG-A", Kind::Engineer, true);
		c.defs[4].options = {5};
		c.defs[5] = MakeDef("T1-AIRPAD-A", Kind::AirPad, false);
		c.defs[6] = MakeDef("T1-FAC-AIR-A", Kind::FacAir, false);
		c.values.eff_window = 10;
		c.values.strike_at = 1000;
		c.values.store_after_fac = n == 4 ? 5 : 1;  // last case remains in the opening
		b.UseConfig();
		b.state.started = true;
		auto& team = b.state.teams[0];
		for (int i = 0; i < 4; ++i) {
			w.units[i] = {6, 0, {600 + 700.0f * static_cast<float>(i), 0, 1000}, i < n};
			w.units[10 + i] = {4, 0, {1000, 0, 1000}};
			team.retask[10 + i] = 0;
		}
		w.frame = 301;
		b.GameFrame(w.frame);
		const auto pads = Builds(w, -5);
		KT1_CHECK(static_cast<int>(pads.size()) == (n == 4 ? 0 : (n > 2 ? 2 : n)));
	}
}

KT1_CASE("AI-RESOURCE-EXPANSION", "14-072: a zero land base limit still permits engineers to claim distant resources") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	auto& c = b.config;
	c.defs.resize(6);
	c.defs[4] = MakeDef("X-ENG-1", Kind::Engineer, true);
	c.defs[4].options = {5};
	c.defs[5] = MakeDef("X-MEX-1", Kind::Mex, false);
	c.defs[5].kind = Kind::Mex;
	c.points = {{1010, 1000, 1, 1}, {1700, 1700, 1, 1}, {1900, 1950, 1, 1}};
	c.lobby.land = 0;
	c.values.expanders_max = 2;
	c.values.expand_income = 1;
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.sx = t.sz = 1000;
	w.units[3] = {3, 0, {900, 0, 900}};
	for (int u : {5, 6}) {
		w.units[u] = {4, 0, {1000, 0, 1000}};
		t.retask[u] = 0;
	}
	w.frame = 301;
	b.GameFrame(w.frame);
	const auto builds = Builds(w, -5);
	KT1_CHECK(builds.size() == 2 && t.expanders.size() == 2);
	if (builds.size() == 2) {
		KT1_CHECK(builds[0]->params[0] >= 1700 && builds[1]->params[0] >= 1700);
		KT1_CHECK(builds[0]->params[0] != builds[1]->params[0]);
	}
}

KT1_CASE("AI-BASE-AREAS", "15-038: nearby factories share an area and the cap only prevents new sites") {
	BaseAreas bases;
	KT1_CHECK(!bases.Allows(0, 0, 0));
	bases.Add(1000, 1000);
	bases.Add(1000 + EXPAND, 1000);
	KT1_CHECK(bases.sites.size() == 1 && bases.Allows(1, 1000, 1000));
	KT1_CHECK(!bases.Allows(1, 1500, 1000) && bases.Allows(2, 1500, 1000));
	bases.Add(1500, 1000);
	KT1_CHECK(!bases.Allows(2, 2000, 1000) && bases.Allows(UNLIMITED, 2000, 1000));
}

KT1_CASE("AI-BASE-LIMIT", "15-038: a remote engineer uses the factory budget locally only while a base is allowed") {
	for (const bool coast : {false, true}) {
		for (const int limit : {0, 1, 2, UNLIMITED}) {
			Fake w;
			w.coast = coast;
			Brain b(w);
			b.config = MakeConfig();
			auto& c = b.config;
			c.defs.resize(8);
			c.defs[4] = MakeDef("X-ENG-1", Kind::Engineer, true);
			c.defs[4].options = {5, 6};
			c.defs[5] = MakeDef("X-FAC-LAND-1", Kind::FacLand, false);
			c.defs[6] = MakeDef("X-FAC-NAV-1", Kind::FacNav, false);
			c.defs[7] = MakeDef("X-MEX-1", Kind::Mex, false);
			c.defs[7].kind = Kind::Mex;
			c.values.max_factories = 5;
			c.values.air_factory_as = 3;
			c.values.factory_every = 1;
			c.values.naval_after = 1;
			c.lobby.land = coast ? 0 : limit;
			c.lobby.naval = coast ? limit : 0;
			b.UseConfig();
			b.state.started = true;
			auto& team = b.state.teams[0];
			team.sx = team.sz = 1000;
			team.hasWater = team.waterLine = coast;
			w.units[5] = {4, 0, {2400, 0, 1000}};
			w.units[6] = {5, 0, {1000, 0, 1000}};
			if (coast) w.units[7] = {6, 0, {2400, 0, 2000}};
			for (int i = 0; i < 4; ++i) w.units[8 + i] = {7, 0, {2100.0f + 50 * static_cast<float>(i), 0, 1000}};
			w.frame = 301;
			team.retask[5] = 0;
			b.GameFrame(w.frame);
			const bool remote = limit == UNLIMITED || limit > (coast ? 1 : 0);
			const auto sites = Builds(w, coast && remote ? -6 : -5);
			KT1_CHECK(sites.size() == 1);
			if (!sites.empty()) KT1_CHECK((sites.front()->params[0] >= 2000) == remote);
		}
	}
}

KT1_CASE("AI-RESERVE-OVERLAP", "BLD-005 v3: a queued build reserves its cell; a second builder takes another spot") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}};
	w.units[6] = {2, 0, {1000, 0, 1000}};
	b.GameFrame(0);
	const auto builds = Builds(w, -3);
	KT1_CHECK_EQ(builds.size(), 2u);
	if (builds.size() != 2u) return;
	const P::Rect one = P::Around(builds[0]->params[0], builds[0]->params[2], {8, 8});
	const P::Rect two = P::Around(builds[1]->params[0], builds[1]->params[2], {8, 8});
	KT1_CHECK(builds[0]->params[0] != builds[1]->params[0] || builds[0]->params[2] != builds[1]->params[2]);
	KT1_CHECK(!P::Overlap(one, two));
	KT1_CHECK_EQ(b.state.teams[0].reserves.size(), 2u);
	bool five = false, six = false;
	for (const auto& e : b.state.teams[0].reserves) {
		five = five || e.second.unit == 5;
		six = six || e.second.unit == 6;
	}
	KT1_CHECK(five && six);
}

KT1_CASE("AI-RESERVE-STALE", "BLD-005 v3: a dead builder's reservation is pruned and its cell is taken again") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}};
	b.GameFrame(0);
	const auto first = Builds(w, -3);
	KT1_CHECK_EQ(first.size(), 1u);
	KT1_CHECK_EQ(b.state.teams[0].reserves.size(), 1u);
	if (first.size() != 1u) return;
	const float x = first[0]->params[0], z = first[0]->params[2];
	w.units[5].dead = true;
	w.units[6] = {2, 0, {1000, 0, 1000}};
	b.UnitFinished(6, 2, 0);
	w.frame = 1;
	b.GameFrame(1);
	const auto builds = Builds(w, -3);
	KT1_CHECK_EQ(builds.size(), 2u);
	KT1_CHECK_EQ(builds.size() >= 2u ? builds[1]->unit : NONE, 6);
	KT1_CHECK(builds.size() >= 2u && builds[1]->params[0] == x && builds[1]->params[2] == z);
	KT1_CHECK_EQ(b.state.teams[0].reserves.size(), 1u);
	KT1_CHECK(!b.state.teams[0].reserves.empty() && b.state.teams[0].reserves.begin()->second.unit == 6);
}

KT1_CASE("AI-RESERVE-TOUCHING", "BLD-005 v3: the ring-1 spot touches the reserved rectangle at a corner and is accepted") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.values.structure_gap = 0;   // step 16: the first spot of the next ring touches
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}};
	w.units[6] = {2, 0, {1000, 0, 1000}};
	b.GameFrame(0);
	const auto builds = Builds(w, -3);
	KT1_CHECK_EQ(builds.size(), 2u);
	if (builds.size() != 2u) return;
	KT1_CHECK_EQ(builds[1]->params[0], builds[0]->params[0] - 16.0f);
	KT1_CHECK_EQ(builds[1]->params[2], builds[0]->params[2] - 16.0f);
	const P::Rect one = P::Around(builds[0]->params[0], builds[0]->params[2], {8, 8});
	const P::Rect two = P::Around(builds[1]->params[0], builds[1]->params[2], {8, 8});
	KT1_CHECK(!P::Overlap(one, two));
	KT1_CHECK(std::fabs(one.x1 - two.x2) < 1e-3f && std::fabs(one.z1 - two.z2) < 1e-3f);
}
