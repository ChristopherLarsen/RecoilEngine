/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: waves and fleets, their targets, reinforcement and strikes.

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/AI/AiBrain.h"

namespace KT1::Core::AI {

namespace {
constexpr float FINAL_REACH = 60 * MU;   // DESIGN: the Lua's reach of the final phase
constexpr float FINAL_LOG = 60;          // DESIGN: seconds between two final_look events
float Sq(float v) { return v * v; }
std::string UnitKey(const char* prefix, int unit) { return prefix + std::to_string(unit); }
} // namespace

// the enemy's nearest known structure by the way a unit of the move class goes, else its start
Brain::Target Brain::EnemyTarget(const Team& t, const std::string& move) {
	struct Cand { float x, z, d; int unit; };
	std::vector<Cand> cands;
	for (const MemoryRecord& m : world.Memory(world.AllyOf(t.team)))
		if (!m.dead) cands.push_back({m.x, m.z, Sq(m.x - t.sx) + Sq(m.z - t.sz), m.unit});
	std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.d != b.d ? a.d < b.d : a.unit < b.unit; });
	if (cands.empty()) {
		const Way w = FindRoute(move, t.sx, t.sz, t.ex, t.ez);
		return {t.ex, t.ez, false, !w ? Reach::Unknown : w.r->ok ? Reach::Yes : Reach::No, w.pending};
	}
	const Cand* best = nullptr;
	bool hasBd = false, pending = false;
	float bd = 0, asked = 0;
	for (const Cand& c : cands) {
		if (hasBd && std::sqrt(c.d) >= bd) break;
		Way w;
		if (asked < A.path_candidates) {
			w = FindRoute(move, t.sx, t.sz, c.x, c.z);
			pending = pending || w.pending;
		}
		if (w) {
			asked = asked + 1;
			if (w.r->ok && (!hasBd || w.r->len < bd)) {
				best = &c;
				bd = w.r->len;
				hasBd = true;
			}
		} else if (move.empty() || A.path_queries == 0 || w.noApi) {
			best = &c;   // no path query: the nearest by straight line
			break;
		} else if (w.pending) {
			break;
		}
	}
	const bool any = asked > 0;
	if (best != nullptr) return {best->x, best->z, true, any ? Reach::Yes : Reach::Unknown, pending};
	if (pending) return {cands[0].x, cands[0].z, true, Reach::Unknown, true};
	return {cands[0].x, cands[0].z, true, any ? Reach::No : Reach::Unknown, false};
}

// ---------------------------------------------------------------------------- waves

// the units that may go: the pool less the defenders; what cannot walk is carried
std::vector<int> Brain::WavePool(Team& t) {
	std::vector<int> units;
	const std::set<int> pool = t.pool;
	for (const int u : pool) {
		if (!Alive(u) || world.TeamOf(u) != t.team || !IsCombat(KindOf(u)) || DefOf(u).mobileFactory || t.inWave.contains(u) || t.carried.contains(u)) {
			t.pool.erase(u);
			continue;
		}
		if (world.BeingBuilt(u) || world.Transporter(u) != NONE) continue;
		const auto held = t.defenders.find(u);
		if (!(held != t.defenders.end() && held->second > Frame())) units.push_back(u);   // defenders stay home a while
	}
	if (t.waterLine || t.landBlocked || t.detour) {   // the ground units the way does not reach: by transport
		std::vector<int> ground;
		for (const int u : units)
			if (!DefOf(u).move.empty()) ground.push_back(u);
		if (static_cast<float>(ground.size()) >= A.carry_min && !FleetFirst(t)) {
			const Target c = EnemyTarget(t, "");
			if (!c.pending) Carry(t, ground, c.x, c.z);
			// Carry removes accepted passengers from the pool. Keep this
			// snapshot in step so a walking order cannot steal them back.
			std::erase_if(units, [&](int id) { return !t.pool.contains(id); });
		}
	}
	if (t.waterLine)   // AI-019 R4: no land group goes
		units.erase(std::remove_if(units.begin(), units.end(), [&](int u) { return KindOf(u) != Kind::Air; }), units.end());
	return units;
}

