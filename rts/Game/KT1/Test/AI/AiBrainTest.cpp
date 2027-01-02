/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases (LUA-FREE family AI): ai_kardashev.lua's rules in a small world.

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/AI/AiConfigData.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

namespace {
using namespace KT1::Core::AI;

struct U { int def = 1, team = 0; Vec pos; bool built = true; int commands = 0; };
struct Given { int unit, cmd; std::vector<float> params; int opts; };

class Fake final : public World {
public:
	int frame = 0;
	std::map<int, U> units;
	std::vector<Given> given;
	std::vector<Event> events;
	std::vector<MemoryRecord> memory;
	std::vector<Salvage> salvage;
	float salvageRadius = 0;
	std::vector<Salvage> SalvageNear(int, float radius) override { salvageRadius = radius; return salvage; }
	int paths = 0, draws = 0;

	int Frame() override { return frame; }
	float Height(float, float) override { return 10; }
	int DefOf(int u) override { const auto it = units.find(u); return it != units.end() ? it->second.def : NONE; }
	bool Dead(int) override { return false; }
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
	std::vector<int> down;   // the submersibles ordered down
	bool Submerged(int u) override { return std::find(down.begin(), down.end(), u) != down.end(); }
	int CommandCount(int u) override { return units.count(u) != 0 ? units[u].commands : NONE; }
	int paused = NONE;
	std::map<int, Order> fronts;
	bool FirstCommand(int u, Order& out) override {
		if (const auto it = fronts.find(u); it != fronts.end()) { out = it->second; return true; }
		if (u != paused) return false;
		out.id = CMD_WAIT;
		return true;
	}
	std::map<int, Order> behind;   // the order behind the engine's own work
	bool FirstGiven(int u, Order& out) override {
		if (const auto it = behind.find(u); it != behind.end()) { out = it->second; return true; }
		return FirstCommand(u, out);
	}
	int stopped = NONE;   // a factory received in the middle of its work
	bool Paused(int u) override { return u == stopped; }
	std::vector<int> barred;   // defs without their main factory
	bool Barred(int def, int) override { return std::find(barred.begin(), barred.end(), def) != barred.end(); }
	int FactoryCommandCount(int) override { return 0; }
	int Building(int u) override { return u == stopped ? 1 : NONE; }
	int passenger = NONE;
	int injured = NONE, hidden = NONE;
	float HealthShare(int unit) override { return unit == injured ? 0.5f : 1.0f; }
	int Transporter(int u) override { return u == passenger ? 9 : NONE; }
	float Speed(int) override { return 1; }
	bool ScriptMoved(int) override { return false; }
	bool InLos(int id, int) override { return id != hidden; }
	Sight Seen(int, int) override { return Sight::NoTable; }
	std::string SightName(int, int) override { return "nil"; }
	std::vector<MemoryRecord> Memory(int) override { return memory; }
	int locked = NONE;
	bool SuiteAllows(int, int def) override { return def != locked; }
	bool TestBuild(int, const Vec&) override { return true; }
	Vec BuildPos(int, const Vec& p) override { return p; }
	bool PlacementRefuses(int, const Vec&, int) override { return false; }
	bool RequestPath(const std::string&, const Vec& a, const Vec& b, float, std::vector<Vec>& out) override {
		++paths;
		out = {a, b};
		return true;
	}
	bool CanStand(int, const Vec&) override { return true; }
	bool blockedHome = false;
	bool CanStop(int, const Vec& p) override { return !blockedHome || p.x != 1000 || p.z != 1000; }
	float massStock = 100, energyStock = 100;
	int upgrading = NONE;
	Store Mass(int) override { return {massStock, massStock > 100 ? massStock : 100, 5, 1}; }
	Store Energy(int) override { return {energyStock, 100, 5, 1}; }
	float Income(int, bool) override { return 5; }
	int UnitLimit(int) override { return 500; }
	bool shared = false;
	int AllyOf(int team) override { return shared ? 0 : team; }
	bool Allied(int a, int b) override { return a == b; }
	std::vector<int> Teams() override { return {0, 1}; }
	int Gaia() override { return 9; }
	std::string Side(int) override { return "x"; }
	Vec StartPos(int team) override { return team == 0 ? Vec{1000, 0, 1000} : Vec{3000, 0, 3000}; }
	bool starts = false;
	bool GivenStart(int team, float& x, float& z) override {
		if (starts) x = z = team == 0 ? 800.0f : 3200.0f;
		return starts;
	}
	int Random(int) override { ++draws; return 1; }
	float Exp(float x) override { return std::exp(x); }
	float Cos(float x) override { return std::cos(x); }
	float Sin(float x) override { return std::sin(x); }
	bool Give(int u, int cmd, const std::vector<float>& p, int opts) override {
		given.push_back({u, cmd, p, opts});
		if (cmd == CMD_LOAD_UNITS && loadAll) ++units[u].commands;
		if (cmd == CMD_FIGHT && units.count(u) != 0) units[u].commands = 1;   // a move order is queued until the test says it is over
		return true;
	}
	float rate = 1, extraMass = 0, extraEnergy = 0;
	void AddExtra(int, float mass, float energy) override { extraMass += mass; extraEnergy += energy; }
	void SetBuildRate(int, float k) override { rate *= k; }
	bool loadAll = false;
	void SelectLoad(int, const std::vector<int>& ids, std::vector<int>& taken, std::vector<int>&) override {
		if (loadAll) taken = ids;
	}
	float SiloStore(int) override { return -1; }
	std::vector<int> UpgradeTasks() override { return {}; }
	bool Upgrading(int u) override { return upgrading == u; }
	std::string Dropped(int) override { return "nil"; }
	void Emit(const Event& e) override { events.push_back(e); }
	void Log(const std::string&) override {}
	bool Had(const char* kind) const {
		for (const Event& e : events) if (e.kind == kind) return true;
		return false;
	}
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

// defs: 1 tank, 2 commander, 3 generator, 4 tank of another move class
Config MakeConfig() {
	Config c;
	c.mapX = c.mapZ = 4096;
	c.defs.resize(5);
	c.defs[1] = MakeDef("X-LAND-TANK-1", Kind::Land, true);
	c.defs[2] = MakeDef("X-CU", Kind::Other, true);
	c.defs[2].kind = Kind::Cu;
	c.defs[2].options = {3};
	c.defs[3] = MakeDef("X-PGEN-1", Kind::Gen, false);
	c.defs[4] = MakeDef("X-LAND-TANK-1", Kind::Land, true);
	Values& v = c.values;
	v.path_queries = 1;
	v.path_budget = 1;
	v.path_cell = 64;
	v.path_ttl = 60;
	v.path_cache_max = 10;
	v.path_candidates = 3;
	v.path_reach_slack = 64;
	v.path_stage_margin = 1;
	v.first_attack_size = 2;
	v.wave_max = 10;
	v.wave_growth = 1;
	v.staging_share = 0.5f;
	v.staging_wait = 5;
	v.carry_detour = 2;
	v.joint_naval_min = 2;
	v.naval_reach = 10;
	v.naval_depth = 1;
	v.water_line_share = 0.5f;
	v.income_bonus = 1;
	v.scan_every = 1;
	v.factory_retry = 1;
	v.engineer_retask = 1;
	v.carry_min = 100;
	v.cap_margin = 5;
	v.defence_units = 4;
	v.defence_ratio = 1;
	v.defence_pull = 200;
	v.defence_reach = 50;
	v.defence_hold = 10;
	return c;
}
} // namespace

KT1_CASE("AI-TEMPLATE-SIDE", "DS-000140 a team's lowercase side name finds its faction's template") {
	Config c = MakeConfig();
	for (const char* side : {"Human", "Arachnid", "The Grey", "Hadean"}) c.templates[SideKey(side)].hasNaval = true;
	for (const char* side : {"human", "arachnid", "the grey", "hadean", "Human", "The Grey"}) KT1_CHECK(c.TemplateOf(side) != nullptr);
	KT1_CHECK(c.TemplateOf("human") != c.TemplateOf("hadean"));
	KT1_CHECK(c.TemplateOf("") == nullptr && c.TemplateOf("gaia") == nullptr);
}

KT1_CASE("AI-FIELD-START", "14-001 explicit modes reach AI units only and do not override a transfer") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[3].fields = UnitFields::Read("hold_fire", "0", 0, true);
	b.UseConfig();
	b.state.started = true;
	b.state.teams[0].team = 0;
	w.units[6] = {3, 1, {}};
	b.UnitFinished(6, 3, 1);
	w.units[6].team = 0;
	b.UnitGiven(6, 3, 0, 1);
	KT1_CHECK(w.given.empty());
	w.units[7] = {3, 0, {}};
	b.UnitFinished(7, 3, 0);
	KT1_CHECK(w.given.size() == 2);
	if (w.given.size() == 2) {
		KT1_CHECK(w.given[0].cmd == KT1::Core::Orders::CUSTOM_FIRE_STATE && w.given[0].params[0] == 0);
		KT1_CHECK(w.given[1].cmd == KT1::Core::Orders::CUSTOM_AUTO_SURFACE && w.given[1].params[0] == 0);
	}
}

