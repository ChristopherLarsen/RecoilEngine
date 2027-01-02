/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases, by rule page: AI-002, 003, 004, 007, 008, 009, 013 and 019, each rule as its page says it. The computer player
// plays in a small live world: its builders build, its factories produce and time passes. The times here are the world's own.
//
// Left out, because page and code disagree (the list went to the coordinator on 2 January 2027): no air pad in thirty minutes (AI-013),
// no distant sites and no strategic missile defence at the low level (AI-009).

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::AI;

constexpr int FPS = 30;
constexpr float START = 1000, ENEMY = 3000;   // both starts lie on the map's diagonal

// what the world knows, by def id
enum : int {
	TANK = 1, COMMANDER, GEN, ENGINEER, MEX, LANDFAC, AIRFAC, SCOUT, FIGHTER, BOMBER, LANDFAC2, MSTORE, ESTORE, GUN, RADAR, FLAK,
	YARD, SHIP, TRANSPORT, DEFS
};

Def MakeDef(const char* code, Kind kind, float size, std::vector<int> options = {}) {
	Def d;
	d.known = d.hasCode = true;
	d.code = d.name = code;
	d.kind = kind;
	d.size = size;
	d.canMove = size < 16;
	d.speed = 60;
	d.metalCost = d.buildTime = 50;
	d.options = std::move(options);
	return d;
}

// the nearest deposits are round the start; beyond 50 map units one lies towards the map's centre and one the other way
std::vector<KT1::Core::Placement::Deposit> Deposits() {
	std::vector<KT1::Core::Placement::Deposit> out;
	for (const auto& [x, z] : std::vector<std::pair<float, float>>{{800, 1040}, {1040, 800}, {880, 1200}, {1200, 880}, {1600, 1600}, {400, 400}, {1760, 1600}})
		out.push_back({x, z, 2, 2});
	return out;
}

Config MakeConfig() {
	Config c;
	c.mapX = c.mapZ = 4096;
	c.defs.resize(DEFS);
	c.defs[TANK] = MakeDef("X-LAND-TANK-1", Kind::Land, 8);
	c.defs[COMMANDER] = MakeDef("X-CU", Kind::Cu, 8, {GEN, MEX, LANDFAC, AIRFAC});
	c.defs[GEN] = MakeDef("X-PGEN-1", Kind::Gen, 16);
	c.defs[ENGINEER] = MakeDef("X-ENG-A", Kind::Engineer, 8, {GEN, MEX, LANDFAC, AIRFAC, LANDFAC2, MSTORE, ESTORE, GUN, RADAR, FLAK});
	c.defs[MEX] = MakeDef("X-MEX-A", Kind::Mex, 16);
	c.defs[LANDFAC] = MakeDef("X-FAC-LAND-A", Kind::FacLand, 64, {ENGINEER, SCOUT, TANK});
	c.defs[AIRFAC] = MakeDef("X-FAC-AIR-A", Kind::FacAir, 64, {BOMBER, FIGHTER});
	c.defs[SCOUT] = MakeDef("X-LAND-SCOUT-A", Kind::Scout, 8);
	c.defs[FIGHTER] = MakeDef("X-AIR-FIGHT-A", Kind::Air, 8);
	c.defs[FIGHTER].cls = "fighter";
	c.defs[BOMBER] = MakeDef("X-AIR-BOMB-A", Kind::Air, 8);
	c.defs[BOMBER].cls = "bomber";
	c.defs[LANDFAC2] = MakeDef("X-FAC-LAND-B", Kind::FacLand, 64, {TANK});
	c.defs[LANDFAC2].tier = 2;
	c.defs[MSTORE] = MakeDef("X-MSTOR-A", Kind::Mstor, 16);
	c.defs[ESTORE] = MakeDef("X-ESTOR-A", Kind::Estor, 16);
	c.defs[GUN] = MakeDef("X-PD-A", Kind::Pd, 16);
	c.defs[RADAR] = MakeDef("X-RADAR-A", Kind::Radar, 16);
	c.defs[FLAK] = MakeDef("X-AA-A", Kind::AaDef, 16);
	c.defs[YARD] = MakeDef("X-FAC-NAV-A", Kind::FacNav, 64, {SHIP});
	c.defs[SHIP] = MakeDef("X-NAV-FRIG-A", Kind::Naval, 8);
	c.defs[TRANSPORT] = MakeDef("X-AIR-TRANS-A", Kind::Trans, 8);
	for (const int id : {TANK, COMMANDER, ENGINEER, SCOUT}) c.defs[id].move = "tank";
	c.defs[SHIP].move = "ship";
	for (const int id : {FIGHTER, BOMBER, TRANSPORT}) c.defs[id].canFly = true;
	c.points = Deposits();
	Values& v = c.values;
	v.engineer_cap = 6;
	v.engineer_retask = 1.5f;
	v.factory_retry = 3;
	v.first_attack_size = 1000;   // the army stays at home: no case here is about attacks
	v.wave_max = 1000;
	v.structure_gap = 1.5f;
	v.max_factories = 5;
	v.factory_every = 45;
	v.air_factory_as = 3;
	v.store_after_fac = 2;
	v.upgrade_at = 180;
	v.upgrade_mex = 5;
	v.upgrade_late = 360;
	v.upgrade_mex_late = 5;
	v.upgrade_every = 120;
	v.upgrade_force = 180;
	v.strike_at = 1200;
	v.naval_after = 2;
	v.naval_reach = 160;
	v.naval_depth = 3;
	v.naval_wave = 1000;
	v.water_line_share = 0.15f;
	v.water_cap_tier2 = 1;
	v.land_cap_water = 5;
	v.trans_early = 1;
	v.trans_late = 2;
	v.trans_late_at = 900;
	v.carry_min = 1000;
	v.carry_detour = 2;
	v.air_fighter_open = 2;
	v.air_other_every = 10;
	v.path_queries = 1;
	v.path_budget = 4;
	v.path_cell = 128;
	v.path_ttl = 90;
	v.path_cache_max = 512;
	v.path_candidates = 4;
	v.path_reach_slack = 96;
	v.path_stage_margin = 1.8f;
	v.expanders_max = 1;
	v.expand_more_at = 480;
	v.rally_ahead = 60;
	v.scan_every = 2;
	v.seen_hold = 90;
	v.scout_every = 150;
	v.scout_points = 4;
	v.stall_after = 300;
	v.stall_hold = 30;
	v.stall_share = 0.03f;
	v.cap_margin = 2;
	v.income_bonus = 1;
	v.cheat_income = 1.25f;
	v.defence_units = 6;
	v.defence_reach = 80;
	v.defence_pull = 150;
	v.defence_ratio = 1.2f;
	v.defence_hold = 20;
	return c;
}