// the target, chosen for the commonest ground move class that gets there; false: no wave now
bool Brain::WaveGoal(Team& t, WavePlan& plan) {
	std::vector<int>& units = plan.units;
	std::map<std::string, int> count;
	for (const int u : units)
		if (!DefOf(u).move.empty()) ++count[DefOf(u).move];
	std::vector<std::string> names;
	for (const auto& [m, n] : count) names.push_back(m);
	std::sort(names.begin(), names.end(), [&](const std::string& a, const std::string& b) {
		return count.at(a) != count.at(b) ? count.at(a) > count.at(b) : a < b;
	});
	std::string& lead = plan.lead;
	std::string& classes = plan.classes;
	for (const std::string& m : names) classes += (classes.empty() ? "" : ",") + m;
	Target& goal = plan.goal;
	bool blocked = !names.empty();
	for (const std::string& m : names) {
		const Target c = EnemyTarget(t, m);
		if (c.pending) return false;   // over this frame's budget: next second
		if (c.reach == Reach::No) continue;
		goal = c;
		lead = m;
		blocked = false;
		break;
	}
	if (blocked) {   // no ground class reaches the enemy
		if (!t.landBlocked) {
			t.landBlocked = true;
			Emit(Make("unreachable", t.team).S("classes", classes));
		}
		units.erase(std::remove_if(units.begin(), units.end(), [&](int u) { return !DefOf(u).move.empty(); }), units.end());
		goal = EnemyTarget(t, "");
	} else if (!lead.empty()) {
		t.landBlocked = false;
		std::vector<int> go;
		for (const int u : units) {
			const std::string& m = DefOf(u).move;
			Way w;
			if (!m.empty() && m != lead) w = FindRoute(m, t.sx, t.sz, goal.x, goal.z);
			if (w.pending) return false;
			if (!(w && !w.r->ok)) go.push_back(u);
		}
		units = go;
	} else {
		goal = EnemyTarget(t, "");
	}
	if (units.empty() || static_cast<float>(units.size()) < t.waveSize) return false;
	if (t.heldRest && !blocked) {   // AI-005-C: the held army goes for the enemy's start
		goal.x = t.ex;
		goal.z = t.ez;
		goal.known = false;
		t.heldRest = false;
	}
	if (A.attack_after > 0 && !t.firstSent && static_cast<float>(units.size()) > t.waveSize) {   // the first wave's size only, tanks first
		std::vector<int> tanks, rest;
		for (const int u : units) (KindOf(u) == Kind::Land ? tanks : rest).push_back(u);
		tanks.insert(tanks.end(), rest.begin(), rest.end());
		units.clear();
		for (int i = 1; static_cast<float>(i) <= t.waveSize; ++i) units.push_back(tanks[static_cast<size_t>(i - 1)]);
		t.heldRest = true;
		std::sort(units.begin(), units.end());
	}
	t.firstSent = true;
	return true;
}

void Brain::SendWave(Team& t) {
	WavePlan plan;
	plan.units = WavePool(t);
	if (plan.units.empty() || static_cast<float>(plan.units.size()) < t.waveSize || Frame() < F(A.attack_after) || !WaveGoal(t, plan)) return;
	LaunchWave(t, plan);
	JoinFleet(t);
}