KT1_CASE("AI-CDR-WITHDRAW", "14-050 a hurt idle commander withdraws only from a visible swarm and stops outside cover") {
	for (int hidden : {NONE, 13}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		b.config.defs.push_back(MakeDef("T1-PD-A", Kind::Pd, false));
		b.UseConfig();
		b.state.started = true;
		auto& t = b.state.teams[0];
		t.team = 0;
		t.sx = t.sz = 1000;
		t.firstOrder = true;
		w.units[5] = {2, 0, {1400, 0, 1000}};
		w.units[6] = {5, 0, {1200, 0, 1000}};
		w.units[7] = {5, 0, {1260, 0, 1000}, false};
		for (int id = 10; id <= 13; ++id) w.units[id] = {1, 1, {1450, 0, 1000}};
		w.injured = 5;
		w.hidden = hidden;
		t.retask[5] = 0;
		w.frame = 301;
		b.GameFrame(w.frame);
		KT1_CHECK(w.given.size() == 1 && w.given[0].cmd == CMD_MOVE);
		if (w.given.empty()) continue;
		KT1_CHECK_EQ(w.given[0].params[0], hidden == NONE ? 1224.0f : 1000.0f);
	}
}

KT1_CASE("AI-HOME-OCCUPIED", "14-050 an occupied starting position returns the commander to the near side") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.sx = t.sz = 1000;
	t.firstOrder = true;
	w.units[5] = {2, 0, {1500, 0, 1000}};
	w.blockedHome = true;
	t.retask[5] = 0;
	w.frame = 301;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 1);
	if (w.given.empty()) return;
	const auto& g = w.given.front();
	KT1_CHECK(g.cmd == CMD_MOVE && g.params.size() == 3 && g.params[0] == 1000 + 4 * MU && g.params[2] == 1000);
}

KT1_CASE("AI-RETURN-HOME", "14-050: idle commander walks home only outside forty map units and resumes work") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.sx = t.sz = 1000;
	t.firstOrder = true;
	w.units[5] = {2, 0, {1001 + 40 * MU, 0, 1000}};
	w.frame = 301;
	t.retask[5] = 0;
	w.upgrading = 5;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.empty());
	w.upgrading = NONE;
	t.retask[5] = 0;
	b.GameFrame(++w.frame);
	KT1_CHECK(w.given.size() == 1 && w.given.front().cmd == CMD_MOVE && w.given.front().params[0] == 1000);
	w.units[5].pos.x = 1000 + 40 * MU;
	b.UnitIdle(5, 2, 0);
	w.frame += b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 2 && w.given.back().cmd == -3);
}

KT1_CASE("AI-SALVAGE", "14-052: choose nearby unclaimed salvage before assistance and respect low energy") {
	for (int stock : {0, 1, 2}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		b.config.defs[4] = MakeDef("T1-ENG-A", Kind::Engineer, true);
		b.config.defs.push_back(MakeDef("T1-FAC-LAND-A", Kind::FacLand, false));
		b.UseConfig();
		b.state.started = true;
		auto& t = b.state.teams[0];
		w.units[6] = w.units[7] = {4, 0, {1000, 0, 1000}};
		w.units[8] = {5, 0, {1100, 0, 1100}};
		w.energyStock = stock == 0 ? 35 : 100;
		w.massStock = stock == 1 ? 35 : 100;
		w.salvage = {{101, 1040, 1000, 80, 60}, {102, 1020, 1000, 25, 0}, {103, 1010, 1000, 5, 0}};
		t.retask[6] = t.retask[7] = 0;
		w.frame = 301;
		b.GameFrame(w.frame);
		KT1_CHECK(w.given.size() == 2);
		if (w.given.size() != 2) continue;
		if (stock == 2) {
			KT1_CHECK(w.given[0].cmd == CMD_GUARD && w.given[1].cmd == CMD_GUARD);
		} else {
			KT1_CHECK(w.given[0].cmd == CMD_RECLAIM && t.jobs.at(6).target == (stock == 0 ? 101 : 102));
			KT1_CHECK(stock == 0 ? w.given[1].cmd == CMD_GUARD : t.jobs.at(7).target == 101);
		}
	}
}

KT1_CASE("AI-DS187-SALVAGE-REACH", "DS-000187, 14-052: the salvage reach is 256 map units (2048 elmos), in the search and in the pick") {
	for (const bool inside : {true, false}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		b.config.defs[4] = MakeDef("T1-ENG-A", Kind::Engineer, true);
		b.UseConfig();
		b.state.started = true;
		auto& t = b.state.teams[0];
		w.units[6] = {4, 0, {1000, 0, 1000}};
		w.massStock = 35;
		w.salvage = {{101, inside ? 3040.0f : 3056.0f, 1000, 80, 60}};   // 2040 and 2056 elmos away
		t.retask[6] = 0;
		w.frame = 301;
		b.GameFrame(w.frame);
		KT1_CHECK_EQ(w.salvageRadius, 2048.0f);
		const bool reclaims = std::any_of(w.given.begin(), w.given.end(), [](const Given& g) { return g.cmd == CMD_RECLAIM; });
		KT1_CHECK(reclaims == inside);
	}
}

KT1_CASE("AI-CARRIED-ENGINEER", "14-052 a carried engineer cannot reserve salvage or interrupt another engineer's work") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T1-ENG-A", Kind::Engineer, true);
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	w.units[6] = w.units[7] = {4, 0, {1000, 0, 1000}};
	w.passenger = 6;
	w.massStock = 35;
	w.salvage = {{101, 1040, 1000, 80, 60}};
	t.retask[6] = t.retask[7] = 0;
	w.frame = 301;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 1 && w.given[0].unit == 7 && w.given[0].cmd == CMD_RECLAIM);
	KT1_CHECK(!t.jobs.contains(6));
}

KT1_CASE("AI-MOBILE-FACTORY", "14-051 mobile producers hold, respect existing orders and give BuilderCAI a valid product site") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	auto& producer = b.config.defs[4];
	producer.mobileFactory = true;
	producer.options = {1};
	producer.tier = 4;
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	w.units[5] = {4, 0, {4090, 0, 1200}, true, 1};
	w.frame = 301;
	b.UnitFinished(5, 4, 0);
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.empty() && t.nextPoll.contains(5) && !t.pool.contains(5));
	w.units[5].commands = 0;
	b.UnitIdle(5, 4, 0);
	w.frame += b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 1 && !t.pool.contains(5));
	if (w.given.empty()) return;
	const Given& order = w.given.front();
	KT1_CHECK(order.unit == 5 && order.cmd == -1 && order.opts == OPT_SHIFT);
	KT1_CHECK(order.params.size() == 3 && order.params[0] == 4050 && order.params[2] == 1200);
}