struct Thing {
	int def = NONE, team = 0;
	Vec pos;
	bool built = true;
	int makes = NONE;      // the unit it works on
	int ready = 0;         // the frame that work is done
	int commands = 0;
	Order front;
	bool paused = false;   // a pause stands before its next order
	int held = NONE;       // the structure behind that pause
	std::vector<float> heldAt;
};
struct Start { int frame = 0, def = NONE, by = NONE; Vec pos; };   // a structure or unit begun

class Colony final : public World {
public:
	explicit Colony(Config config) : brain(*this) {
		brain.config = std::move(config);
		brain.UseConfig();
		brain.state.waiting = {0};
	}

	Brain brain;
	int frame = 0, next = 100;
	std::map<int, Thing> things;
	std::vector<Start> starts;
	std::vector<std::pair<int, Vec>> moves;   // unit and where it was sent
	std::function<float(float, float)> height = [](float, float) { return 10.0f; };
	std::string side = "x";
	int barred = NONE;
	float extraMass = 0, extraEnergy = 0;
	std::function<void()> watch;   // after every step

	int Add(int def, float x, float z, int team = 0, bool built = true) {
		const int id = next++;
		Thing t;
		t.def = def;
		t.team = team;
		t.pos = {x, 0, z};
		t.built = built;
		things[id] = t;
		return id;
	}
	Team& Army() { return brain.state.teams.at(0); }
	int Have(int def, bool finished = false) const {
		int n = 0;
		for (const auto& [id, t] : things) n += t.team == 0 && t.def == def && (t.built || !finished) ? 1 : 0;
		return n;
	}
	int Begun(int def) const {
		return static_cast<int>(std::count_if(starts.begin(), starts.end(), [def](const Start& s) { return s.def == def; }));
	}
	// the time of the first one begun, -1: none
	int First(int def) const {
		for (const Start& s : starts) if (s.def == def) return s.frame;
		return -1;
	}
	bool IsStructure(int def) const { return !brain.config.DefAt(def).canMove; }
	std::vector<Thing> Structures() const {
		std::vector<Thing> out;
		for (const auto& [id, t] : things) if (t.team == 0 && IsStructure(t.def)) out.push_back(t);
		return out;
	}

	void Run(float seconds) {
		for (const int end = frame + static_cast<int>(seconds * FPS); frame < end; ++frame) {
			Finish();
			brain.GameFrame(frame);
			if (watch) watch();
		}
	}

