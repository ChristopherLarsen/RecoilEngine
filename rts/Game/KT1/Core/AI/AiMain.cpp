/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: an army's setup and the call-ins.

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Core/AI/AiPersonality.h"
#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1::Core::AI {

namespace {
constexpr float REACT_PD_S = 30;   // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
constexpr int WET_SAMPLES = 40;    // DESIGN: the Lua's samples along the line between the starts
float Sq(float v) { return v * v; }

void LeaveWave(Team& t, int unit) {
	if (!t.inWave.erase(unit)) return;
	for (Wave& w : t.waves) std::erase(w.units, unit);
}
} // namespace

std::vector<int> Brain::Keys(const std::map<int, float>& m) const {
	std::vector<int> out;
	for (const auto& [k, v] : m) out.push_back(k);
	return out;
}

// ---------------------------------------------------------------------------- setup

// the nearest point of the sample grid within naval_reach at least naval_depth deep
bool Brain::NearWater(float cx, float cz, Point2& out) {
	const float reach = A.naval_reach * MU;
	bool found = false;
	float wd = 0;
	constexpr float STEP = 64;   // DESIGN: the Lua's grid; its numeric for starts one step back, then adds (the same rounding)
	const float endX = std::min(config.mapX - STEP, cx + reach), endZ = std::min(config.mapZ - STEP, cz + reach);
	for (float x = std::max(STEP, cx - reach) - STEP + STEP; x <= endX; x += STEP) {
		for (float z = std::max(STEP, cz - reach) - STEP + STEP; z <= endZ; z += STEP) {
			const float d = Sq(x - cx) + Sq(z - cz);
			if (!(world.Height(x, z) < -A.naval_depth * MU && d <= Sq(reach) && (!found || d < wd))) continue;
			out = {x, z};
			wd = d;
			found = true;
		}
	}
	return found;
}

