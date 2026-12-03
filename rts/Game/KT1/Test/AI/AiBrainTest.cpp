/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases (LUA-FREE family AI): ai_kardashev.lua's rules in a small world.

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Test/KT1Test.h"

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
	int CommandCount(int u) override { return units.count(u) != 0 ? units[u].commands : NONE; }
	bool FirstCommand(int, Order&) override { return false; }
	int FactoryCommandCount(int) override { return 0; }
	int Building(int) override { return NONE; }
	int Transporter(int) override { return NONE; }
	float Speed(int) override { return 1; }
	bool ScriptMoved(int) override { return false; }
	bool InLos(int, int) override { return true; }
	Sight Seen(int, int) override { return Sight::NoTable; }
	std::string SightName(int, int) override { return "nil"; }
	std::vector<MemoryRecord> Memory(int) override { return memory; }
	bool TestBuild(int, const Vec&) override { return true; }
	Vec BuildPos(int, const Vec& p) override { return p; }
	bool PlacementRefuses(int, const Vec&) override { return false; }
	bool RequestPath(const std::string&, const Vec& a, const Vec& b, float, std::vector<Vec>& out) override {
		++paths;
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
	int Random(int) override { ++draws; return 1; }
	float Exp(float x) override { return std::exp(x); }
	float Cos(float x) override { return std::cos(x); }
	float Sin(float x) override { return std::sin(x); }
	bool Give(int u, int cmd, const std::vector<float>& p, int opts) override { given.push_back({u, cmd, p, opts}); return true; }
	void SetExtra(int, float, float) override {}
	void SelectLoad(int, const std::vector<int>&, std::vector<int>&, std::vector<int>&) override {}
	float SiloStore(int) override { return -1; }
	std::vector<int> UpgradeTasks() override { return {}; }
	bool Upgrading(int) override { return false; }
	std::string Dropped(int) override { return "nil"; }
	void Emit(const Event& e) override { events.push_back(e); }
	void Log(const std::string&) override {}
	bool Had(const char* kind) const {
		for (const Event& e : events) if (e.kind == kind) return true;
		return false;
	}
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

// defs: 1 tank, 2 commander, 3 generator, 4 tank of another move class
Config MakeConfig() {
	Config c;
	c.mapX = c.mapZ = 4096;
	c.defs.resize(5);
	c.defs[1] = MakeDef("X-LAND-TANK-1", true);
	c.defs[2] = MakeDef("X-CU", true);
	c.defs[2].kind = Kind::Cu;
	c.defs[2].options = {3};
	c.defs[3] = MakeDef("X-PGEN-1", false);
	c.defs[4] = MakeDef("X-LAND-TANK-1", true);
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

KT1_CASE("AI-KINDS", "the kind of a code, the command unit first") {
	const auto K = [](const std::string& c) { return KindOfCode(&c, false); };
	const std::string any = "A-ENG-1";
	KT1_CHECK(KindOfCode(&any, true) == Kind::Cu);
	KT1_CHECK(KindOfCode(nullptr, false) == Kind::None);
	KT1_CHECK(K("A-ENG-1") == Kind::Engineer);
	KT1_CHECK(K("A-NAV-SUB") == Kind::Naval);
	KT1_CHECK(K("A-AIR-HBOMB") == Kind::Air);
	KT1_CHECK(K("A-SABM-1") == Kind::Abm);
	KT1_CHECK(K("A-WALL") == Kind::Other);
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

KT1_CASE("AI-JOB", "AI-015 R6: the highest priority whose conditions hold; no draw for one job") {
	JobValues v;
	v.land1.assault = 100;
	v.land1.armyCap = 10;
	v.economy["land_t1"] = {0, 0};
	JobContext c;
	int draws = 0;
	const auto rnd = [&](int n) { draws += n > 1 ? 1 : 0; return 1; };
	JobPick p = PickJob(v, {{7, "assault", 1, "land", "X"}}, c, rnd);
	KT1_CHECK(p.id == 7 && p.name == "land assault 1" && draws == 0);
	c.haveTier[{"assault", 1}] = 10;
	p = PickJob(v, {{7, "assault", 1, "land", "X"}}, c, rnd);
	KT1_CHECK(p.id == NONE);
}

KT1_CASE("AI-WAVE", "AI-005: the first wave goes when its size is met, over the staging point to the enemy's start") {
	Fake w;
	Brain b(w);
	b.config = MakeConfig();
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
	KT1_CHECK(w.Had("attack"));
	KT1_CHECK(b.state.teams[0].waves.size() == 1 && b.state.teams[0].pool.empty());
	KT1_CHECK(b.state.teams[0].waves[0].target.x == 3000.0f);
	int fights = 0;
	for (const Given& g : w.given) fights += g.cmd == CMD_FIGHT && g.params[0] == 2000.0f ? 1 : 0;
	KT1_CHECK(fights == 2);
	w.frame = 33 + 6000;   // past the staging wait: on to the target
	b.GameFrame(w.frame);
	KT1_CHECK(w.Had("attack_move"));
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
	const int before = w.paths;
	w.units[6] = {1, 0, {1000, 0, 1010}};
	w.units[7] = {4, 0, {1000, 0, 1020}};
	b.UnitFinished(6, 1, 0);
	b.UnitFinished(7, 4, 0);
	w.frame = 30;
	b.GameFrame(30);
	KT1_CHECK(w.paths <= before + 1);
	KT1_CHECK(b.state.paths.used <= 1);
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
	KT1_CHECK(LoadState(back, in));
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