	int Frame() override { return frame; }
	float Height(float x, float z) override { return height(x, z); }
	int DefOf(int u) override { const auto it = things.find(u); return it != things.end() ? it->second.def : NONE; }
	bool Dead(int) override { return false; }
	int TeamOf(int u) override { const auto it = things.find(u); return it != things.end() ? it->second.team : NONE; }
	Vec Position(int u) override { const auto it = things.find(u); return it != things.end() ? it->second.pos : Vec{}; }
	bool BeingBuilt(int u) override { const auto it = things.find(u); return it != things.end() && !it->second.built; }
	float BuildProgress(int u) override { return BeingBuilt(u) ? 0.5f : 1.0f; }
	std::vector<int> TeamUnits(int team) override {
		std::vector<int> out;
		for (const auto& [id, t] : things) if (t.team == team) out.push_back(id);
		return out;
	}
	std::vector<int> AllUnits() override {
		std::vector<int> out;
		for (const auto& [id, t] : things) out.push_back(id);
		return out;
	}
	std::vector<int> UnitsIn(float x, float z, float r, int team) override {
		std::vector<int> out;
		for (const auto& [id, t] : things)
			if ((team == NONE || t.team == team) && std::hypot(t.pos.x - x, t.pos.z - z) <= r) out.push_back(id);
		return out;
	}
	int CommandCount(int u) override { const auto it = things.find(u); return it != things.end() ? it->second.commands : NONE; }
	bool FirstCommand(int u, Order& out) override {
		const auto it = things.find(u);
		if (it == things.end() || (it->second.commands == 0 && !it->second.paused)) return false;
		out = it->second.paused ? Order{CMD_WAIT, false, 0, 1} : it->second.front;
		return true;
	}
	int FactoryCommandCount(int u) override { return Building(u) != NONE ? 1 : 0; }
	int Building(int u) override { const auto it = things.find(u); return it != things.end() && IsStructure(it->second.def) ? it->second.makes : NONE; }
	int Transporter(int) override { return NONE; }
	float Speed(int) override { return 1; }
	bool ScriptMoved(int) override { return false; }
	bool InLos(int, int) override { return true; }
	Sight Seen(int, int) override { return Sight::NoTable; }
	std::string SightName(int, int) override { return "nil"; }
	std::vector<MemoryRecord> Memory(int) override { return {}; }
	bool Barred(int def, int) override { return def == barred; }
	// free ground of the right kind, as the game's own test: no structure overlaps, a shipyard on water and the rest on land
	bool TestBuild(int def, const Vec& p) override {
		const Def& d = brain.config.DefAt(def);
		if ((height(p.x, p.z) < 0) != (d.kind == Kind::FacNav)) return false;
		for (const auto& [id, t] : things)
			if (IsStructure(t.def) && Gap(d.size, p, brain.config.DefAt(t.def).size, t.pos) < 0) return false;
		return true;
	}
	Vec BuildPos(int, const Vec& p) override { return {std::round(p.x / GRID) * GRID, p.y, std::round(p.z / GRID) * GRID}; }
	bool PlacementRefuses(int, const Vec&, int) override { return false; }
	bool RequestPath(const std::string&, const Vec& a, const Vec& b, float, std::vector<Vec>& out) override {
		out = {a, b};
		return true;
	}
	bool CanStand(int, const Vec&) override { return true; }
	Store Mass(int) override { return {100, 100, 5, 1}; }
	Store Energy(int) override { return {100, 100, 5, 1}; }
	float Income(int, bool) override { return 5; }
	int UnitLimit(int) override { return 5000; }
	int AllyOf(int team) override { return team; }
	bool Allied(int a, int b) override { return a == b; }
	std::vector<int> Teams() override { return {0, 1}; }
	int Gaia() override { return 9; }
	std::string Side(int) override { return side; }
	Vec StartPos(int team) override { return team == 0 ? Vec{START, 0, START} : Vec{ENEMY, 0, ENEMY}; }
	bool GivenStart(int, float&, float&) override { return false; }
	int Random(int) override { return 1; }
	float Exp(float x) override { return std::exp(x); }
	float Cos(float x) override { return std::cos(x); }
	float Sin(float x) override { return std::sin(x); }
	bool Give(int u, int cmd, const std::vector<float>& p, int) override {
		if (cmd < 0) Begin(u, -cmd, p);
		else if (cmd == CMD_WAIT) Pause(u);
		else if (cmd == CMD_GUARD || cmd == CMD_REPAIR) {
			Thing& t = things.at(u);
			t.commands = 1;
			t.makes = NONE;
			t.front = {cmd, true, p[0], 1};
			t.ready = cmd == CMD_REPAIR ? frame + FPS : 0;
		} else if (cmd == CMD_STOP || cmd == CMD_REMOVE) {
			things.at(u).commands = 0;
			things.at(u).makes = NONE;
		} else if (cmd == CMD_MOVE || cmd == CMD_FIGHT) {
			moves.push_back({u, {p[0], 0, p[2]}});
			if (cmd == CMD_MOVE && things.at(u).def == COMMANDER) things.at(u).pos = moves.back().second;   // there at once
		}
		return true;
	}
	void AddExtra(int, float mass, float energy) override {
		extraMass += mass;
		extraEnergy += energy;
	}
	void SelectLoad(int, const std::vector<int>&, std::vector<int>&, std::vector<int>&) override {}
	float SiloStore(int) override { return -1; }
	std::vector<int> UpgradeTasks() override { return {}; }
	bool Upgrading(int) override { return false; }
	std::string Dropped(int) override { return "nil"; }
	void Emit(const Event&) override {}
	void Log(const std::string&) override {}