// takenOver: the army's base is at its start, wherever its commander went since
void Brain::Setup(int team, bool takenOver) {
	Team t;
	t.team = team;
	const Vec own = world.StartPos(team);
	t.sx = own.x;
	t.sz = own.z;
	if (takenOver) world.GivenStart(team, t.sx, t.sz);
	const bool placed = takenOver && t.sx >= 0;
	std::string cuMove;
	for (const int u : world.TeamUnits(team)) {
		if (KindOf(u) != Kind::Cu) continue;
		const Vec p = world.Position(u);
		if (!placed) {
			t.sx = p.x;
			t.sz = p.z;
		}
		cuMove = DefOf(u).move;
	}
	const auto setting = config.settings.find(team);
	t.setting = setting != config.settings.end() ? setting->second : "level_standard";
	// 14-027: resolve only when creating an army. Its saved setting is already concrete.
	if (t.setting == "level_random") {
		std::vector<std::string> styles;
		for (const auto& [name, values] : config.levels) if (name.starts_with("style_")) styles.push_back(name);
		t.setting = styles.empty() ? "level_standard" : styles[world.Random(static_cast<int>(styles.size())) - 1];
	} else if (t.setting == "level_adaptive") {
		constexpr int GRID = 16;   // DESIGN: sample the centre of each cell for the water share
		int wet = 0;
		for (int x = 0; x < GRID; ++x)
			for (int z = 0; z < GRID; ++z)
				if (world.Height((static_cast<float>(x) + 0.5f) * config.mapX / GRID, (static_cast<float>(z) + 0.5f) * config.mapZ / GRID) < 0) ++wet;
		auto pick = Personality::PickAdaptive({std::max(config.mapX, config.mapZ) / MU, static_cast<float>(wet) / (GRID * GRID)});
		std::replace(pick.begin(), pick.end(), ' ', '_');
		const auto style = "style_" + pick;
		t.setting = config.levels.contains(style) ? style : "level_standard";
	}
	// Initial routing, rally and water checks need this army's settings,
	// even when another AI was the last one stepped.
	A = TeamValues(t);
	state.usingTeam = NONE;   // Use below also applies the resolved map template
	struct Foe { int team; float x, z, d; };
	std::vector<Foe> foes;
	for (const int o : world.Teams()) {
		if (o == team || o == world.Gaia() || world.Allied(o, team)) continue;
		const Vec p = world.StartPos(o);
		float x = p.x, z = p.z;
		world.GivenStart(o, x, z);
		if (x >= 0) foes.push_back({o, x, z, std::sqrt(Sq(x - t.sx) + Sq(z - t.sz))});
	}
	std::sort(foes.begin(), foes.end(), [](const Foe& a, const Foe& b) { return a.d != b.d ? a.d < b.d : a.team < b.team; });
	bool known = false;
	float best = 0, asked = 0;
	for (const Foe& e : foes) {
		if (known && e.d >= best) break;
		Way r;
		if (asked < A.path_candidates) r = FindRoute(cuMove, t.sx, t.sz, e.x, e.z);
		float d = e.d;
		if (r) {
			asked = asked + 1;
			if (!r.r->ok) continue;
			d = r.r->len;
		}
		if (known && !(d < best)) continue;
		best = d;
		known = true;
		t.ex = e.x;
		t.ez = e.z;
	}
	if (!known) {
		t.ex = foes.empty() ? config.mapX - t.sx : foes[0].x;
		t.ez = foes.empty() ? config.mapZ - t.sz : foes[0].z;
	}
	const Point2 gen = Toward(t.sx, t.sz, config.mapX / 2, config.mapZ / 2, -6 * MU);   // DESIGN: the generator cluster
	const Point2 rally = Toward(t.sx, t.sz, config.mapX / 2, config.mapZ / 2, A.rally_ahead * MU);   // DESIGN: the Lua's
	t.gx = gen.x;
	t.gz = gen.z;
	t.rx = rally.x;
	t.rz = rally.z;
	t.hx = t.sx + (t.ex - t.sx) * A.held_rally_share;
	t.hz = t.sz + (t.ez - t.sz) * A.held_rally_share;
	Point2 mine, theirs;
	t.hasWater = NearWater(t.sx, t.sz, mine) && NearWater(t.ex, t.ez, theirs);
	if (t.hasWater) t.water = mine;
	int wet = 0;
	for (int i = 0; i <= WET_SAMPLES; ++i) {
		const float s = static_cast<float>(i) / static_cast<float>(WET_SAMPLES);
		if (world.Height(t.sx + (t.ex - t.sx) * s, t.sz + (t.ez - t.sz) * s) < 0) ++wet;
	}
	t.waterLine = static_cast<float>(wet) / static_cast<float>(WET_SAMPLES + 1) >= A.water_line_share;
	t.side = world.Side(team);
	t.mapKind = !t.hasWater ? "land" : t.waterLine ? "water" : "mixed";
	Team& held = state.teams[team];
	held = t;
	Use(held);
	held.waveSize = A.first_attack_size;
	Emit(Make("setting", team).S("setting", held.setting));
}

// ---------------------------------------------------------------------------- the log (mod option ai_log)

void Brain::LogFrame(Team& t, int f) {
	const Counts c = Count(t.team);
	const Store m = world.Mass(t.team), e = world.Energy(t.team);
	// KT1 lint: allow double printf's arguments
	world.Log(Format("[AI] t=%d team %d eng %d land %d air %d fac %d mex %d gen %d | mass %.0f/%.0f +%.1f energy %.0f/%.0f +%.1f", f / config.fps,
		t.team, c[Kind::Engineer], c[Kind::Land] + c[Kind::Arty] + c[Kind::Scout], c[Kind::Air], c.fac, c[Kind::Mex], c[Kind::Gen],
		static_cast<double>(m.now), static_cast<double>(m.size), static_cast<double>(world.Income(t.team, true)),
		static_cast<double>(e.now), static_cast<double>(e.size), static_cast<double>(world.Income(t.team, false))));
}