void Brain::LaunchWave(Team& t, const WavePlan& plan) {
	const std::vector<int>& units = plan.units;
	const std::string& lead = plan.lead;
	const Target& goal = plan.goal;
	Point2 p{goal.x, goal.z};
	if (goal.known) p = Toward(goal.x, goal.z, t.sx, t.sz, A.target_standoff * MU);
	// AI-005 v2 R3: the group gathers at its own position (the mean of its units: which position is open); every unit already
	// within gather_radius of it (on the map, height ignored): it sets off at once; else it is ordered there and sets off when that
	// move is over or gather_cap has passed (Waves). No share of units holds it.
	Point2 m{0, 0};
	const float n = static_cast<float>(units.size());
	for (const int u : units) {
		const Vec q = world.Position(u);
		m.x = m.x + q.x / n;
		m.z = m.z + q.z / n;
	}
	bool gathered = true;
	for (const int u : units) {
		const Vec q = world.Position(u);
		if (Sq(q.x - m.x) + Sq(q.z - m.z) > Sq(A.gather_radius * MU)) gathered = false;
	}
	Wave w;
	bool hasEta = false;
	float eta = 0;
	Way r;
	if (!lead.empty()) r = FindRoute(lead, t.sx, t.sz, p.x, p.z);
	const bool way = r && r.r->ok;
	if (way) {
		const float straight = std::sqrt(Sq(p.x - t.sx) + Sq(p.z - t.sz));
		if (!t.detour && straight > 0 && r.r->len > A.carry_detour * straight) {   // a long way round: transports become routine
			t.detour = true;
			Emit(Make("detour", t.team).N("way", std::floor(r.r->len)).N("straight", std::floor(straight)));
		}
		float slow = 0;
		for (const int u : units) {
			const float sp = DefOf(u).speed;
			if (sp > 0 && (!hasEta || sp < slow)) {
				slow = sp;
				hasEta = true;
			}
		}
		if (hasEta) eta = r.r->len / slow;
	}
	w.stageWait = F(A.gather_cap);
	w.id = state.nextWave++;
	w.units = units;
	w.stage = m;
	w.target = p;
	w.goal = {goal.x, goal.z};
	w.since = Frame();
	w.move = lead;
	std::string list;
	for (const int u : units) {
		t.pool.erase(u);
		t.inWave[u] = w.id;
		list += (list.empty() ? "" : ",") + std::to_string(u);
		if (!gathered) Fight(u, m.x, world.Height(m.x, m.z), m.z);   // the gather move (R6: not in formation)
	}
	if (gathered) w.phase = Phase::Target;
	t.waves.push_back(w);
	Emit(Make("gather", t.team).N("wave", w.id).B("at_once", gathered).S("units", list).N("x", m.x).N("z", m.z).N("cap", A.gather_cap));
	Event e = Make("attack", t.team);
	if (goal.known) {   // the remembered structure aimed at (diagnosis)
		for (const MemoryRecord& rec : world.Memory(world.AllyOf(t.team))) {
			if (!(rec.x == goal.x && rec.z == goal.z)) continue;
			const bool valid = Valid(rec.unit);
			const std::string name = valid ? NameOf(rec.unit) : rec.def != NONE ? config.DefAt(rec.def).name : "?";
			e.S("target", std::to_string(rec.unit) + "/" + name + "/team" + (valid ? std::to_string(world.TeamOf(rec.unit)) : "false")
				+ "/dead" + (rec.dead ? "true" : "nil"));
			break;
		}
	}
	e.N("size", static_cast<int>(units.size())).N("stage_x", m.x).N("stage_z", m.z).N("x", p.x).N("z", p.z);
	if (way) e.N("path_len", std::floor(r.r->len));
	if (hasEta) e.N("eta", std::floor(eta));
	if (!lead.empty()) e.S("move", lead);
	if (!plan.classes.empty()) e.S("classes", plan.classes);
	e.B("water_line", t.waterLine);
	Emit(e);
	if (gathered) SetOff(t, t.waves.back(), "at_once");
	t.waveSize = std::min(A.wave_max, t.waveSize + A.wave_growth);
}

// tier3-ai 5: the ships gathering at home sail with the wave
void Brain::JoinFleet(Team& t) {
	PruneFleet(t);
	const std::vector<int> fleet = t.navPool;
	if (fleet.empty() || static_cast<float>(fleet.size()) < A.joint_naval_min) return;
	const std::string& move = DefOf(fleet[0]).move;
	Target f = EnemyTarget(t, move);
	if (f.pending) return;
	if (f.reach == Reach::No) {
		const Way w = FindRoute(move, t.sx, t.sz, f.x, f.z);
		if (w && !w.r->pts.empty()) {
			f.x = w.r->pts.back().x;
			f.z = w.r->pts.back().z;
		}
	}
	DiveFleet(fleet);
	for (const int v : fleet) Fight(v, f.x, 0, f.z);
	t.fleetOut = true;
	t.navPool.clear();
	Emit(Make("attack", t.team).N("size", static_cast<int>(fleet.size())).B("naval", true).B("joint", true).N("x", f.x).N("z", f.z));
}