	static constexpr float GRID = 16;
	// the free ground between two squares; below 0 they overlap
	static float Gap(float a, const Vec& p, float b, const Vec& q) {
		return std::max(std::fabs(p.x - q.x), std::fabs(p.z - q.z)) - (a + b) / 2;
	}

private:
	// given again it takes the pause out, and what stands behind it is begun
	void Pause(int u) {
		Thing& t = things.at(u);
		t.paused = !t.paused;
		if (t.paused || t.held == NONE) return;
		const int def = t.held;
		t.held = NONE;
		Begin(u, def, t.heldAt);
	}
	void Begin(int u, int def, const std::vector<float>& p) {
		if (things.at(u).paused) {
			things.at(u).held = def;
			things.at(u).heldAt = p;
			things.at(u).commands = 1;
			return;
		}
		const bool factory = IsStructure(things.at(u).def);
		const Vec at = factory ? things.at(u).pos : Vec{p[0], 0, p[2]};
		const int id = Add(def, at.x, at.z, things.at(u).team, false);
		Thing& t = things.at(u);
		t.makes = id;
		t.ready = frame + FPS * (factory ? 3 : brain.config.DefAt(def).size > 16 ? 20 : 12);
		if (!factory) {
			t.pos = {at.x - 40, 0, at.z};   // it stands beside its work
			t.commands = 1;
			t.front = {-def, false, 0, 1};
		}
		starts.push_back({frame, def, u, at});
	}
	void Finish() {
		for (const int u : AllUnits()) {
			Thing& t = things.at(u);
			const bool repair = t.commands > 0 && t.front.id == CMD_REPAIR;
			if ((t.makes == NONE && !repair) || frame < t.ready) continue;
			const int made = t.makes, def = t.def, team = t.team;
			t.makes = NONE;
			t.commands = 0;
			if (made != NONE) {
				things.at(made).built = true;
				brain.UnitFinished(made, things.at(made).def, team);
			}
			if (IsStructure(def)) brain.UnitFromFactory(u, team);
			else brain.UnitIdle(u, def, team);
		}
	}
};

// an army at its start with its command unit
struct Game {
	Colony w;
	explicit Game(Config c = MakeConfig()) : w(std::move(c)) { w.Add(COMMANDER, START, START); }
};

float Distance(const Vec& p, float x, float z) { return std::hypot(p.x - x, p.z - z); }

// the structures in the order they were begun, up to the first unit from a factory
std::vector<int> Opening(const Colony& w) {
	std::vector<int> out;
	for (const Start& s : w.starts) {
		if (!w.IsStructure(s.def)) break;
		out.push_back(s.def);
	}
	return out;
}

// the time of the first structure more than 50 map units from the start, -1: none
int FirstFar(const Colony& w, Vec& at) {
	for (const Start& s : w.starts) {
		if (!w.IsStructure(s.def) || Distance(s.pos, START, START) <= 50 * MU) continue;
		at = s.pos;
		return s.frame;
	}
	return -1;
}

// the levels hold their first construction back, the styles do not; the low level keeps less of everything (AI-009)
Config AtSetting(const char* name) {
	Config c = MakeConfig();
	c.values.engineer_cap = 8;
	c.levels["level_standard"] = {{"open_delay", 14.0f}};
	c.levels["level_low"] = {{"open_delay", 14.0f}, {"engineer_cap", 5.0f}, {"max_factories", 3.0f}, {"factory_every", 90.0f}, {"expand_after", 120.0f}};
	c.levels["style_mixed"] = {{"max_factories", 5.0f}};
	c.levels["style_early_attack"] = {{"factory_every", 30.0f}, {"max_factories", 6.0f}};
	c.settings[0] = name;
	return c;
}

// water between the two starts, right across the map; each start has some within reach
float Strait(float x, float z) { return x + z > 3400 && x + z < 4600 ? -100.0f : 10.0f; }
} // namespace