// where the army's combat units are (8.2, L6218)
void Brain::Census(Team& t, int f) {
	const auto Idle = [&](int u) { return world.CommandCount(u) <= 0; };
	const auto Defends = [&](int u) {
		const auto d = t.defenders.find(u);
		return d != t.defenders.end() && d->second > static_cast<float>(f);
	};
	std::string rows, samples, lost;
	for (const Kind kind : {Kind::Air, Kind::Land}) {
		int n = 0, pool = 0, dfn = 0, idle = 0, home = 0, inTr = 0;
		std::array<int, 3> ph{};
		for (const int u : world.TeamUnits(t.team)) {
			if (KindOf(u) != kind || world.BeingBuilt(u)) continue;
			++n;
			pool += t.pool.count(u) != 0 ? 1 : 0;
			const auto w = t.inWave.find(u);
			if (w != t.inWave.end())
				for (const Wave& wave : t.waves)
					if (wave.id == w->second) ++ph[static_cast<size_t>(wave.phase)];
			dfn += Defends(u) ? 1 : 0;
			idle += Idle(u) ? 1 : 0;
			inTr += world.Transporter(u) != NONE ? 1 : 0;
			const Vec p = world.Position(u);
			home += Sq(p.x - t.sx) + Sq(p.z - t.sz) < Sq(30 * MU) ? 1 : 0;   // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
		}
		rows += Format("%s%s n=%d pool=%d wave(stage/target/final)=%d/%d/%d defend=%d idle=%d home=%d inTransport=%d", rows.empty() ? "" : " | ",
			KindName(kind), n, pool, ph[0], ph[1], ph[2], dfn, idle, home, inTr);
	}
	const auto First = [&](int u) {
		Order o;
		return world.FirstCommand(u, o) ? std::to_string(o.id) : std::string("none");
	};
	int ns = 0, nl = 0;
	for (const Wave& w : t.waves) {
		for (const int u : w.units) {
			if (ns >= 3 || !Valid(u) || KindOf(u) != Kind::Air) continue;   // DESIGN: the Lua's
			++ns;
			const Vec p = world.Position(u);
			// KT1 lint: allow double printf's arguments
			samples += Format("%s%d %s phase %s at %.0f,%.0f y %.0f speed %.1f order %s goal %.0f,%.0f", samples.empty() ? "" : "; ", u,
				NameOf(u).c_str(), PhaseName(w.phase), static_cast<double>(p.x), static_cast<double>(p.z), static_cast<double>(p.y),
				static_cast<double>(world.Speed(u)), First(u).c_str(), static_cast<double>(w.target.x), static_cast<double>(w.target.z));
		}
	}
	for (const int u : world.TeamUnits(t.team)) {
		if (nl >= 2 || KindOf(u) != Kind::Land || world.BeingBuilt(u) || t.pool.count(u) != 0 || t.inWave.count(u) != 0 || Defends(u) || !Idle(u)) continue;   // DESIGN: the Lua's
		++nl;
		const Vec p = world.Position(u);
		const int tr = world.Transporter(u);
		const Vec q = tr != NONE ? world.Position(tr) : Vec{};
		const auto c = t.carried.find(u);
		// KT1 lint: allow double printf's arguments
		const std::string in = tr != NONE ? Format("transport %d at %.0f,%.0f y %.0f", tr, static_cast<double>(q.x), static_cast<double>(q.z),
			static_cast<double>(q.y)) : "none";
		const std::string record = c != t.carried.end() ? Format("landing %.0f,%.0f", static_cast<double>(c->second.x), static_cast<double>(c->second.z)) : "none";   // KT1 lint: allow double printf's arguments
		lost += Format("%s%d %s at %.0f,%.0f carried=%s in %s (order %s) carry-record %s", lost.empty() ? "" : "; ", u, NameOf(u).c_str(),
			static_cast<double>(p.x), static_cast<double>(p.z), c != t.carried.end() ? "true" : "false", in.c_str(),   // KT1 lint: allow double printf's arguments
			tr != NONE ? First(tr).c_str() : "none", record.c_str());
	}
	world.Log(Format("[AI] census t=%d team %d: %s | waves %d, next wave size %d | %s | stranded: %s", f / config.fps, t.team, rows.c_str(),
		static_cast<int>(t.waves.size()), static_cast<int>(t.waveSize), samples.c_str(), lost.c_str()));
}

// ---------------------------------------------------------------------------- the call-ins

// 14-019: the original grants OmniCheat through a commander. A shared
// ally team retains it while any of its cheating AI commanders survives.
std::map<int, bool> Brain::OmniAllies(int removed) {
	std::map<int, bool> allies;
	if (!config.lobby.omni) return allies;
	for (const int team : config.cheats) {
		if (!state.teams.contains(team) && !state.waiting.contains(team)) continue;
		bool& active = allies[world.AllyOf(team)];
		if (active) continue;
		for (const int u : world.TeamUnits(team)) {
			if (u == removed || !Alive(u) || KindOf(u) != Kind::Cu || world.BeingBuilt(u)) continue;
			active = true;
			break;
		}
	}
	return allies;
}

