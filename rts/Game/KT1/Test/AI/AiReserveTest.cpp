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
	float Height(float, float) override { return 10; }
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

Def MakeDef(const char* code, bool moves) {
	Def d;
	d.known = d.hasCode = true;
	d.code = d.name = code;
	const std::string c = code;
	d.kind = KindOfCode(&c, false);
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
	c.defs[1] = MakeDef("X-LAND-TANK-1", true);
	c.defs[2] = MakeDef("X-CU", true);
	c.defs[2].kind = Kind::Cu;
	c.defs[2].options = {3};
	c.defs[3] = MakeDef("X-PGEN-1", false);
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