// ---------------------------------------------------------------------------- AI-002, the build-up

KT1_CASE("AI-002-BUILD-UP", "AI-002: economy first, engineers up to their cap and no further, factories one at a time, land then air") {
	Game g;
	Colony& w = g.w;
	int most = 0, unfinished = 0;
	w.watch = [&] {
		most = std::max(most, w.Have(ENGINEER));
		int open = 0;
		for (const int def : {LANDFAC, AIRFAC, LANDFAC2}) open += w.Have(def) - w.Have(def, true);
		unfinished = std::max(unfinished, open);
	};
	w.Run(70);
	const int gens = w.Have(GEN), mexes = w.Have(MEX), tanks = w.Have(TANK);
	KT1_CHECK(!w.starts.empty() && w.starts[0].def == GEN);   // the first thing of all is for the economy
	KT1_CHECK(gens > 1 && mexes > 1 && tanks > 0);
	w.Run(90);
	KT1_CHECK_EQ(most, 6);
	KT1_CHECK(w.Have(GEN) > gens && w.Have(MEX) > mexes);      // both go on rising
	KT1_CHECK(w.Have(TANK) > tanks);                           // and so does the land army
	KT1_CHECK_EQ(unfinished, 1);
	KT1_CHECK(w.First(LANDFAC) >= 0 && w.First(AIRFAC) > w.First(LANDFAC));
	KT1_CHECK(w.Begun(LANDFAC) + w.Begun(AIRFAC) >= 3);
	KT1_CHECK(w.First(FIGHTER) > w.First(TANK));               // aircraft come later than the army
}

KT1_CASE("AI-002-LEFT-OUT", "AI-002 R6: no higher tier, defence or sensor in the build-up; defences wait for two factories and the stores") {
	Game g;
	Colony& w = g.w;
	bool early = false;
	w.watch = [&] {
		const bool ready = w.Have(LANDFAC, true) + w.Have(AIRFAC, true) >= 2 && w.Have(MSTORE) > 0 && w.Have(ESTORE) > 0;
		if (!ready && (w.Have(GUN) > 0 || w.Have(RADAR) > 0 || w.Have(FLAK) > 0)) early = true;
	};
	w.Run(179);
	KT1_CHECK(!early);
	KT1_CHECK_EQ(w.Begun(LANDFAC2), 0);
	w.Run(120);
	KT1_CHECK(w.Begun(LANDFAC2) > 0);   // it was on offer all the time
	KT1_CHECK(w.Begun(GUN) > 0);
}

// ---------------------------------------------------------------------------- AI-003, no idle hands

KT1_CASE("AI-003-ENGINEER", "AI-003 R1: an engineer that is done has its next job within the retask time") {
	Game g;
	Colony& w = g.w;
	const int e = w.Add(ENGINEER, 1100, 1100);
	w.Run(100);
	int worst = 0, since = -1;
	w.watch = [&] {
		if (w.things.at(e).commands > 0) since = -1;
		else if (since < 0) since = w.frame;
		if (since >= 0) worst = std::max(worst, w.frame - since);
	};
	w.Run(60);
	KT1_CHECK(worst > 0);   // it did finish something
	KT1_CHECK(worst <= static_cast<int>(1.5f * FPS) + 1);
}

KT1_CASE("AI-003-FACTORY", "AI-003 R2: a factory with nothing to do looks again every factory_retry") {
	Config c = MakeConfig();
	c.defs[LANDFAC].options = {TANK};
	Colony w(c);
	w.Add(LANDFAC, 1200, 1200);
	w.barred = TANK;
	w.Run(31);
	KT1_CHECK_EQ(w.Begun(TANK), 0);
	w.barred = NONE;
	const int open = w.frame;
	w.Run(3.1f);
	KT1_CHECK_EQ(w.Begun(TANK), 1);
	KT1_CHECK(w.First(TANK) - open <= 3 * FPS);
	w.Run(30);
	for (size_t i = 1; i < w.starts.size(); ++i)   // each takes 3 s; then the next within the retry time
		KT1_CHECK(w.starts[i].frame - w.starts[i - 1].frame <= (3 + 3) * FPS + 1);
}

// ---------------------------------------------------------------------------- AI-004, out of the start

KT1_CASE("AI-004-EXPANSION", "AI-004 R1: the first structure more than 50 from the start is begun by 150 s and lies towards the map's centre") {
	Game g;
	Colony& w = g.w;
	w.Run(150);
	Vec at;
	KT1_CHECK(FirstFar(w, at) >= 0);
	const float half = w.brain.config.mapX / 2;
	KT1_CHECK(Distance(at, half, half) < Distance({START, 0, START}, half, half));
}