// an army whose players left: set up like one of the start's, from what it owns now
void Brain::Adopt(int team) {
	if (!state.started) {
		state.waiting.insert(team);
		return;
	}
	if (state.teams.count(team) != 0) return;
	Setup(team, true);
	Team& t = state.teams.at(team);
	for (const int u : world.TeamUnits(team)) {
		if (!Alive(u) || world.BuildProgress(u) < 1) continue;
		const Def& d = DefOf(u);
		OwnerRates(u, d, team, NONE);
		ResumeUnit(t, u, d.kind);
	}
}

constexpr float ASSIST_MOST = 20;   // DESIGN: seconds at one factory without a look at other work

void Brain::GameFrame(int f) {
	const float now = static_cast<float>(f);
	if (!state.started) {
		for (const int team : state.waiting) Setup(team);
		state.started = true;
		state.waiting.clear();
		for (const int u : world.AllUnits())
			if (world.BuildProgress(u) >= 1) UnitFinished(u, world.DefOf(u), world.TeamOf(u));
	}
	for (auto& [team, t] : state.teams) {
		Use(t);
		for (const int u : Keys(t.retask)) {   // builders whose wait is over (AI-003 R1)
			const auto due = t.retask.find(u);
			if (due == t.retask.end() || !(due->second <= now)) continue;
			t.retask.erase(due);
			// the opening pause (AiBuild Task, AI-001): Task only runs on an empty queue, so it is lifted here, once
			// open_delay is reached, only while a CMD_WAIT is in front (giving it again takes it out; idempotent)
			Order front;
			if (!Alive(u) || world.TeamOf(u) != team || world.BeingBuilt(u)) continue;
			if (KindOf(u) == Kind::Scout) {
				if (world.CommandCount(u) == 0 && world.Transporter(u) == NONE) ScoutOut(t, u);
				continue;
			}
			if (DefOf(u).Generates()) {
				Park(t, u);
				continue;
			}
			const auto opening = t.jobs.find(u);
			if (KindOf(u) == Kind::Cu && opening != t.jobs.end() && opening->second.what == "gen"
					&& opening->second.start < F(A.open_delay) && now >= F(A.open_delay)
					&& world.FirstCommand(u, front) && front.id == CMD_WAIT) {
				world.Give(u, CMD_WAIT, {}, 0);
				continue;
			}
			if (world.CommandCount(u) <= 0) Task(t, u);
		}
		for (const int u : Keys(t.nextPoll)) {   // factories on their timer (AI-003 R2)
			const auto due = t.nextPoll.find(u);
			if (due == t.nextPoll.end() || !(due->second <= now)) continue;
			due->second = now + Retask(A.factory_retry);
			if (!Alive(u) || world.TeamOf(u) != team) {
				t.nextPoll.erase(u);
				continue;
			}
			const Def& d = DefOf(u);
			if (!PollsProducts(d)) {
				t.nextPoll.erase(u);
				continue;
			}
			// a factory that came from another army is paused in the middle of its work; no task here ever pauses one
			if (!d.mobileFactory && !world.BeingBuilt(u) && world.Paused(u)) {
				world.Give(u, CMD_WAIT, {}, 0);
				continue;
			}
			if (world.BeingBuilt(u) || world.Upgrading(u) || world.Building(u) != NONE) continue;
			if (d.mobileFactory ? world.Transporter(u) != NONE || world.CommandCount(u) > 0 : world.FactoryCommandCount(u) > 0) continue;
			Produce(t, u);
		}
		if (config.log && f % (10 * config.fps) == 0) LogFrame(t, f);   // DESIGN: the Lua's 10 s
		if (config.log && f % (60 * config.fps) == 0) Census(t, f);     // DESIGN: the Lua's 60 s
		if (f % config.fps == 0) {
			for (const int u : world.TeamUnits(team)) {   // builders that went idle without an idle event
				const Kind k = KindOf(u);
				if ((k != Kind::Cu && k != Kind::Engineer) || t.retask.count(u) != 0 || world.BeingBuilt(u)
						|| !Alive(u) || world.Transporter(u) != NONE || world.Upgrading(u)) continue;
				if (world.CommandCount(u) > 0) {   // a guard never goes idle: end an assist job after the retask interval (AI-009-A)
					const auto j = t.jobs.find(u);
					if (j == t.jobs.end() || (j->second.what != "assist" && j->second.what != "help_upgrade") || now - j->second.start < Retask(A.engineer_retask)) continue;
					const bool upgrade = j->second.what == "help_upgrade";
					if (upgrade && world.Upgrading(j->second.target)) continue;
					// A player or another task may have replaced the guard, or
					// queued work behind it. Retire only this tagged assist order.
					Order front;
					// The engine puts its own repair in front of the guard while the factory makes
					// a unit. It ends between two units, or after ASSIST_MOST; never forget the
					// job before, or nothing ends the guard (code review C-ai, 2 January 2027).
					if (!world.FirstCommand(u, front)) continue;
					if (front.internal) {
						if (!upgrade && now - j->second.start < F(ASSIST_MOST)) continue;
						if (!world.FirstGiven(u, front)) continue;
					}
					if (front.id == CMD_GUARD && front.hasParam &&   // an upgraded factory's guards have moved to its new unit
							(upgrade || j->second.target == NONE || !Valid(j->second.target) || front.param == static_cast<float>(j->second.target))) {
						if (front.tag > 0) world.Give(u, CMD_REMOVE, {static_cast<float>(front.tag)}, 0);
						else if (world.CommandCount(u) == 1) world.Give(u, CMD_STOP, {}, 0);
						else continue;
					}
				}
				if (t.jobs.erase(u) != 0) Emit(Make("job_end", team).N("unit", u));
				t.retask[u] = now + Retask(A.engineer_retask);
			}
			if (f > 0 && f % (5 * config.fps) == 0) MexUpgrades(t);   // PARITY:14-075 five-second economy check
			if (!t.navPool.empty()) NavalGroup(t);
			SendWave(t);
			SeeAir(t);
			if (DetMath::Mod(now, F(A.scan_every)) == 0) Scan(t, now);
			if (f % (5 * config.fps) == 0) Strikes(t);   // DESIGN: the Lua's 5 s
			if (t.scoutAlive == NONE && t.scouted && now - t.lastScout >= F(A.scout_every)) t.scoutDue = true;
		}
		if (f % config.framesPerTick == 0) {
			Waves(t);
			Landed(t);
		}
	}
}