KT1_CASE("AI-ADOPT-WORK", "14-001/051/052 army takeover keeps work, movement, rally and explicit mode settings") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4].kind = Kind::Engineer;
	b.config.defs.push_back(MakeDef("T1-FAC-LAND-A", Kind::FacLand, false));
	b.config.defs[1].fields = UnitFields::Read("hold_fire", "0", 0, true);
	b.config.settings[0] = "mine";
	b.config.levels["mine"] = {{"held_rally_share", 0.25f}};
	b.UseConfig();
	b.state.started = true;
	w.units[5] = {4, 0, {1000, 0, 1000}, true, 2};
	w.units[6] = {1, 0, {1000, 0, 1000}, true, 1};
	w.units[7] = {5, 0, {1000, 0, 1000}, true, 1};
	w.units[8] = {1, 0, {1000, 0, 1000}};
	b.Adopt(0);
	const auto& t = b.state.teams.at(0);
	KT1_CHECK(w.given.empty() && t.retask.contains(5) && t.nextPoll.contains(7));
	KT1_CHECK(!t.pool.contains(6) && t.pool.contains(8));
	KT1_CHECK(t.hx == 1500 && t.hz == 1500);
}

KT1_CASE("AI-SCOUT-EDGE", "14-052 transferred idle scout starts a patrol inside the map") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T3-AIR-SCOUT-X", Kind::Scout, true);
	b.config.defs[4].canFly = true;
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.team = 0;
	t.ex = 4000;
	t.ez = 100;
	w.units[5] = {4, 0, {1000, 0, 1000}};
	b.UnitGiven(5, 4, 0, 1);
	KT1_CHECK(t.scoutAlive == 5 && w.given.size() == 2);
	if (w.given.empty()) return;
	const auto& g = w.given.back();
	KT1_CHECK(g.cmd == CMD_PATROL && g.params.size() == 3 && g.params[0] == 3700 && g.params[2] == 400);
}

KT1_CASE("AI-ROSTER-WORK", "14-052 deputies join the builder pool and idle scouts resume after a delay") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T3-LAND-DEPUTY-A", Kind::Engineer, true);
	b.config.defs.push_back(MakeDef("T1-AIR-SCOUT-A", Kind::Scout, true));
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.team = 0;
	t.ex = t.ez = 2000;
	w.units[7] = {4, 0, {1000, 0, 1000}};
	w.units[8] = {5, 0, {1000, 0, 1000}};
	b.UnitGiven(7, 4, 0, 1);
	KT1_CHECK(t.retask.contains(7) && !t.pool.contains(7));
	w.units[7].commands = 1;
	w.frame = 1;
	b.UnitIdle(8, 5, 0);
	KT1_CHECK(t.retask.contains(8) && w.given.empty());
	w.frame += b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(t.scoutAlive == 8 && w.given.size() == 2 && w.given[0].unit == 8);
}

KT1_CASE("AI-ASSIST-EXPIRY", "14-052 only the expired guard is removed, preserving replacement and queued work") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.team = 0;
	for (int id = 5; id <= 9; ++id) {
		w.units[id] = {2, 0, {1000, 0, 1000}, true, 2};
		t.jobs[id] = {0, "assist", 10};
		w.fronts[id] = {CMD_GUARD, true, 10, id + 20};
	}
	w.units[10] = {1, 1, {3000, 0, 3000}};   // the helped factory lives
	w.fronts[6].id = -3;
	w.fronts[7].param = 11;
	w.passenger = 8;
	w.upgrading = 9;
	w.frame = 5 * b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 1);
	if (w.given.size() != 1) return;
	const Given& g = w.given.front();
	KT1_CHECK(g.unit == 5 && g.cmd == CMD_REMOVE && g.params.size() == 1 && g.params[0] == 25);
	KT1_CHECK(!t.jobs.contains(5) && !t.jobs.contains(6) && !t.jobs.contains(7));
	KT1_CHECK(t.jobs.contains(8) && t.jobs.contains(9));
}

KT1_CASE("AI-ASSIST-BEHIND-REPAIR", "the engine's repair in front of the guard: the job lives on and ends between two units or after 20 seconds") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.team = 0;
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 2};
	w.units[6] = {2, 0, {1000, 0, 1000}, true, 2};
	t.jobs[5] = {0, "assist", 10};
	t.jobs[6] = {0, "help_upgrade", 10};
	w.fronts[5] = {CMD_REPAIR, true, 77, 3, true};
	w.behind[5] = {CMD_GUARD, true, 10, 25};
	w.fronts[6] = {CMD_GUARD, true, 11, 26};   // moved to the factory's new unit
	w.upgrading = 10;
	const auto At = [&](int second) {
		w.given.clear();
		w.frame = second * b.config.fps;
		b.GameFrame(w.frame);
	};
	At(5);
	KT1_CHECK(w.given.empty() && t.jobs.contains(5) && t.jobs.contains(6));
	w.upgrading = NONE;   // the upgrade is over
	w.units[7] = {2, 0, {1000, 0, 1000}, true, 2};
	t.jobs[7] = {0, "assist", 10};
	w.fronts[7] = {CMD_GUARD, true, 11, 27};   // helped the same factory; its old unit is gone
	At(6);
	KT1_CHECK(w.given.size() == 2 && w.given.back().unit == 7 && w.given.back().params[0] == 27 && !t.jobs.contains(7));
	w.units.erase(7);
	if (w.given.size() == 2) w.given.pop_back();
	KT1_CHECK(w.given.size() == 1 && w.given[0].unit == 6 && w.given[0].cmd == CMD_REMOVE && w.given[0].params[0] == 26);
	KT1_CHECK(t.jobs.contains(5) && !t.jobs.contains(6));
	At(21);
	KT1_CHECK(w.given.size() == 1 && w.given[0].unit == 5 && w.given[0].cmd == CMD_REMOVE && w.given[0].params[0] == 25);
	KT1_CHECK(!t.jobs.contains(5));
}

KT1_CASE("AI-FACTORY-RECEIVED", "a factory that came paused in the middle of its work goes on") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs.push_back(MakeDef("T1-FAC-LAND-A", Kind::FacLand, false));
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.team = 0;
	w.units[7] = {5, 0, {1000, 0, 1000}};
	w.stopped = 7;
	t.nextPoll[7] = 0;
	w.frame = b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 1 && w.given[0].unit == 7 && w.given[0].cmd == CMD_WAIT);
}

KT1_CASE("AI-SUPPORT-NEEDS-MAIN", "a support factory without its main factory is not offered, sets no tier and is no upgrade") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs.push_back(MakeDef("T1-FAC-LAND-A", Kind::FacLand, false));
	b.config.defs.push_back(MakeDef("T2-SFAC-LAND-A", Kind::FacLand, false));
	for (const int id : {5, 6}) {
		b.config.defs[id].kind = Kind::FacLand;
		b.config.defs[id].tier = id == 5 ? 1.0f : 2.0f;
	}
	b.config.defs[2].options = {3, 5, 6};
	b.UseConfig();
	w.units[5] = {2, 0, {1000, 0, 1000}};
	w.units[6] = {6, 0, {1000, 0, 1000}};
	KT1_CHECK_EQ(b.OptionsOf(5).FacAt(Kind::FacLand, 2), 6);
	KT1_CHECK(b.FacTiers(0).land == 2);
	w.barred = {6};
	KT1_CHECK_EQ(b.OptionsOf(5).FacAt(Kind::FacLand, 2), NONE);
	KT1_CHECK_EQ(b.OptionsOf(5).FacAt(Kind::FacLand, 1), 5);
	KT1_CHECK(b.FacTiers(0).land == 0);
}

KT1_CASE("AI-FERRY-NO-FLEET", "ferries wait for a fleet only when the army has a shipyard or ships") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs.push_back(MakeDef("T1-FAC-NAV-A", Kind::FacNav, false));
	b.config.defs[5].kind = Kind::FacNav;
	b.UseConfig();
	Team t;
	t.team = 0;
	t.hasWater = true;
	KT1_CHECK(!b.FleetFirst(t));
	w.units[9] = {5, 0, {1000, 0, 1000}};
	KT1_CHECK(b.FleetFirst(t));
	t.fleetOut = true;
	KT1_CHECK(!b.FleetFirst(t));
}