KT1_CASE("AI-004-SCOUT", "AI-004 R2: the first scout comes before the army and goes straight to the enemy's start") {
	Game g;
	Colony& w = g.w;
	w.Run(90);
	KT1_CHECK(w.First(SCOUT) >= 0 && w.First(SCOUT) < w.First(TANK));
	int scout = NONE;
	for (const auto& [id, t] : w.things) if (t.def == SCOUT && scout == NONE) scout = id;
	bool sent = false;
	for (const auto& [unit, to] : w.moves) {
		if (unit != scout) continue;
		sent = Distance(to, ENEMY, ENEMY) < 1;
		break;   // its first order
	}
	KT1_CHECK(sent);
}

// ---------------------------------------------------------------------------- AI-007, how a base looks

KT1_CASE("AI-007-BASE", "AI-007: structures stand on the grid, 0 to 4 apart, with energy the largest group") {
	for (const bool rectangles : {false, true}) {   // with and without placement rectangles in the data
		Config c = MakeConfig();
		for (Def& d : c.defs) d.place = rectangles && !d.canMove;
		Game g(c);
		Colony& w = g.w;
		w.Run(300);
		const std::vector<Thing> all = w.Structures();
		KT1_CHECK(all.size() > 10);
		std::vector<float> gaps;
		std::map<int, int> groups;
		for (size_t i = 0; i < all.size(); ++i) {
			++groups[all[i].def];
			KT1_CHECK(std::fmod(all[i].pos.x, Colony::GRID) == 0 && std::fmod(all[i].pos.z, Colony::GRID) == 0);
			float nearest = c.mapX;
			for (size_t j = 0; j < all.size(); ++j) {
				if (i == j) continue;
				nearest = std::min(nearest, Colony::Gap(c.defs[all[i].def].size, all[i].pos, c.defs[all[j].def].size, all[j].pos));
			}
			gaps.push_back(nearest / MU);
		}
		std::sort(gaps.begin(), gaps.end());
		KT1_CHECK(gaps.front() >= 0);
		KT1_CHECK(gaps[gaps.size() / 2] <= 4);
		for (const auto& [def, n] : groups) KT1_CHECK(def == GEN || n < groups[GEN]);
	}
}

// ---------------------------------------------------------------------------- AI-008, the cheating computer player

KT1_CASE("AI-008-INCOME", "AI-008 R1: every source of a cheating army yields exactly cheat_income times its own, a fair army's its own") {
	for (const bool cheats : {false, true}) {
		Config c = MakeConfig();
		c.defs[GEN].makeEnergy = 20;
		c.defs[MEX].makeMass = 4;
		c.defs[COMMANDER].makeMass = 2;
		c.defs[COMMANDER].makeEnergy = 40;
		if (cheats) c.cheats.insert(0);
		for (const int def : {GEN, MEX, COMMANDER}) {
			Colony w(c);
			w.Add(def, START, START);
			w.Run(0.1f);
			const float more = cheats ? 0.25f : 0.0f;
			KT1_CHECK_EQ(w.extraMass, more * c.defs[def].makeMass);
			KT1_CHECK_EQ(w.extraEnergy, more * c.defs[def].makeEnergy);
		}
	}
}

KT1_CASE("AI-008-FASTER", "AI-008 R2: a cheating army has more engineers and factories at two minutes") {
	int engineers[2] = {0, 0}, factories[2] = {0, 0};
	for (const bool cheats : {false, true}) {
		Config c = MakeConfig();
		if (cheats) c.cheats.insert(0);
		Game g(c);
		g.w.Run(120);
		engineers[cheats ? 1 : 0] = g.w.Have(ENGINEER);
		factories[cheats ? 1 : 0] = g.w.Have(LANDFAC) + g.w.Have(AIRFAC);
	}
	KT1_CHECK(engineers[1] > engineers[0]);
	KT1_CHECK(factories[1] > factories[0]);
}

// ---------------------------------------------------------------------------- AI-009, levels and styles

KT1_CASE("AI-009-OPENING", "AI-009 R1: the two levels open alike, the styles alike and sooner; every one reaches out in time") {
	std::map<std::string, std::vector<int>> opening;
	std::map<std::string, int> first, far;
	for (const char* name : {"level_low", "level_standard", "style_mixed", "style_early_attack"}) {
		Game g(AtSetting(name));
		g.w.Run(300);
		KT1_CHECK(!g.w.starts.empty());
		if (g.w.starts.empty()) return;
		opening[name] = Opening(g.w);
		first[name] = g.w.starts[0].frame;
		Vec at;
		far[name] = FirstFar(g.w, at);
	}
	KT1_CHECK(opening["level_low"].size() >= 2);
	KT1_CHECK(opening["level_low"] == opening["level_standard"]);
	KT1_CHECK_EQ(first["level_low"], first["level_standard"]);
	KT1_CHECK(opening["style_mixed"] == opening["style_early_attack"]);
	KT1_CHECK_EQ(first["style_mixed"], first["style_early_attack"]);
	KT1_CHECK(first["style_mixed"] < first["level_low"]);
	KT1_CHECK(far["style_mixed"] >= 0 && far["level_low"] >= 0);
	KT1_CHECK(far["style_mixed"] < far["level_low"] && far["style_mixed"] <= 200 * FPS && far["level_low"] <= 300 * FPS);
}