// a new ground unit joins a wave already at the enemy; nullptr: none
Wave* Brain::Reinforce(Team& t, int unit, const Def& d) {
	if (A.reinforce_min <= 0 || t.waterLine || t.landBlocked || d.move.empty()) return nullptr;
	for (Wave& w : t.waves) {
		if (w.phase == Phase::Stage || static_cast<float>(w.units.size()) < A.reinforce_min) continue;
		if (!w.move.empty() && w.move != d.move) {
			const Way r = FindRoute(d.move, t.sx, t.sz, w.target.x, w.target.z);
			if (r.pending || (r && !r.r->ok)) continue;
		}
		w.units.push_back(unit);
		t.inWave[unit] = w.id;
		return &w;
	}
	return nullptr;
}

// the targets an allied computer opponent is already attacking
bool Brain::Claimed(const Team& t, const std::string& key) {
	const auto ally = state.claims.find(world.AllyOf(t.team));
	if (ally == state.claims.end()) return false;
	const auto c = ally->second.find(key);
	return c != ally->second.end() && c->second.team != t.team && c->second.until > Frame();
}

void Brain::TakeClaim(const Team& t, const std::string& key) {
	state.claims[world.AllyOf(t.team)][key] = {t.team, Frame() + F(A.ally_claim)};
}

bool Brain::HalfIdle(const std::vector<int>& units) {
	int idle = 0;
	for (const int u : units) idle += world.CommandCount(u) <= 0 ? 1 : 0;
	return static_cast<float>(idle) >= static_cast<float>(units.size()) * 0.5f;   // DESIGN: the Lua's half
}

void Brain::WaveWalk(Team& t, Wave& w, int near) {
	const float f = Frame();
	w.walkAt = f;
	const Point2 g = w.phase == Phase::Stage ? w.stage : w.target;
	float sum = 0;
	int slow = 0, held = 0;
	std::string still;
	for (const int u : w.units) {
		const Vec p = world.Position(u);
		sum = sum + std::sqrt(Sq(p.x - g.x) + Sq(p.z - g.z));
		if (world.Speed(u) < 0.05f) {   // DESIGN: the Lua's "hardly moves"
			++slow;
			still = Format("%d/%s/cmds%d/%d,%d", u, NameOf(u).c_str(), std::max(world.CommandCount(u), 0), static_cast<int>(p.x), static_cast<int>(p.z));
		}
		if (world.ScriptMoved(u)) ++held;
	}
	Event e = Make("wave_walk", t.team);
	e.S("phase", PhaseName(w.phase)).N("size", static_cast<int>(w.units.size())).N("near", near)
		.N("mean_dist", std::floor(sum / static_cast<float>(w.units.size()))).N("still", slow).N("held", held);
	if (slow > 0) e.S("last_still", still);
	Emit(e);
}

// AI-005 v3 R6: the wave's units in one formation order to (x, z), facing from their mean towards it; the formation's travel cap
// keeps them at the slowest member's pace (FRM-004 R3). A per-unit attack-move does not: each unit starts its own task.
void Brain::FormationAttack(const std::vector<int>& units, float x, float z) {
	constexpr float CMD_FORMATION = 39410;   // DESIGN (Core/Input/Formation.h): the formation order
	constexpr float KIND = 0, TRAVEL = 1;   // DESIGN: the default layout; the slowest member's pace
	float mx = 0, mz = 0;
	for (const int u : units) {
		const Vec q = world.Position(u);
		mx = mx + q.x;
		mz = mz + q.z;
	}
	const float n = static_cast<float>(std::max<size_t>(units.size(), 1));
	float fx = x - mx / n, fz = z - mz / n;
	const float len = std::sqrt(fx * fx + fz * fz);
	if (len > 0) { fx = fx / len; fz = fz / len; } else { fx = 0; fz = 1; }
	const std::vector<float> p{x, world.Height(x, z), z, fx, fz, KIND, TRAVEL, static_cast<float>(Orders::CUSTOM_AMOVE)};
	for (const int u : units) world.Give(u, static_cast<int>(CMD_FORMATION), p, 0);
}