KT1_CASE("AI-ADOPT-HOME", "an army taken over keeps its base at its start, wherever its commander stands") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	w.units[5] = {2, 0, {2500, 0, 2500}};
	b.Adopt(0);
	KT1_CHECK_EQ(b.state.teams.at(0).sx, 1000);
	Brain given(w);
	given.config = b.config;
	given.UseConfig();
	given.state.started = true;
	w.starts = true;
	given.Adopt(0);
	KT1_CHECK_EQ(given.state.teams.at(0).sx, 800);
}

KT1_CASE("AI-OPENING-PAUSE", "14-069: the first generator is queued once and only the opening wait is lifted") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.values.open_delay = 12.5f;
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}};
	const int fps = b.config.fps;
	for (int s = 0; s <= 6; ++s) {
		w.frame = s * fps;
		b.GameFrame(w.frame);
	}
	KT1_CHECK(w.given.size() == 2 && w.given.front().cmd == CMD_WAIT && w.given.back().cmd == -3);
	w.paused = 5;
	w.units[5].commands = 2;
	w.frame = 12 * fps + fps / 2;
	b.GameFrame(w.frame);
	KT1_CHECK(w.given.size() == 3 && w.given.back().cmd == CMD_WAIT);
	b.state.teams.at(0).jobs.clear();
	b.state.teams.at(0).retask[5] = 0;
	b.GameFrame(++w.frame);
	KT1_CHECK(w.given.size() == 3);
}

KT1_CASE("AI-TRANSFER-WORK", "14-071: transfers start polling on the new owner, duplicate idle leaves its deadline alone") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T1-FAC-LAND-A", Kind::FacLand, false);
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	w.frame = 7;
	w.units[7] = {4, 0, {1000, 0, 1000}};
	w.units[8] = {2, 0, {1000, 0, 1000}};
	b.UnitGiven(7, 4, 0, 1);
	b.UnitGiven(8, 2, 0, 1);
	KT1_CHECK(t.nextPoll.at(7) == 7 && t.retask.at(8) == 7);
	t.retask.clear();
	b.UnitIdle(8, 2, 0);
	const float first = t.retask.at(8);
	w.frame += 2;
	b.UnitIdle(8, 2, 0);
	KT1_CHECK(first == t.retask.at(8));
	b.UnitGiven(7, 4, 1, 0);
	KT1_CHECK(!t.nextPoll.contains(7));
}

KT1_CASE("AI-FERRY-PICKUP", "14-052/067: passengers accepted by a ferry receive no same-frame group route") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T1-AIR-TRANS-A", Kind::Trans, true);
	b.config.values.carry_min = 1;
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.detour = true;
	t.waveSize = 1;
	t.sx = t.sz = 1000;
	t.ex = t.ez = 3000;
	t.pool.insert(6);
	w.units[6] = {1, 0, {1000, 0, 1000}};
	w.units[7] = {4, 0, {1000, 0, 1000}};
	w.loadAll = true;
	w.frame = b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(t.carried.contains(6) && t.carryBusy.contains(7));
	KT1_CHECK(t.pool.empty() && t.inWave.empty() && t.waves.empty());
	for (const Given& g : w.given) KT1_CHECK(g.unit != 6);
}

KT1_CASE("AI-FERRY-REUSE", "14-067: a completed ferry returns to the pool while a second is still busy") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	w.units[5] = {1, 0, {1000, 0, 1000}};
	w.units[6] = {1, 0, {1000, 0, 1000}, true, 1};
	w.units[7] = {1, 0, {1200, 0, 1200}};
	t.carryBusy = {5, 6};
	t.carried[7].transport = 6;
	w.frame = b.config.framesPerTick;
	b.GameFrame(w.frame);
	KT1_CHECK(!t.carryBusy.contains(5) && t.carryBusy.contains(6));
	b.UnitGiven(7, 1, 1, 0);
	KT1_CHECK(!t.carried.contains(7));
}

KT1_CASE("AI-STYLE-SETUP", "14-027: random draws once and adaptive applies the map style to the live army") {
	for (bool random : {true, false}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		b.config.settings[0] = random ? "level_random" : "level_adaptive";
		b.config.levels["style_defensive"] = {{"engineer_cap", 5}};
		b.config.levels["style_tech"] = {{"engineer_cap", 3}};
		b.config.mapX = b.config.mapZ = 8192;
		b.UseConfig();
		b.state.waiting = {0};
		b.GameFrame(1);
		KT1_CHECK(b.state.teams.at(0).setting == "style_defensive" && b.Now().engineer_cap == 5);
		b.AfterLoad();
		b.GameFrame(2);
		KT1_CHECK(w.draws == (random ? 1 : 0));
	}
}

KT1_CASE("AI-EXTRACTOR-ORDER", "14-075: the live brain orders one eligible upgrade and can retry after cancellation") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[3] = MakeDef("X-MEX-1", Kind::Mex, false);
	b.config.defs[3].upgradeTo = 4;
	b.config.defs[4] = MakeDef("X-MEX-2", Kind::Mex, false);
	b.config.defs[4].tier = 2;
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {3, 0, {1400, 0, 1000}};
	w.units[6] = {3, 0, {1100, 0, 1000}};
	w.units[7] = {3, 0, {1050, 0, 1000}, false};
	w.massStock = 600;
	const auto run = [&](int seconds) {
		w.frame = seconds * b.config.fps;
		w.given.clear();
		b.GameFrame(w.frame);
	};
	run(535);
	KT1_CHECK(w.given.empty());
	run(540);
	KT1_CHECK(w.given.size() == 1 && w.given.front().unit == 6 && w.given.front().cmd == CMD_UPGRADE);
	w.upgrading = 6;
	run(545);
	KT1_CHECK(w.given.empty());
	w.upgrading = NONE;
	w.energyStock = 5;
	run(550);
	KT1_CHECK(w.given.empty());
	w.energyStock = 100;
	run(555);
	KT1_CHECK(w.given.size() == 1 && w.given.front().unit == 6 && w.given.front().cmd == CMD_UPGRADE);
}

KT1_CASE("AI-OMNI", "14-019: only live cheating commanders confer sight to their ally team") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.cheats = {0, 1, 2};   // team 2 is not run by the AI
	b.state.waiting = {0, 1};
	w.units[5] = {2, 0, {}, true};
	w.units[6] = {2, 1, {}, false};
	w.units[7] = {2, 2, {}, true};
	const auto first = b.OmniAllies();
	KT1_CHECK(first.size() == 2 && first.at(0) && !first.at(1));
	w.shared = true;
	KT1_CHECK(!b.OmniAllies(5).at(0));
	w.units[6].built = true;
	KT1_CHECK(b.OmniAllies(5).at(0));
	w.units[6].team = 2;
	KT1_CHECK(!b.OmniAllies(5).at(0));
	b.config.lobby.omni = false;
	KT1_CHECK(b.OmniAllies().empty());
}

KT1_CASE("AI-OWNER-RATES", "15-038: income and work bonuses follow the owner of a finished unit") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.cheats.insert(0);
	b.config.values.cheat_income = 0.5f;
	b.config.lobby.buildMult = 2;
	b.config.defs[2].makeMass = 4;
	b.config.defs[2].makeEnergy = 20;
	b.UseConfig();
	b.state.waiting = {0};
	w.extraMass = 3;
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 1};
	b.GameFrame(0);
	KT1_CHECK(w.rate == 2 && w.extraMass == 1 && w.extraEnergy == -10);
	float rate = 12, mass = 3, energy = 100;
	b.EnhancementRates(0, 2, rate, mass, energy);
	KT1_CHECK(rate == 24 && mass == 1 && energy == 90);
	w.units[5].team = 1;
	b.UnitGiven(5, 2, 1, 0);
	KT1_CHECK(w.rate == 1 && w.extraMass == 3 && w.extraEnergy == 0);
	rate = 12; mass = 3; energy = 100;
	b.EnhancementRates(1, 2, rate, mass, energy);
	KT1_CHECK(rate == 12 && mass == 3 && energy == 100);
	w.units[5].team = 0;
	b.UnitGiven(5, 2, 0, 1);
	KT1_CHECK(w.rate == 2 && w.extraMass == 1 && w.extraEnergy == -10);
	w.units[6] = {2, 0, {1000, 0, 1000}, false, 1};
	b.UnitGiven(6, 2, 0, 1);
	KT1_CHECK(w.rate == 2 && w.extraMass == 1 && w.extraEnergy == -10);
}