KT1_CASE("AI-009-LOW", "AI-009 R1b: after the opening the low level has fewer factories and fewer engineers") {
	int factories[2] = {0, 0}, engineers[2] = {0, 0};
	for (const int i : {0, 1}) {
		Game g(AtSetting(i == 0 ? "level_low" : "level_standard"));
		g.w.Run(300);
		factories[i] = g.w.Have(LANDFAC) + g.w.Have(LANDFAC2) + g.w.Have(AIRFAC);
		engineers[i] = g.w.Have(ENGINEER);
	}
	KT1_CHECK(factories[0] > 0 && factories[0] < factories[1]);
	KT1_CHECK(engineers[0] > 0 && engineers[0] < engineers[1]);
}

KT1_CASE("AI-009-DEFENCE", "AI-009 R1b: an attack on a structure makes the standard level and the styles raise a defence there, not the low level") {
	for (const char* name : {"level_low", "level_standard", "style_mixed"}) {
		Config c = AtSetting(name);
		Colony w(c);
		w.Add(ENGINEER, START, START);
		const int hit = w.Add(GEN, 1600, 1000);
		const int enemy = w.Add(TANK, 1900, 1000, 1);
		w.Run(1);
		const int before = w.Begun(GUN);
		w.brain.UnitDamaged(hit, GEN, 0, enemy, TANK, 1);
		KT1_CHECK_EQ(w.Begun(GUN) - before, std::string(name) == "level_low" ? 0 : 1);
		if (w.Begun(GUN) > before) KT1_CHECK(Distance(w.starts.back().pos, 1900, 1000) < Distance({1600, 0, 1000}, 1900, 1000));   // on the attacker's side
	}
}

KT1_CASE("AI-009-FACTION", "AI-009 R4: the setting decides the play, not the name of the army's faction") {
	std::vector<std::vector<std::pair<int, int>>> played;
	for (const auto& [name, side] : std::vector<std::pair<const char*, const char*>>{{"level_standard", "x"}, {"level_standard", "y"}, {"level_low", "x"}}) {
		Game g(AtSetting(name));
		g.w.side = side;
		g.w.Run(180);
		std::vector<std::pair<int, int>> list;
		for (const Start& s : g.w.starts) list.emplace_back(s.frame, s.def);
		played.push_back(list);
	}
	KT1_CHECK(!played[0].empty() && played[0] == played[1]);
	KT1_CHECK(played[0] != played[2]);
}

// ---------------------------------------------------------------------------- AI-013, ships and aircraft

KT1_CASE("AI-013-WATER", "AI-013 R2, R3: with water near both starts a shipyard and then ships; on a map without water neither") {
	for (const bool water : {false, true}) {
		Config c = MakeConfig();
		c.defs[ENGINEER].options.push_back(YARD);
		Game g(c);
		Colony& w = g.w;
		if (water) w.height = Strait;
		w.Run(300);
		KT1_CHECK_EQ(w.Begun(YARD) > 0, water);
		KT1_CHECK_EQ(w.Begun(SHIP) > 0, water);
		if (water) KT1_CHECK(w.First(YARD) >= 0 && w.First(SHIP) > w.First(YARD));
	}
}

KT1_CASE("AI-013-SHIPS", "AI-013 R2: light ships and submarines come first, cruisers later, an escort ship only behind cruisers") {
	JobValues v;
	v.naval.first = 1000;
	v.naval.firstSubs = 2;
	v.naval.firstFrigates = 1;
	v.naval.sub = 501;
	v.naval.subRatio = 0.4f;
	v.naval.baseT1 = 500;
	v.naval.t2 = 600;
	v.naval.escortCruisersOver = 1;
	for (const char* key : {"naval_first", "naval_t1", "naval_t2_t3"}) v.economy[key] = {0, 0};
	const std::vector<Offer> yard = {{1, "light_ship", 1, "naval", {}}, {2, "submarine", 1, "naval", {}}, {3, "cruiser", 2, "naval", {}}, {4, "escort_ship", 2, "naval", {}}};
	const std::map<int, std::string> cls = {{1, "light_ship"}, {2, "submarine"}, {3, "cruiser"}, {4, "escort_ship"}};
	JobContext c;
	std::vector<std::string> built;
	for (int i = 0; i < 5; ++i) {
		const JobPick pick = PickJob(v, yard, c, [](int) { return 1; });
		KT1_CHECK(pick.id != NONE);
		if (pick.id == NONE) return;
		built.push_back(cls.at(pick.id));
		++c.have[built.back()];
	}
	for (int i = 0; i < 3; ++i) KT1_CHECK(built[static_cast<size_t>(i)] == "light_ship" || built[static_cast<size_t>(i)] == "submarine");
	KT1_CHECK(built[3] == "cruiser" && built[4] == "cruiser");
	KT1_CHECK(!JobsFor(v, yard[3], c).empty());   // now an escort may come
}