// AI-005 v2 R3 and R6: the gather is over: every unit of the wave to its target in one formation order (FormationAttack)
void Brain::SetOff(Team& t, Wave& w, const char* why) {
	const float f = Frame();
	int arrived = 0;
	for (const int u : w.units) {
		const Vec q = world.Position(u);
		if (Sq(q.x - w.stage.x) + Sq(q.z - w.stage.z) <= Sq(A.gather_radius * MU)) ++arrived;
	}
	w.phase = Phase::Target;
	w.since = f;
	w.retarget = f;
	const Point2 to = w.target;
	FormationAttack(w.units, to.x, to.z);
	Emit(Make("set_off", t.team).N("wave", w.id).S("why", why).N("arrived", arrived).N("size", static_cast<int>(w.units.size())));
	Emit(Make("attack_move", t.team).N("x", to.x).N("z", to.z));
}

bool Brain::MoveOver(const std::vector<int>& units) {   // AI-005 v2 R3: the gather move is over when no unit has an order left
	for (const int u : units)
		if (world.CommandCount(u) > 0) return false;
	return true;
}

void Brain::Waves(Team& t) {
	const float f = Frame();
	for (size_t i = t.waves.size(); i-- > 0;) {
		Wave& w = t.waves[i];
		std::vector<int> alive;
		int near = 0;
		for (const int u : w.units) {
			if (!Alive(u) || world.TeamOf(u) != t.team) {
				t.inWave.erase(u);
				continue;
			}
			alive.push_back(u);
			const Vec p = world.Position(u);
			if (Sq(p.x - w.stage.x) + Sq(p.z - w.stage.z) < Sq(20 * MU)) ++near;   // DESIGN: the Lua's 20 map units
		}
		w.units = alive;
		if (!alive.empty() && w.phase != Phase::Final && f - (w.walkAt != NEVER ? w.walkAt : w.since) >= F(10)) WaveWalk(t, w, near);   // DESIGN: the Lua's
		if (alive.empty()) {
			t.waves.erase(t.waves.begin() + static_cast<std::ptrdiff_t>(i));
		} else if (w.phase == Phase::Stage && (MoveOver(alive) || f - w.since >= (w.stageWait != NEVER ? w.stageWait : F(A.gather_cap)))) {
			SetOff(t, w, MoveOver(alive) ? "moved" : "cap");
		} else if (w.phase == Phase::Target && f - w.retarget > F(5)) {   // DESIGN: the Lua's
			w.retarget = f;
			if (!HalfIdle(alive)) continue;
			const Target to = EnemyTarget(t, w.move);
			if (to.pending) continue;   // over this frame's budget: at the next look
			// at the target point: on to the nearest known structure
			FormationAttack(alive, to.x, to.z);   // R6: on in formation
			t.waves[i].goal = {to.x, to.z};
			Emit(Make("attack_move", t.team).N("x", to.x).N("z", to.z).B("final", true));
			t.waves[i].phase = Phase::Final;
			t.waves[i].since = f - F(5);   // DESIGN: the Lua's
		} else if (w.phase == Phase::Final && f - w.since > F(5)) {   // DESIGN: the Lua's
			WaveFinal(t, i);
		}
	}
}