KT1_CASE("AI-KINDS", "the kind a definition names, by its word; an unknown word is refused") {
	KT1_CHECK(KindNamed("engineer") == Kind::Engineer && KindNamed("naval") == Kind::Naval && KindNamed("abm") == Kind::Abm);
	KT1_CHECK(KindNamed("cu") == Kind::Cu && KindNamed("other") == Kind::Other);
	KT1_CHECK(KindNamed("") == Kind::None && KindNamed("none") == Kind::None && KindNamed("tank") == Kind::Count);
}

KT1_CASE("AI-TRANSPORT", "AI-015 R9: a transport only when wanted and below the tier's cap") {
	JobValues v;
	v.air.transportCap = {{1, 3}};
	KT1_CHECK(TransportDue(v, 5, 2, 1));
	KT1_CHECK(!TransportDue(v, 5, 3, 1));
	KT1_CHECK(!TransportDue(v, 0, 0, 1));
	KT1_CHECK(TransportDue(v, 5, 4, 2));
}

KT1_CASE("AI-ROLE", "tier3-ai 1: the role furthest below its want; what was seen shifts it") {
	const Mix base = {{"assault", 0.6f}, {"anti_air", 0.2f}};
	const std::map<std::string, Mix> counter = {{"air", {{"anti_air", 1.0f}}}};
	KT1_CHECK(PickRole({"anti_air", "assault"}, {}, {}, 1, base, counter).role == "assault");
	KT1_CHECK(PickRole({"anti_air", "assault"}, {{"assault", 3}, {"anti_air", 1}}, {{"air", 4}}, 1, base, counter).role == "anti_air");
}

KT1_CASE("AI-JOB-DOMAIN", "14-077: a support boat and an unfinished factory do not consume the land opening quota") {
	for (const bool naval : {false, true}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		auto& c = b.config;
		c.defs.resize(7);
		c.defs[1].classed = true;
		c.defs[1].clsTier = 1;
		c.defs[1].cls = "assault";
		c.defs[1].domain = "land";
		c.defs[4] = MakeDef("T1-FAC-LAND-A", Kind::FacLand, false);
		c.defs[4].options = {1};
		c.defs[5] = MakeDef("T3-FAC-LAND-A", Kind::FacLand, false);
		c.defs[5].tier = 3;
		c.defs[6] = c.defs[1];
		c.defs[6].cls = "support";
		c.defs[6].domain = naval ? "naval" : "land";
		c.jobs.standard.insert("land base");
		c.jobs.economy["land_t1"] = {0, 0};
		c.jobs.land1.armyCap = 1;
		c.jobs.land1.assault = 100;
		c.values.threat_unit = 100;
		b.UseConfig();
		b.state.started = true;
		auto& t = b.state.teams[0];
		t.setting = "level_standard";
		t.nextPoll[5] = 0;
		t.firstCombat = true;
		w.units[5] = {4, 0, {1000, 0, 1000}};
		w.units[6] = {5, 0, {1100, 0, 1100}, false};
		w.units[7] = {6, 0, {1200, 0, 1200}};
		w.frame = 301;
		b.GameFrame(w.frame);
		KT1_CHECK(naval ? w.given.size() == 1 && w.given[0].cmd == -1 : w.given.empty());
	}
}

KT1_CASE("AI-STALE-SIGHTING", "14-077: a transfer or reused id cannot inherit another unit's sighting time") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[1].classed = true;
	b.config.defs[1].domain = "land";
	b.config.defs[1].cls = "assault";
	b.config.values.seen_hold = 2;
	b.UseConfig();
	b.state.started = true;
	b.state.teams[0].waveSize = 10;
	w.units[6] = {1, 1, {1010, 0, 1010}};
	w.frame = b.config.fps;
	b.GameFrame(w.frame);
	auto& seen = b.state.seen[0].units;
	KT1_CHECK(seen.contains(6) && seen.at(6).first == static_cast<float>(w.frame));
	w.frame += 3 * b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(seen.contains(6) && seen.at(6).first == static_cast<float>(w.frame));
	w.units[6].team = 0;
	b.UnitGiven(6, 1, 0, 1);
	KT1_CHECK(!seen.contains(6));
}

KT1_CASE("AI-JOB", "AI-015 R6: the highest priority whose conditions hold; no draw for one job") {
	JobValues v;
	v.land1.assault = 100;
	v.land1.armyCap = 10;
	v.economy["land_t1"] = {0, 0};
	JobContext c;
	int draws = 0;
	const auto rnd = [&](int n) { draws += n > 1 ? 1 : 0; return 1; };
	JobPick p = PickJob(v, {{7, "assault", 1, "land", {}}}, c, rnd);
	KT1_CHECK(p.id == 7 && p.name == "land assault 1" && draws == 0);
	c.haveTier[{"assault", 1}] = 10;
	p = PickJob(v, {{7, "assault", 1, "land", {}}}, c, rnd);
	KT1_CHECK(p.id == NONE);
}

KT1_CASE("AI-WAVE", "AI-005 v2 R3 (case D): the first wave goes when its size is met; every unit within gather_radius: it sets off at once") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.values.gather_radius = 10;   // 80 elmos: the two tanks stand 5 from their mean
	b.config.values.gather_cap = 20;
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 1};
	b.GameFrame(0);
	KT1_CHECK(w.Had("setting") && !w.Had("attack"));
	w.units[6] = {1, 0, {1000, 0, 1010}};
	w.units[7] = {1, 0, {1000, 0, 1020}};
	b.UnitFinished(6, 1, 0);
	b.UnitFinished(7, 1, 0);
	w.frame = 30;
	w.given.clear();
	b.GameFrame(30);
	KT1_CHECK(w.Had("attack") && w.Had("gather") && w.Had("set_off") && w.Had("attack_move"));
	KT1_CHECK(b.state.teams[0].waves.size() == 1 && b.state.teams[0].pool.empty());
	KT1_CHECK(b.state.teams[0].waves[0].target.x == 3000.0f && b.state.teams[0].waves[0].phase == Phase::Target);
	int fights = 0;
	for (const Given& g : w.given)   // R6: one formation order carrying the attack-move
		fights += g.cmd == 39410 && g.params.size() == 8 && g.params[0] == 3000.0f && g.params[7] == static_cast<float>(KT1::Core::Orders::CUSTOM_AMOVE) ? 1 : 0;
	KT1_CHECK(fights == 2);
}