// A mobile generator makes its income standing still: once to a free place among the base's generators, and it stays there.
void Brain::Park(Team& t, int unit) {
	if (const auto j = t.jobs.find(unit); j != t.jobs.end() && j->second.what == "park") return;
	if (world.Transporter(unit) != NONE) {
		t.retask[unit] = Frame() + F(1);
		return;
	}
	Vec p;
	if (!Spot(t, world.DefOf(unit), t.gx, t.gz, 700, p)) p = {t.gx, world.Height(t.gx, t.gz), t.gz};   // DESIGN: the generators' reach
	Give(t, unit, CMD_MOVE, {p.x, p.y, p.z}, "park");
	SetJob(t, unit, "park", NONE);
}

void Brain::UnitFromFactory(int factory, int team) {
	Team* t = Find(team);
	if (t == nullptr) return;
	Use(*t);
	Emit(Make("job_end", team).N("unit", factory).B("factory", true));
	t->nextPoll[factory] = Frame() + Retask(A.factory_retry);
}

// 14-052/076: idle ships and transferred units can miss the usual finish
// callback. Queue them once, without touching orders already in progress.
void Brain::PoolIdle(Team& t, int unit, Kind kind) {
	if (DefOf(unit).mobileFactory) {
		t.nextPoll.try_emplace(unit, Frame());
		return;
	}
	if ((kind != Kind::Naval && !IsCombat(kind)) || !Alive(unit) || world.TeamOf(unit) != t.team
			|| world.BeingBuilt(unit) || world.Transporter(unit) != NONE || world.CommandCount(unit) > 0
			|| t.inWave.contains(unit) || t.carried.contains(unit) || t.landedUnits.contains(unit)) return;
	if (kind == Kind::Naval) {
		if (std::find(t.navPool.begin(), t.navPool.end(), unit) == t.navPool.end()) t.navPool.push_back(unit);
	} else {
		t.pool.insert(unit);
	}
}