// at the enemy: its command unit when in sight (AI-005 R4), else the enemy unit seen nearest
void Brain::WaveFinal(Team& t, size_t index) {
	Wave& w = t.waves[index];
	const float f = Frame();
	w.since = f;
	const std::vector<int> alive = w.units;
	const float n = static_cast<float>(alive.size());
	const int ally = world.AllyOf(t.team);
	float cx = 0, cz = 0;
	for (const int u : alive) {
		const Vec p = world.Position(u);
		cx = cx + p.x / n;
		cz = cz + p.z / n;
	}
	const auto InSight = [&](int e) { return world.Seen(e, ally) != Sight::Other; };
	int best = NONE, near = 0, seen = 0;
	float bd = 0;
	for (const int e : world.UnitsIn(cx, cz, FINAL_REACH, NONE)) {
		if (world.Allied(world.TeamOf(e), t.team)) continue;
		++near;
		if (!InSight(e)) continue;
		++seen;
		const Vec p = world.Position(e);
		float d = Sq(p.x - cx) + Sq(p.z - cz);
		if (KindOf(e) == Kind::Cu) d = d - 1e12f;                     // DESIGN: the Lua's: the command unit first
		if (Claimed(t, UnitKey("u", e))) d = d + 1e13f;               // DESIGN: the Lua's: an ally is on it
		if (best == NONE || d < bd) {
			best = e;
			bd = d;
		}
	}
	if (!w.hasFinalLog || f - w.finalLog >= F(FINAL_LOG)) {   // diagnostic
		w.hasFinalLog = true;
		w.finalLog = f;
		const std::vector<MemoryRecord> mem = world.Memory(ally);
		const MemoryRecord* g = nullptr;
		float gd = 0;
		for (const MemoryRecord& m : mem) {
			const float d = Sq(m.x - w.goal.x) + Sq(m.z - w.goal.z);
			if (g == nullptr || d < gd) {
				g = &m;
				gd = d;
			}
		}
		const bool valid = g != nullptr && Valid(g->unit);
		Emit(Make("final_look", t.team).N("size", static_cast<int>(alive.size())).N("cx", std::floor(cx)).N("cz", std::floor(cz))
			.N("enemies_near", near).N("seen", seen).N("target", best).N("goal_x", std::floor(w.goal.x)).N("goal_z", std::floor(w.goal.z))
			.N("mem_n", static_cast<int>(mem.size())).N("goal_mem", g != nullptr ? g->unit : -1)
			.S("goal_def", g != nullptr && g->def != NONE ? config.DefAt(g->def).name : "-")
			.S("goal_dead", g != nullptr && g->dead ? "true" : "nil").S("goal_valid", g == nullptr ? "nil" : valid ? "true" : "false")
			.N("goal_team", valid ? world.TeamOf(g->unit) : -1).S("goal_state", g != nullptr ? world.SightName(g->unit, ally) : "nil")
			.N("goal_off", g != nullptr ? std::floor(std::sqrt(gd)) : -1.0f));
	}
	if (best != NONE) {
		TakeClaim(t, UnitKey("u", best));
		for (const int u : alive) {
			Order o;
			if (world.FirstCommand(u, o) && o.id == CMD_ATTACK && o.hasParam && o.param == static_cast<float>(best)) continue;
			world.Give(u, CMD_ATTACK, {static_cast<float>(best)}, 0);
		}
	} else if (HalfIdle(alive)) {
		w.phase = Phase::Target;
	}
}

// ---------------------------------------------------------------------------- strikes, ships, scouts

// the remembered structure with the most others near it; structure NONE: none known
Brain::Target Brain::StrikeTarget(const Team& t, int& structure) {
	structure = NONE;
	std::vector<MemoryRecord> list;
	for (const MemoryRecord& m : world.Memory(world.AllyOf(t.team)))
		if (!m.dead) list.push_back(m);
	Target out{t.ex, t.ez};
	int bn = 0;
	for (const MemoryRecord& a : list) {
		if (Claimed(t, UnitKey("s", a.unit))) continue;
		int n = 0;
		for (const MemoryRecord& b : list) n += Sq(a.x - b.x) + Sq(a.z - b.z) <= Sq(A.strike_cluster * MU) ? 1 : 0;
		if (structure != NONE && n <= bn) continue;
		structure = a.unit;
		bn = n;
		out.x = a.x;
		out.z = a.z;
	}
	return out;
}

void Brain::Strikes(Team& t) {
	if (config.strategicLaunch == 0) return;
	for (const int u : world.TeamUnits(t.team)) {
		if (KindOf(u) != Kind::Strike || !(world.SiloStore(u) >= 1) || world.BeingBuilt(u)) continue;
		int id = NONE;
		const Target p = StrikeTarget(t, id);
		if (id != NONE) TakeClaim(t, UnitKey("s", id));
		world.Give(u, config.strategicLaunch, {p.x, world.Height(p.x, p.z), p.z}, 0);
		Event e = Make("strike", t.team);
		e.N("unit", u).N("x", std::floor(p.x)).N("z", std::floor(p.z));
		if (id != NONE) e.N("target", id);
		Emit(e);
	}
}