KT1_CASE("AI-WAVE-GATHER", "AI-005 v2 R3 (case E): a unit out of gather_radius: the wave gathers at its mean and sets off at the cap, no share of units") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.values.gather_radius = 0.1f;   // 0.8 elmos: neither tank is within it
	b.config.values.gather_cap = 20;
	b.UseConfig();
	const float fps = static_cast<float>(b.config.fps);
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 1};
	b.GameFrame(0);
	w.units[6] = {1, 0, {1000, 0, 1010}};
	w.units[7] = {1, 0, {1000, 0, 1020}};
	b.UnitFinished(6, 1, 0);
	b.UnitFinished(7, 1, 0);
	w.frame = 30;
	w.given.clear();
	b.GameFrame(30);
	KT1_CHECK(w.Had("gather") && !w.Had("set_off"));
	KT1_CHECK(b.state.teams[0].waves.size() == 1 && b.state.teams[0].waves[0].phase == Phase::Stage);
	int fights = 0;
	for (const Given& g : w.given) fights += g.cmd == CMD_FIGHT && g.params[0] == 1000.0f && g.params[2] == 1015.0f ? 1 : 0;
	KT1_CHECK(fights == 2);   // to the group's own position
	w.units[6].commands = 1;   // one tank still moving (unit 7 has arrived): no share of units ends the wait
	w.units[7].commands = 0;
	w.frame = 30 + static_cast<int>(10 * fps);
	b.GameFrame(w.frame);
	KT1_CHECK(!w.Had("set_off"));
	w.frame = 30 + static_cast<int>(21 * fps);   // past the cap
	b.GameFrame(w.frame);
	KT1_CHECK(w.Had("set_off") && b.state.teams[0].waves[0].phase == Phase::Target);
}

KT1_CASE("AI-NAV-GROUP-DIVES", "MOV-011 v5: a naval group's submersibles that are up go down before the group sets out") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[3] = MakeDef("T1-NAV-SHIP-X", Kind::Naval, true);
	b.config.defs[4] = MakeDef("T1-NAV-SUB-X", Kind::Naval, true);
	b.config.defs[4].fields.divesInFleet = true;
	b.config.defs[3].move = b.config.defs[4].move = "";   // no path query: the straight line
	b.config.values.naval_wave = 3;
	b.UseConfig();
	b.state.started = true;
	b.state.teams[0].team = 0;
	w.units[6] = {4, 0, {1050, 0, 1050}};   // a submarine that is up
	w.units[7] = {4, 0, {1100, 0, 1100}};   // one that is down
	w.units[8] = {3, 0, {1150, 0, 1150}};   // a ship
	w.down = {7};
	b.UnitFinished(6, 4, 0);
	b.UnitFinished(7, 4, 0);
	KT1_CHECK(w.given.empty());             // the group is not full
	b.UnitFinished(8, 3, 0);
	KT1_CHECK(w.given.size() == 4 && b.state.teams[0].navPool.empty());
	if (w.given.size() == 4) {
		KT1_CHECK(w.given[0].unit == 6 && w.given[0].cmd == KT1::Core::Orders::CUSTOM_DIVE);
		KT1_CHECK(w.given[0].params == std::vector<float>{1.0f} && w.given[0].opts == OPT_SHIFT);
		for (size_t i = 1; i < 4; ++i) KT1_CHECK(w.given[i].unit == static_cast<int>(i) + 5 && w.given[i].cmd == CMD_FIGHT);
	}
}

KT1_CASE("AI-POOL-OWNERSHIP", "14-052/076: a gift leaves its group, reservations and old team's holding queues") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T1-NAV-SHIP-A", Kind::Naval, true);
	b.UseConfig();
	b.state.started = true;
	auto& a = b.state.teams[0];
	auto& z = b.state.teams[1];
	z.team = 1;
	w.units[6] = {1, 1, {1050, 0, 1050}};
	w.units[7] = {4, 1, {1100, 0, 1100}, true, 1};
	a.waves.emplace_back().units = {6};
	a.inWave[6] = 0;
	a.defenders[6] = 50;
	a.navPool = {7, 7};
	a.reserves[{0, 0}].unit = 6;
	b.state.points[1].unit = 6;
	b.UnitGiven(6, 1, 1, 0);
	b.UnitGiven(7, 4, 1, 0);
	KT1_CHECK(a.waves.front().units.empty() && a.inWave.empty() && a.defenders.empty());
	KT1_CHECK(a.reserves.empty() && b.state.points.empty() && a.navPool.empty());
	KT1_CHECK(z.pool.contains(6) && z.navPool.empty() && w.given.empty());
	w.units[7].commands = 0;
	b.UnitIdle(7, 4, 1);
	b.UnitIdle(7, 4, 1);
	KT1_CHECK(z.navPool.size() == 1 && z.navPool.front() == 7);
	b.UnitDestroyed(7, 1);
	KT1_CHECK(z.navPool.empty());
}

KT1_CASE("AI-POOL-HOLD", "14-073: a temporary assignment leaves the old group and returns to the pool after its hold") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.waveSize = 1;
	t.sx = t.sz = 1000;
	t.ex = t.ez = 3000;
	w.units[6] = {1, 0, {1000, 0, 1000}};
	w.units[7] = {1, 0, {1020, 0, 1000}, false};
	w.units[8] = {3, 0, {1020, 0, 1000}};
	t.waves.emplace_back().units = {6};
	t.inWave[6] = 0;
	b.UnitDamaged(8, 3, 0, NONE, 1, 1);
	KT1_CHECK(t.waves.front().units.empty() && t.inWave.empty() && t.pool.contains(6));
	KT1_CHECK(!t.defenders.contains(7));
	w.frame = b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(t.waves.empty() && t.pool.contains(6));
	w.frame = 10 * b.config.fps;
	b.GameFrame(w.frame);
	KT1_CHECK(t.inWave.contains(6) && t.pool.empty());
}

KT1_CASE("AI-PATHS", "a way is asked once per cell pair; one over the frame's budget is pending") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4].move = "hover";
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 1};
	b.GameFrame(0);
	b.state.paths = {};
	const int before = w.paths;
	w.units[6] = {1, 0, {1000, 0, 1010}};
	w.units[7] = {4, 0, {1000, 0, 1020}};
	b.UnitFinished(6, 1, 0);
	b.UnitFinished(7, 4, 0);
	w.frame = 30;
	b.GameFrame(30);
	KT1_CHECK(w.paths <= before + 1);
	KT1_CHECK(b.state.paths.used <= 1);
	KT1_CHECK(b.state.teams[0].waves.empty() && b.state.teams[0].pool.size() == 2);
	w.frame = 60;
	b.GameFrame(w.frame);
	KT1_CHECK(b.state.teams[0].waves.size() == 1 && b.state.teams[0].pool.empty());
}

KT1_CASE("AI-DEFEND-PRODUCER", "14-051/052 emergencies preserve production and skip transported engineers") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.config.defs[4] = MakeDef("T1-ENG-A", Kind::Engineer, true);
	b.config.defs[4].options = {5};
	b.config.defs.push_back(MakeDef("T1-PD-A", Kind::Pd, false));
	b.config.defs.push_back(MakeDef("T4-LAND-MEGA-A", Kind::Land, true));
	b.config.defs[6].mobileFactory = true;
	b.UseConfig();
	b.state.started = true;
	auto& t = b.state.teams[0];
	t.team = 0;
	w.units[8] = {3, 0, {1000, 0, 1000}};
	w.units[9] = {6, 0, {1010, 0, 1000}, true, 1};
	w.units[10] = {4, 0, {1015, 0, 1000}};
	w.units[11] = {4, 0, {1040, 0, 1000}};
	w.units[12] = {1, 1, {1100, 0, 1000}};
	w.passenger = 10;
	w.frame = 301;
	b.UnitDamaged(8, 3, 0, 12, 1, 1);
	KT1_CHECK(!t.pool.contains(9) && !t.defenders.contains(9));
	KT1_CHECK(w.given.size() == 1 && w.given[0].unit == 11 && w.given[0].cmd == -5);
}

KT1_CASE("AI-DEFEND", "AI-006: the nearest combat unit answers; each structure once in five seconds") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 1};
	w.units[8] = {3, 0, {1100, 0, 1000}};
	w.units[6] = {1, 0, {1200, 0, 1000}};
	b.GameFrame(0);
	w.given.clear();
	b.UnitDamaged(8, 3, 0, NONE, 1, 1);
	KT1_CHECK(w.given.size() == 1 && w.given[0].unit == 6 && w.given[0].cmd == CMD_FIGHT);
	b.UnitDamaged(8, 3, 0, NONE, 1, 1);
	KT1_CHECK(w.given.size() == 1);
	b.UnitDamaged(8, 3, 0, NONE, NONE, 0);   // an ally's
	KT1_CHECK(w.given.size() == 1);
}