void Brain::UnitIdle(int unit, int def, int team) {
	Team* t = Find(team);
	if (t == nullptr) return;
	Use(*t);
	const Kind k = config.DefAt(def).kind;
	if (k == Kind::Scout) {
		// Defer an interrupted patrol. A rejected order can itself report idle.
		t->retask.try_emplace(unit, Frame() + static_cast<float>(config.fps));
		return;
	}
	if (k != Kind::Cu && k != Kind::Engineer) {
		PoolIdle(*t, unit, k);
		return;
	}
	if (t->jobs.erase(unit) != 0) Emit(Make("job_end", team).N("unit", unit));
	// Repeated idle notifications must not keep pushing the deadline away.
	t->retask.try_emplace(unit, Frame() + Retask(A.engineer_retask));
}

std::pair<float, float> Brain::Multipliers(int owner) const {
	const auto t = state.teams.find(owner);
	if (t == state.teams.end()) return {1, 1};
	const auto values = TeamValues(t->second);
	const bool cheat = config.cheats.count(owner) != 0;
	return {(cheat ? values.cheat_income : 1.0f) * values.income_bonus, cheat ? config.lobby.buildMult : 1.0f};
}

// Enhancements supply absolute work and extra production. Reapply the
// owner's share of base production on each install or removal.
void Brain::EnhancementRates(int team, int def, float& rate, float& mass, float& energy) const {
	const auto [income, build] = Multipliers(team);
	rate *= build;
	const Def& d = config.DefAt(def);
	mass += d.makeMass * (income - 1);
	energy += d.makeEnergy * (income - 1);
}

// 15-038: KT1 retains the unit on transfer. Replace its old army's bonus
// without resetting enhancements or issuing a second set of finish orders.
void Brain::OwnerRates(int unit, const Def& d, int team, int oldTeam) {
	const auto [oldIncome, oldBuild] = Multipliers(oldTeam);
	const auto [income, build] = Multipliers(team);
	if (income != oldIncome && (d.makeMass > 0 || d.makeEnergy > 0))
		world.AddExtra(unit, d.makeMass * (income - oldIncome), d.makeEnergy * (income - oldIncome));
	if (build != oldBuild) world.SetBuildRate(unit, build / oldBuild);
}

void Brain::UnitGiven(int unit, int def, int team, int oldTeam) {
	if (team == oldTeam) return;
	UnitDestroyed(unit, oldTeam);
	if (world.BuildProgress(unit) < 1) return;
	const Def& d = config.DefAt(def);
	OwnerRates(unit, d, team, oldTeam);
	if (Team* t = Find(team)) ResumeUnit(*t, unit, d.kind);
}

// Inherited units have already finished. Preserve movement, builds, rally
// orders and mode settings, then register them with the new army's timers.
void Brain::ResumeUnit(Team& t, int unit, Kind kind) {
	Use(t);
	PoolIdle(t, unit, kind);
	if (IsFactory(kind) || DefOf(unit).giantFactory) t.nextPoll[unit] = Frame();
	if (kind == Kind::Engineer || kind == Kind::Cu || DefOf(unit).Generates()) t.retask[unit] = Frame();
	if (kind == Kind::Scout && Alive(unit) && world.Transporter(unit) == NONE) {
		if (world.CommandCount(unit) == 0) ScoutOut(t, unit);
		else {
			t.scouted = true;
			t.scoutAlive = unit;
			t.lastScout = Frame();
		}
	}
}