KT1_CASE("AI-013-FIGHTERS", "AI-013 R4: fighters come before any bomber") {
	Colony w(MakeConfig());
	w.Add(AIRFAC, 1200, 1200);
	w.Run(120);
	KT1_CHECK(w.First(FIGHTER) >= 0);
	KT1_CHECK(w.First(BOMBER) > w.First(FIGHTER));   // both were on offer, the bomber first in the list
}

KT1_CASE("AI-013-ENEMY-AIR", "AI-013 R6: aircraft beside the base bring mobile anti-air units, none before") {
	JobValues v;
	v.land1.antiAir = 500;
	v.land1.antiAirRatio = 0.1f;
	v.response.antiAir = 850;
	v.economy["land_t1"] = {0, 0};
	const Offer flak = {1, "anti_air", 1, "land", {}};
	JobContext c;
	c.landAaUnseen = false;
	c.have["assault"] = 20;
	KT1_CHECK(JobsFor(v, flak, c).empty());
	c.airThreat = 3;
	c.enemyAirCount = 3;
	KT1_CHECK(!JobsFor(v, flak, c).empty());
	KT1_CHECK_EQ(PickJob(v, {flak}, c, [](int) { return 1; }).id, 1);
}

// ---------------------------------------------------------------------------- AI-019, across the water

KT1_CASE("AI-019-TRANSPORT", "AI-019 R2, R4: water on the straight line to the enemy brings a transport by 900 s, even if the way finder finds a way") {
	for (const bool water : {false, true}) {
		Config c = MakeConfig();
		c.defs[AIRFAC].options.push_back(TRANSPORT);
		Colony w(c);
		if (water) w.height = Strait;   // this world always finds a way: the line decides, not the path
		w.Add(AIRFAC, 1200, 1200);
		w.Run(60);
		KT1_CHECK_EQ(w.Army().waterLine, water);
		KT1_CHECK_EQ(w.Have(TRANSPORT, true), water ? 1 : 0);
	}
}

KT1_CASE("AI-019-LAND-ARMY", "AI-019 R4: with water on its way an army keeps less than a third of the land units of one with a land way") {
	int tanks[2] = {0, 0};
	for (const bool water : {false, true}) {
		Config c = MakeConfig();
		c.defs[LANDFAC].options = {TANK};
		Colony w(c);
		if (water) w.height = Strait;
		w.Add(LANDFAC, 1200, 1200);
		w.Run(150);
		tanks[water ? 1 : 0] = w.Have(TANK);
	}
	KT1_CHECK(tanks[1] > 0 && 3 * tanks[1] < tanks[0]);
}

KT1_CASE("AI-019-LOST", "AI-019: a transport lost on the way does not stall the army; who lives is at its disposal again") {
	Colony w(MakeConfig());
	w.Add(LANDFAC, 1200, 1200);
	const int aboard = w.Add(TANK, 2000, 2000), sunk = w.Add(TANK, 2000, 2010), carrier = w.Add(TRANSPORT, 2000, 2000);
	w.Run(1);
	Team& t = w.Army();
	t.pool.erase(aboard);
	t.pool.erase(sunk);
	t.carried[aboard] = {ENEMY, ENEMY, ENEMY, ENEMY, carrier, 0, NEVER};
	t.carried[sunk] = {ENEMY, ENEMY, ENEMY, ENEMY, carrier, 0, NEVER};
	t.carryBusy.insert(carrier);
	for (const int u : {sunk, carrier}) {
		w.things.erase(u);
		w.brain.UnitDestroyed(u, 0);
	}
	const int before = static_cast<int>(w.starts.size());
	w.Run(30);
	KT1_CHECK(t.carried.empty() && t.carryBusy.empty());
	KT1_CHECK(t.pool.contains(aboard) && !t.pool.contains(sunk));
	KT1_CHECK(static_cast<int>(w.starts.size()) > before);   // and it goes on building
}