// the ship just added may complete a group, which goes out
void Brain::PruneFleet(Team& t) {
	std::set<int> members;
	std::erase_if(t.navPool, [&](int u) {
		return !Alive(u) || world.TeamOf(u) != t.team || KindOf(u) != Kind::Naval || DefOf(u).mobileFactory
			|| world.BeingBuilt(u) || world.Transporter(u) != NONE || !members.insert(u).second;
	});
}

// MOV-011 v5: a group sets out with its submersibles down; the order acts at once and leaves the unit's queue alone
void Brain::DiveFleet(const std::vector<int>& ships) {
	for (const int v : ships)
		if (Valid(v) && DefOf(v).fields.divesInFleet && !world.Submerged(v))
			world.Give(v, Orders::CUSTOM_DIVE, {1.0f}, OPT_SHIFT);   // DESIGN: ORD-008's parameter, 1 is down
}

void Brain::NavalGroup(Team& t) {
	PruneFleet(t);
	if (t.navPool.empty() || static_cast<float>(t.navPool.size()) < A.naval_wave) return;
	const Def& d = DefOf(t.navPool.front());
	Target to = EnemyTarget(t, d.move);
	if (to.pending) return;
	bool approach = false;
	if (to.reach == Reach::No) {   // the target is on land: as near as the water goes
		const Way w = FindRoute(d.move, t.sx, t.sz, to.x, to.z);
		if (w && w.r->pts.size() >= 2) {   // DESIGN: the Lua's
			to.x = w.r->pts.back().x;
			to.z = w.r->pts.back().z;
			approach = true;
		}
	}
	const std::vector<int> ships = t.navPool;
	DiveFleet(ships);
	for (const int v : ships)
		if (Valid(v)) Fight(v, to.x, 0, to.z);
	t.fleetOut = true;
	Event e = Make("attack", t.team);
	e.N("size", static_cast<int>(ships.size())).B("naval", true).N("x", to.x).N("z", to.z);
	if (approach) e.B("approach", true);
	if (!d.move.empty()) e.S("move", d.move);
	Emit(e);
	t.navPool.clear();
}

// AI-004 R2: the first scout to the enemy's start; later ones round the points nearest it, then on to it
void Brain::ScoutOut(Team& t, int unit) {
	++t.scoutN;
	t.scouted = true;
	t.scoutAlive = unit;
	t.lastScout = Frame();
	Point2 g{t.ex, t.ez};
	const auto Queue = [&](int cmd, float x, float z) { world.Give(unit, cmd, {x, world.Height(x, z), z}, OPT_SHIFT); };
	if (t.scoutN > 1 && PointCount() > 0) {
		struct Row { int i; float d; };
		std::vector<Row> rows;
		for (int i = 0; i < PointCount(); ++i) {
			const auto& p = config.points[static_cast<size_t>(i)];
			rows.push_back({i, Sq(p.x - t.ex) + Sq(p.z - t.ez)});
		}
		std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.d != b.d ? a.d < b.d : a.i < b.i; });
		const int n = std::max(1, static_cast<int>(std::min(static_cast<float>(rows.size()), A.scout_points)));
		const auto& p = config.points[static_cast<size_t>(rows[static_cast<size_t>((t.scoutN - 2) % n)].i)];
		g = {p.x, p.z};
		Queue(CMD_MOVE, g.x, g.z);
	}
	Queue(CMD_MOVE, t.ex, t.ez);
	// Mirror a patrol leg that would cross an edge. Use the destination
	// height, including after reflection on small maps.
	const auto leg = [](float origin, float delta, float extent) {
		const float edge = std::max(0.0f, extent - 1.0f);
		if (origin + delta < 0 || origin + delta > edge) delta = -delta;
		return std::clamp(origin + delta, 0.0f, edge);
	};
	Queue(CMD_PATROL, leg(t.ex, 300, config.mapX), leg(t.ez, -300, config.mapZ));   // DESIGN: the Lua's leg
	Emit(Make("scout", t.team).N("unit", unit).N("n", t.scoutN).N("x", std::floor(g.x)).N("z", std::floor(g.z)));
}

} // namespace KT1::Core::AI