KT1_CASE("AI-OPENING", "AI-001: the command unit's first job is a generator") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 0};
	b.GameFrame(0);
	KT1_CHECK(w.Had("first_order"));
	bool built = false;
	for (const Given& g : w.given) built = built || (g.unit == 5 && g.cmd == -3);
	KT1_CHECK(built);
}

KT1_CASE("AI-OPENING-SUITE", "a higher generator is eligible only after the Commander installs its suite") {
	for (const bool locked : {true, false}) {
		Fake w;
		Brain b(w);
		b.config = MakeConfig();
		b.config.defs.push_back(MakeDef("X-PGEN-3", Kind::Gen, false));
		b.config.defs[5].tier = 3;
		b.config.defs[2].options.push_back(5);
		if (locked) w.locked = 5;
		b.UseConfig();
		b.state.waiting = {0};
		w.units[5] = {2, 0, {1000, 0, 1000}, true, 0};
		b.GameFrame(0);
		bool built = false;
		for (const Given& g : w.given) {
			if (g.unit != 5 || g.cmd >= 0) continue;
			KT1_CHECK(g.cmd == (locked ? -3 : -5));
			built = true;
		}
		KT1_CHECK(built);
	}
}

KT1_CASE("AI-SAVE", "the state read back equals the state written; a cut chunk is refused and changes nothing") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 0};
	w.units[6] = {1, 0, {1000, 0, 1010}};
	w.units[7] = {1, 0, {1000, 0, 1020}};
	b.GameFrame(0);
	w.frame = 30;
	b.GameFrame(30);
	KT1_CHECK(!b.state.teams[0].waves.empty() && !b.state.paths.cache.empty());
	KT1::Core::Registry::Writer out;
	SaveState(b.state, out);
	const std::string bytes = out.Bytes();
	State back;
	KT1::Core::Registry::Reader in(bytes);
	KT1_CHECK(LoadState(back, in) && in.AtEnd());
	KT1::Core::Registry::Writer again;
	SaveState(back, again);
	KT1_CHECK(again.Bytes() == bytes);
	State kept;
	const std::string half = bytes.substr(0, bytes.size() / 2);
	KT1::Core::Registry::Reader cut(half);
	KT1_CHECK(!LoadState(kept, cut));
	KT1_CHECK(kept.teams.empty() && !kept.started);
}

KT1_CASE("AI-TRACE", "one line of a decision: sorted parts, nine digits") {
	Event e{"wave", 2, 60, {}};
	e.N("size", 3).B("naval", true).S("move", "tank");
	KT1_CHECK(TraceText(e) == "[AITRACE] f=60 e=wave t=2 move=tank naval=true size=3");
}

KT1_CASE("AI-JOB-GROUPS", "AI-015 R8, R11, R12: responses, the economy gate and the groups of a setting (invented numbers)") {
	JobValues v;
	v.land1 = {40, 40, 40, 40, 0.25f, 20, 1, 1000};   // assault, with t2, with t3, artillery, its ratio, anti-air, its ratio, cap
	v.response.antiAir = 45;
	v.economy["land_t1"] = {0.5f, 0.9f};
	v.low = {"land base"};
	v.standard = {"land base", "land reaction"};
	v.styles = {"land base", "land anti-air", "anti-air response"};
	const std::vector<Offer> units = {{1, "assault", 1, "land", {}}, {2, "artillery", 1, "land", {}}, {3, "anti_air", 1, "land", {}}};
	const auto first = [](int) { return 1; };
	JobContext c;
	c.groups = &v.Groups("style_mixed");
	c.have["assault"] = 8;
	c.haveTier[{"artillery", 1}] = 1;
	KT1_CHECK(PickJob(v, units, c, first).tied == 2);   // assault and artillery, equal
	c.haveTier[{"artillery", 1}] = 2;                   // at its share: no artillery
	KT1_CHECK(PickJob(v, units, c, first).tied == 1 && PickJob(v, units, c, first).name == "land assault 1");
	c.airThreat = 30;
	c.ownAaThreat = 10;
	KT1_CHECK(PickJob(v, units, c, first).name == "anti-air response");
	c.ownAaThreat = 31;
	KT1_CHECK(PickJob(v, units, c, first).name == "land assault 1");
	c.ownAaThreat = 0;
	for (const char* setting : {"level_low", "level_standard", "level_hard"}) {
		c.groups = &v.Groups(setting);
		KT1_CHECK(PickJob(v, units, c, first).name == "land assault 1");
	}
	c.airThreat = 0;
	c.effMass = 0;
	KT1_CHECK(PickJob(v, units, c, first).id == NONE);
}

KT1_CASE("AI-JOB-NAVAL", "AI-015 R9, R10: the first ships, the escort chain, no first-tier bombers but torpedo bombers on a naval threat") {
	JobValues v;
	v.naval.first = 90;
	v.naval.firstSubs = 1;
	v.naval.sub = 50;
	v.naval.subRatio = 0.5f;
	v.naval.t2 = 60;
	v.naval.escortCruisersOver = 1;
	v.air.t1 = 30;
	v.t1FightersOnly = true;
	for (const char* key : {"naval_first", "naval_t1", "naval_t2_t3", "air"}) v.economy[key] = {0, 0};
	JobContext c;
	KT1_CHECK(JobsFor(v, {1, "submarine", 1, "naval", {}}, c).size() == 2);
	c.have["submarine"] = 1;
	KT1_CHECK(JobsFor(v, {1, "submarine", 1, "naval", {}}, c).empty());   // the share is full and the first one is there
	c.have["cruiser"] = 1;
	KT1_CHECK(JobsFor(v, {1, "escort_ship", 2, "naval", {}}, c).empty());
	c.have["cruiser"] = 2;
	KT1_CHECK(JobsFor(v, {1, "escort_ship", 2, "naval", {}}, c).size() == 1);
	KT1_CHECK(JobsFor(v, {1, "bomber", 1, "air", Is("T1-AIR-BOMB")}, c).empty());
	KT1_CHECK(JobsFor(v, {1, "bomber", 1, "air", Is("T1-AIR-TORP")}, c).empty());
	c.navalThreat = 1;
	KT1_CHECK(JobsFor(v, {1, "bomber", 1, "air", Is("T1-AIR-TORP")}, c).size() == 1);
}

KT1_CASE("AI-THREAT", "tier3-ai 2: the threat kind of a class") {
	const auto T = [](const char* cls, const char* domain) {
		Def d;
		d.classed = true;
		d.cls = cls;
		d.domain = domain;
		const char* kind = ThreatKind(d);
		return std::string(kind != nullptr ? kind : "");
	};
	KT1_CHECK(T("fighter", "air") == "air" && T("scout", "air").empty());
	KT1_CHECK(T("submarine", "naval") == "submarine" && T("cruiser", "naval") == "naval" && T("factory", "naval").empty());
	KT1_CHECK(T("defence", "structure") == "defence" && T("energy", "structure").empty());
	KT1_CHECK(T("missile", "land") == "artillery" && T("giant", "land") == "armour" && T("engineer", "land").empty());
	KT1_CHECK(T("strategic_submarine", "naval") == "strategic");
	KT1_CHECK(ThreatKind(Def{}) == nullptr);
}

KT1_CASE("AI-DATA", "data/kt1/ai.json: the role tables; an unknown key is refused") {
	using KT1::Data::Strictness;
	KT1::AIRules::ConfigData data;
	KT1_CHECK(KT1::Data::ParseInto(R"({"roles":[{"class":"tank","role":"assault"}],"army":["assault"],
		"base":[{"role":"assault","share":0.4}],"counter":[{"threat":"air","weights":[{"role":"assault","share":0.1}]}]})",
		Strictness::Dev, data).accepted);
	Config c;
	c.roles["old"] = "x";
	data.Apply(c);
	KT1_CHECK(c.roles.size() == 1 && c.roles["tank"] == "assault" && c.ArmyRole("assault"));
	KT1_CHECK(c.base["assault"] == 0.4f && c.counter["air"]["assault"] == 0.1f);
	KT1::AIRules::ConfigData bad;
	KT1_CHECK(!KT1::Data::ParseInto(R"({"rolls":[]})", Strictness::Dev, bad).accepted);
}