void Brain::UnitFinished(int unit, int def, int team) {
	Team* t = Find(team);
	if (t == nullptr) return;
	Use(*t);
	const Def& d = config.DefAt(def);
	const Kind k = d.kind;
	OwnerRates(unit, d, team, NONE);
	// 14-001: use the game's own selector, so the order state and button agree.
	// Legacy return_fire maps to Free as in GuardLogic::FireFromEngine.
	const auto mode = d.fields.startMode;
	if (mode != UnitFields::StartMode::Default) {
		const auto fire = mode == UnitFields::StartMode::HoldFire ? Orders::FireState::Hold :
			mode == UnitFields::StartMode::Ground ? Orders::FireState::Ground : Orders::FireState::Free;
		world.Give(unit, Orders::CUSTOM_FIRE_STATE, {static_cast<float>(fire)}, 0);
	}
	if (d.fields.hasSurfaceOverride)
		world.Give(unit, Orders::CUSTOM_AUTO_SURFACE, {d.fields.surfaceToAttack ? 1.0f : 0.0f}, 0);
	// 14-051: hold the mobile producer at its current station. Do not
	// replace an existing waypoint or put the producer into a moving group.
	if (d.mobileFactory) {
		t->nextPoll[unit] = Frame();
		return;
	}
	if (k == Kind::Naval) {
		if (std::find(t->navPool.begin(), t->navPool.end(), unit) == t->navPool.end()) t->navPool.push_back(unit);
		NavalGroup(*t);
	} else if (IsCombat(k)) {
		const Wave* w = Reinforce(*t, unit, d);
		if (w != nullptr) {   // a wave already at the enemy: straight to it
			const Point2 to = w->phase == Phase::Final ? w->goal : w->target;
			Fight(unit, to.x, 0, to.z);
			Emit(Make("reinforce", team).N("unit", unit));
		} else {
			t->pool.insert(unit);
			const bool held = A.attack_after > 0 && !t->firstSent && A.held_rally_share > 0;
			const float rx = held ? t->hx : t->rx, rz = held ? t->hz : t->rz;
			Fight(unit, rx, world.Height(rx, rz), rz);
		}
	} else if (k == Kind::Scout) {
		ScoutOut(*t, unit);
	}
	if (d.Generates()) t->retask[unit] = Frame() + F(1);   // the factory's rally order comes after this call
	if (k == Kind::Cu || k == Kind::Engineer) {
		if (k == Kind::Engineer) world.Give(unit, CMD_STOP, {}, 0);   // straight to work
		t->retask[unit] = Frame();
	}
	if (!IsFactory(k) && !d.giantFactory) return;
	t->nextPoll[unit] = Frame();
	if (k == Kind::FacNav) return;
	world.Give(unit, CMD_MOVE_STATE, {1}, 0);
	world.Give(unit, CMD_MOVE, {t->rx, world.Height(t->rx, t->rz), t->rz}, 0);   // rally point for new units
}

// AI-006: units near an attacked structure go to it
void Brain::UnitDamaged(int unit, int def, int team, int attacker, int attackerDef, int attackerTeam) {
	Team* t = Find(team);
	if (t == nullptr) return;
	if (attackerTeam == NONE || world.Allied(team, attackerTeam)) return;
	const Def& hit = config.DefAt(def);
	if (hit.canMove) return;
	const float f = Frame();
	const auto until = t->defendUntil.find(unit);
	if (until != t->defendUntil.end() && until->second > f) return;
	t->defendUntil[unit] = f + F(5);   // DESIGN: the Lua's 5 s
	Use(*t);
	const Vec p = world.Position(unit);
	const int ally = world.AllyOf(team);
	float threat = 0;
	bool seen = false;
	for (const int e : world.UnitsIn(p.x, p.z, A.defence_reach * MU, NONE)) {
		const Def& d = DefOf(e);
		if (world.Allied(world.TeamOf(e), team) || !d.canMove || !Visible(e, ally)) continue;
		threat = threat + d.metalCost;
		seen = true;
	}
	if (attackerDef != NONE && !seen) threat = config.DefAt(attackerDef).metalCost;
	struct Row { int unit; float d; };
	std::vector<Row> list, wave;
	for (const int v : world.UnitsIn(p.x, p.z, A.defence_pull * MU, team)) {
		if (!IsCombat(KindOf(v)) || !Alive(v) || DefOf(v).mobileFactory || world.BeingBuilt(v)
				|| world.Transporter(v) != NONE || t->carried.contains(v)) continue;
		const Vec q = world.Position(v);
		(t->inWave.count(v) != 0 ? wave : list).push_back({v, Sq(q.x - p.x) + Sq(q.z - p.z)});
	}
	if (list.empty()) list = wave;   // every unit near is in a wave: one is pulled off it
	std::sort(list.begin(), list.end(), [](const Row& a, const Row& b) { return a.d != b.d ? a.d < b.d : a.unit < b.unit; });
	int sent = 0;
	float cost = 0;
	for (const Row& e : list) {
		if (static_cast<float>(sent) >= A.defence_units || (sent >= 1 && cost >= threat * A.defence_ratio)) break;
		// A temporary assignment must not be overwritten by the old group.
		LeaveWave(*t, e.unit);
		t->landedUnits.erase(e.unit);
		t->pool.insert(e.unit);
		t->defenders[e.unit] = f + F(A.defence_hold);
		Fight(e.unit, p.x, world.Height(p.x, p.z), p.z);
		++sent;
		cost = cost + DefOf(e.unit).metalCost;
	}
	t->threatUntil = f + F(A.defence_hold);
	if (t->setting != "level_low" && t->pdUntil <= f) ReactivePd(*t, unit, p.x, p.z, attacker);
	Event e = Make("defend", team);
	e.N("unit", unit).N("sent", sent).N("threat", std::floor(threat)).N("answer", std::floor(cost));
	if (hit.kind != Kind::None) e.S("what", KindName(hit.kind));
	Emit(e);
}

// AI-009 v2 R1b: the nearest engineer builds a point defence beside the hit structure, towards the attacker
void Brain::ReactivePd(Team& t, int, float x, float z, int attacker) {
	int best = NONE, pd = NONE;
	float bd = 0;
	for (const int e : world.TeamUnits(t.team)) {
		if (KindOf(e) != Kind::Engineer || !Alive(e) || world.BeingBuilt(e) || world.Upgrading(e)
				|| world.Transporter(e) != NONE || t.carried.contains(e)) continue;
		const Options o = OptionsOf(e);
		if (!o.Any(Kind::Pd)) continue;
		const Vec p = world.Position(e);
		const float d = Sq(p.x - x) + Sq(p.z - z);
		if (best != NONE && !(d < bd)) continue;
		best = e;
		bd = d;
		pd = o.First(Kind::Pd);
	}
	if (best == NONE) return;
	float ax = x, az = z;
	if (attacker != NONE && Valid(attacker)) {
		const Vec p = world.Position(attacker);
		ax = p.x;
		az = p.z;
	}
	const float dx = ax - x, dz = az - z;
	const float dl = std::max(std::sqrt(dx * dx + dz * dz), 1.0f);
	for (const float r : {48.0f, 72.0f, 96.0f, 128.0f}) {   // DESIGN: the Lua's
		const float bx = x + dx / dl * r, bz = z + dz / dl * r;
		const Vec b{bx, world.Height(bx, bz), bz};
		if (!world.TestBuild(pd, b)) continue;
		Build(t, best, pd, b, "pd");
		t.pdUntil = Frame() + F(REACT_PD_S);
		Emit(Make("reactive_pd", t.team).N("unit", best).N("x", std::floor(bx)).N("z", std::floor(bz)));
		return;
	}
}

void Brain::UnitDestroyed(int unit, int team) {
	// Unit IDs can be reused before the next scan. Transfer also comes
	// through here, including gifts from armies with no AI of their own.
	for (auto& [ally, seen] : state.seen) seen.units.erase(unit);
	Team* t = Find(team);
	if (t == nullptr) return;
	t->jobs.erase(unit);
	t->retask.erase(unit);
	t->nextPoll.erase(unit);
	t->pool.erase(unit);
	LeaveWave(*t, unit);
	std::erase(t->navPool, unit);
	t->defenders.erase(unit);
	std::erase_if(t->reserves, [unit](const auto& kv) { return kv.second.unit == unit; });
	std::erase_if(state.points, [unit](const auto& kv) { return kv.second.unit == unit; });
	t->expanders.erase(unit);
	t->defendUntil.erase(unit);
	t->engOrder.erase(unit);
	t->carried.erase(unit);
	t->carryBusy.erase(unit);
	t->landedUnits.erase(unit);
	if (t->scoutAlive != unit) return;
	t->scoutAlive = NONE;
	t->lastScout = Frame();
}

} // namespace KT1::Core::AI