KT1_CASE("AI-LOADED", "a loaded game: the config handed in again keeps the state; the army's level is used again") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
	b.UseConfig();
	b.state.waiting = {0};
	w.units[5] = {2, 0, {1000, 0, 1000}, true, 0};
	b.GameFrame(0);
	KT1::Core::Registry::Writer out;
	SaveState(b.state, out);
	Fake w2;
	Brain b2(w2);
	KT1::Core::Registry::Reader in(out.Bytes());
	KT1_CHECK(LoadState(b2.state, in));
	b2.config = MakeConfig();
	b2.AfterLoad();
	KT1_CHECK(b2.state.teams.size() == b.state.teams.size() && b2.state.teams.count(0) != 0);
	KT1::Core::Registry::Writer again;
	SaveState(b2.state, again);
	KT1_CHECK(again.Bytes() == out.Bytes());
}

KT1_CASE("AI-RESUME", "a busy match: read back, given its config and match again, it decides as the one that ran on") {
	const auto config = [] {
		Config c = MakeConfig();
		c.defs.push_back(MakeDef("X-FAC-LAND-1", Kind::FacLand, false));       // 5
		c.defs.push_back(MakeDef("X-ENG-1", Kind::Engineer, true));             // 6
		c.defs.push_back(MakeDef("X-MEX-1", Kind::Mex, false));            // 7
		c.defs[2].options = {3, 5, 7};
		c.defs[5].options = {1, 6};
		c.defs[6].options = {3, 5, 7};
		for (Def& d : c.defs) d.classed = true;
		c.defs[1].cls = "assault";
		c.defs[1].role = "assault";
		c.defs[6].cls = "engineer";
		c.army = {"assault"};
		c.base = {{"assault", 1.0f}};
		c.values.engineer_cap = 6;
		c.values.max_factories = 2;
		c.values.expanders_max = 2;
		c.values.expand_more_at = 1;
		c.values.expand_income = 1;
		c.values.eff_window = 10;
		c.values.threat_unit = 1;
		return c;
	};
	const auto points = [](Brain& b) {
		for (int i = 0; i < 4; ++i) {
			KT1::Core::Placement::Deposit d;
			d.x = 1200.0f + 200.0f * static_cast<float>(i);
			d.z = 1400;
			d.nx = d.nz = 1;
			b.config.points.push_back(d);
		}
		b.MatchGiven();
	};
	Fake w;
	Brain b(w);
	b.config = config();
	b.UseConfig();
	b.state.waiting = {0};
	KT1_CHECK(!b.NeedsMatch(false) && b.NeedsMatch(true));   // a new match: at its first frame
	points(b);
	w.units[5] = {2, 0, {1000, 0, 1000}};
	w.units[6] = {5, 0, {1100, 0, 1100}};
	w.units[7] = {6, 0, {1050, 0, 1050}};
	for (int u = 8; u < 14; ++u) w.units[u] = {1, 0, {900, 0, 900.0f + 10.0f * static_cast<float>(u)}};
	w.units[20] = {3, 0, {950, 0, 1000}};
	w.units[21] = {3, 0, {950, 0, 1040}};
	w.units[30] = {5, 1, {3000, 0, 3000}};
	w.units[31] = {1, 1, {1150, 0, 1150}};
	w.memory.push_back({30, 3000, 3000, 5, false});
	const auto step = [](Fake& x, Brain& y, int f) {
		x.frame = f;
		y.GameFrame(f);
		if (f % 70 == 0) y.UnitIdle(7, 6, 0);
		if (f % 110 == 0) y.UnitDamaged(6, 5, 0, 31, 1, 1);
	};
	for (int f = 0; f <= 600; ++f) step(w, b, f);
	KT1_CHECK(!b.NeedsMatch(true) && !b.state.points.empty());
	KT1::Core::Registry::Writer out;
	SaveState(b.state, out);
	const std::string bytes = out.Bytes();
	Fake w2 = w;
	Brain b2(w2);
	KT1::Core::Registry::Reader in(bytes);
	b2.config = config();
	KT1_CHECK(LoadState(b2.state, in));
	b2.AfterLoad();
	KT1_CHECK(b2.NeedsMatch(false));   // loaded: before any call-in
	points(b2);
	w.given.clear();
	w2.given.clear();
	w.events.clear();
	w2.events.clear();
	for (int f = 601; f <= 1800; ++f) {
		step(w, b, f);
		step(w2, b2, f);
	}
	KT1_CHECK(w.given.size() > 20 && w.given.size() == w2.given.size() && w.events.size() == w2.events.size() && w.draws == w2.draws);
	for (size_t i = 0; i < w.given.size() && i < w2.given.size(); ++i)
		KT1_CHECK(w.given[i].unit == w2.given[i].unit && w.given[i].cmd == w2.given[i].cmd && w.given[i].params == w2.given[i].params);
	KT1::Core::Registry::Writer one, two;
	SaveState(b.state, one);
	SaveState(b2.state, two);
	KT1_CHECK(one.Bytes() == two.Bytes());
}

KT1_CASE("AI-DS66-NO-DEFENCE-IN-BUILDUP", "AI-020 R6: no defence or sensor while the second factory is unbuilt or the stores are missing") {
	Counts c;
	c.fac = 2;
	c.buildingFac = true;
	KT1_CHECK(!DefencesOpen(c, 2.0f, true));   // the second factory still under construction
	c.buildingFac = false;
	KT1_CHECK(!DefencesOpen(c, 2.0f, true));   // both factories done, no stores yet
	c.n[At(Kind::Mstor)] = 1;
	KT1_CHECK(!DefencesOpen(c, 2.0f, true));   // the energy store still missing
	c.n[At(Kind::Estor)] = 1;
	KT1_CHECK(DefencesOpen(c, 2.0f, true));
	Counts n;
	n.fac = 2;
	KT1_CHECK(DefencesOpen(n, 2.0f, false));   // stores not offered: the factory count alone
	n.fac = 1;
	KT1_CHECK(!DefencesOpen(n, 2.0f, false));
}

KT1_CASE("AI-DS215-EFFICIENCY", "DS-000215: income 10 against 20 asked is 0.5, which holds the jobs that need more; a filled store counts as 2") {
	const float stocked = 0.25f;
	KT1_CHECK_EQ((Store{10, 100, 10, 20}).Efficiency(stocked), 0.5f);
	KT1_CHECK_EQ((Store{25, 100, 10, 20}).Efficiency(stocked), 2.0f);
	KT1_CHECK_EQ((Store{10, 100, 10, 0}).Efficiency(stocked), 2.0f);
	JobValues v;
	v.air.t1 = 30;
	v.t1FightersOnly = false;
	v.economy["air"] = {0.9f, 0.9f};
	const Offer bomber = {1, "bomber", 1, "air", Is("T1-AIR-BOMB")};
	JobContext c;
	c.effEnergy = 2;
	c.effMass = (Store{10, 100, 10, 20}).Efficiency(stocked);
	KT1_CHECK(JobsFor(v, bomber, c).empty());
	c.effMass = (Store{25, 100, 10, 20}).Efficiency(stocked);
	KT1_CHECK(!JobsFor(v, bomber, c).empty());
}

KT1_CASE("AI-DS216-CAP", "DS-000216: with a cap of 20 and a margin of 2 the computer holds from 18 used, counted by cap cost") {
	KT1_CHECK(NearCap(18, 20, 2));
	KT1_CHECK(!NearCap(17.9f, 20, 2));
	Fake w;
	w.units[6] = {1, 0, {}};
	KT1_CHECK_EQ(w.UnitsUsed(0), 1.0f);   // a world without cap costs counts units
}
