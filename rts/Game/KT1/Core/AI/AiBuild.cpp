/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: builders (the command unit and the engineers): the economy state and the next task.

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Core/AI/AiCommander.h"
#include "Game/KT1/Core/AI/AiRoles.h"

namespace KT1::Core::AI {

namespace {
int PhaseRank(const std::string& phase) {
	return phase == "opening" ? 1 : phase == "expansion" ? 2 : phase == "tech" ? 3 : 4;   // DESIGN: the Lua's
}
} // namespace

// ---------------------------------------------------------------------------- points

bool Brain::DryWay(float x, float z, float px, float pz) {
	const DryKey key{static_cast<int>(std::floor(x / 256)), static_cast<int>(std::floor(z / 256)), px, pz};   // DESIGN: the Lua's cells
	const auto held = state.dry.find(key);
	if (held != state.dry.end()) return held->second;
	state.dry[key] = false;
	const float dx = px - x, dz = pz - z;
	const float d = std::sqrt(dx * dx + dz * dz);
	const int last = static_cast<int>(std::floor(d / 32));   // DESIGN: the Lua's
	for (int k = 0; k <= last; ++k) {
		const float t = static_cast<float>(k) * 32 / std::max(d, 1.0f);   // DESIGN: the Lua's
		if (world.Height(x + (px - x) * t, z + (pz - z) * t) < 0) return false;
	}
	state.dry[key] = true;
	return true;
}

int Brain::PickPoint(Team& t, int unit, bool outward) {
	const Vec p = world.Position(unit);
	int best = NONE;
	float bd = 0;
	const float f = Frame();
	const bool isCu = KindOf(unit) == Kind::Cu;
	const std::string move = DefOf(unit).move;
	const auto seen = state.seen.find(world.AllyOf(t.team));
	const bool contestOk = static_cast<float>(t.pool.size()) >= t.waveSize;
	struct Cand { int i; float bias, d; };
	for (int pass = outward ? 1 : 2; pass <= 2; ++pass) {   // DESIGN: the Lua's
		std::vector<Cand> cands;
		for (int i = 0; i < PointCount(); ++i) {
			const float px = config.points[static_cast<size_t>(i)].x, pz = config.points[static_cast<size_t>(i)].z;
			const auto c = state.points.find(i);
			const bool far = (px - t.sx) * (px - t.sx) + (pz - t.sz) * (pz - t.sz) > EXPAND * EXPAND;
			if (!(pass == 2 || far) || (far && f < F(A.expand_after))) continue;   // DESIGN: the Lua's
			if (c != state.points.end() && !(c->second.until < f || !Valid(c->second.unit) || c->second.unit == unit)) continue;
			if (!FreePoint(px, pz)) continue;
			const float mx = px - config.mapX / 2, mz = pz - config.mapZ / 2;   // DESIGN: the Lua's
			float bias = 0.15f * std::sqrt(mx * mx + mz * mz);   // DESIGN: the Lua's
			if (far && contestOk && seen != state.seen.end()) {
				const float reach = A.contest_reach * MU;
				for (const auto& [id, e] : seen->second.units) {
					if ((e.x - px) * (e.x - px) + (e.z - pz) * (e.z - pz) < reach * reach) {
						bias = bias - A.contest_bonus * MU;
						break;
					}
				}
			}
			cands.push_back({i, bias, std::sqrt((px - p.x) * (px - p.x) + (pz - p.z) * (pz - p.z)) + bias});
		}
		std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.d != b.d ? a.d < b.d : a.i < b.i; });
		float asked = 0;
		for (const Cand& c : cands) {
			if (best != NONE && c.d >= bd) break;   // the straight line is a lower bound of the way
			const float px = config.points[static_cast<size_t>(c.i)].x, pz = config.points[static_cast<size_t>(c.i)].z;
			float d = 0;
			bool has = false;
			Way r;
			if (asked < A.path_candidates) r = FindRoute(move, p.x, p.z, px, pz);
			if (r) {
				asked = asked + 1;
				if (r.r->ok) {
					d = r.r->len + c.bias;
					has = true;
				}
			} else if (isCu || DryWay(p.x, p.z, px, pz)) {
				d = c.d;
				has = true;
			}
			if (has && (best == NONE || d < bd)) {
				best = c.i;
				bd = d;
			}
		}
		if (best != NONE) return best;
	}
	return best;
}

// ---------------------------------------------------------------------------- jobs

void Brain::SetJob(Team& t, int unit, const std::string& what, int target) {
	t.jobs[unit] = {Frame(), what, target};
}

void Brain::Build(Team& t, int unit, int def, const Vec& p, const std::string& why) {
	Give(t, unit, -def, {p.x, p.y, p.z, 0}, why.c_str());
	Reserve(t, unit, def, p);
	SetJob(t, unit, why, NONE);
	Emit(Make("job_start", t.team).N("unit", unit).S("what", why).N("x", p.x).N("z", p.z));
}

// 14-052: do useful work before falling back to a standing assist order.
bool Brain::SalvageJob(Team& t, int unit) {
	const Store energy = world.Energy(t.team);
	const Store mass = world.Mass(t.team);
	const bool needEnergy = energy.size > 0 && energy.now < 0.5f * energy.size;
	if (!needEnergy && mass.size > 0 && mass.now >= mass.size) return false;
	const Roles::PlatoonValues v;
	const Vec p = world.Position(unit);
	std::set<int> claimed;
	for (const auto& [builder, job] : t.jobs)
		if (builder != unit && job.what == "reclaim") claimed.insert(job.target);
	std::vector<Roles::Thing> things;
	for (const Salvage& s : world.SalvageNear(unit, v.reclaimReach * MU)) {
		if (claimed.contains(s.orderId) || (needEnergy && s.energy <= 0)) continue;
		things.push_back({s.orderId, s.x / MU, s.z / MU, needEnergy ? s.energy : s.mass});
	}
	const int id = Roles::PickTarget(Roles::Platoon::Reclaim, p.x / MU, p.z / MU, things, v);
	if (id == NONE) return false;
	Give(t, unit, CMD_RECLAIM, {static_cast<float>(id)}, "reclaim");
	SetJob(t, unit, "reclaim", id);
	Emit(Make("job_start", t.team).N("unit", unit).S("what", "reclaim"));
	return true;
}

bool Brain::Assist(Team& t, int unit) {
	const Vec p = world.Position(unit);
	int best = NONE;
	float bd = 0;
	for (const int f : world.TeamUnits(t.team)) {
		if (!IsFactory(KindOf(f)) || world.BeingBuilt(f)) continue;
		const Vec fp = world.Position(f);
		const float d = (fp.x - p.x) * (fp.x - p.x) + (fp.z - p.z) * (fp.z - p.z);
		if (best == NONE || d < bd) {
			best = f;
			bd = d;
		}
	}
	if (best == NONE) return false;
	Give(t, unit, CMD_GUARD, {static_cast<float>(best)}, "assist");
	SetJob(t, unit, "assist", best);
	Emit(Make("job_start", t.team).N("unit", unit).S("what", "assist"));
	return true;
}

// ---------------------------------------------------------------------------- the economy

float Brain::ExpandersWanted(const Team& t) {
	if (t.threatUntil > Frame() || Frame() < F(A.expand_more_at)) return 1;
	const float income = world.Income(t.team, true);
	// A limit on base locations doesn't restrict resource collection (14-072).
	return A.expand_income > 0 ? std::min(A.expanders_max, 1 + std::floor(income / A.expand_income)) : 1;
}

Brain::Eco Brain::Economy(Team& t) {
	const Store m = world.Mass(t.team), e = world.Energy(t.team);
	const float now = Frame();
	const bool early = now < F(A.stall_after);
	const bool low[2] = {!early && m.size > 0 && m.now < A.stall_share * m.size, !early && e.size > 0 && e.now < A.stall_share * e.size};
	bool stalled[2] = {false, false};
	for (size_t r = 0; r < 2; ++r) {   // DESIGN: the Lua's
		if (!low[r]) t.lowSince[r] = NEVER;
		else if (t.lowSince[r] == NEVER) t.lowSince[r] = now;
		stalled[r] = t.lowSince[r] != NEVER && now - t.lowSince[r] >= F(A.stall_hold);
	}
	Eco st;
	st.mass = stalled[0];
	st.energy = stalled[1];
	st.capped = NearCap(world.UnitsUsed(t.team), static_cast<float>(world.UnitLimit(t.team)), A.cap_margin);
	const std::string key = std::string(st.mass ? "m" : "") + (st.energy ? "e" : "") + (st.capped ? "c" : "");
	if (t.hasEcoKey && key == t.ecoKey) return st;
	if ((st.mass || st.energy) && t.ecoKey.find_first_of("me") == std::string::npos) {
		for (const int b : world.TeamUnits(t.team)) {   // a new stall: builders on other jobs are re-tasked
			const auto j = t.jobs.find(b);
			if (j == t.jobs.end() || j->second.what == "gen" || j->second.what == "mex") continue;
			// The assist timer removes just its own order. An emergency STOP
			// here would erase new work queued behind it or a transfer.
			if (j->second.what == "assist" || world.Upgrading(b) || world.Transporter(b) != NONE
					|| world.BeingBuilt(b) || world.CommandCount(b) > 1) continue;
			const Kind k = KindOf(b);
			if (k != Kind::Engineer && k != Kind::Cu) continue;
			world.Give(b, CMD_STOP, {}, 0);
			t.jobs.erase(b);
			t.retask[b] = Frame() + 1;
		}
	}
	t.hasEcoKey = true;
	t.ecoKey = key;
	Emit(Make("economy", t.team).B("stalled_mass", st.mass).B("stalled_energy", st.energy).B("capped", st.capped));
	return st;
}

// opening, expansion, tech, late; the plan only moves forward
void Brain::SetPhase(Team& t, const Counts& c, float time) {
	std::string ph = "opening";
	if (static_cast<float>(c.fac) >= A.store_after_fac && (c[Kind::Mstor] >= 1 || !t.storeOffered) && (c[Kind::Estor] >= 1 || !t.storeOffered))
		ph = "expansion";
	if (t.upgrades >= 1) ph = "tech";
	if (time >= A.strike_at) ph = "late";
	if (!t.phase.empty() && PhaseRank(ph) < PhaseRank(t.phase)) ph = t.phase;
	if (ph == t.phase) return;
	t.phase = ph;
	Emit(Make("phase", t.team).S("phase", ph).N("t", std::floor(time)));
}

bool Brain::UpgradeDue(const Team& t, bool naval, float time, int mex, int ships) const {
	const float m = static_cast<float>(mex);
	if (naval) return !t.navUpgraded && time >= A.naval_upgrade_at && m >= A.naval_upgrade_mex && ships >= 1 && t.upgrades >= 1;
	if (time < A.upgrade_at + t.upgrades * A.upgrade_every) return false;
	return m >= A.upgrade_mex || (time >= A.upgrade_late && m >= A.upgrade_mex_late);
}

Brain::Tiers Brain::FacTiers(int team) {
	Tiers top;
	for (const int u : world.TeamUnits(team)) {
		const Def& d = DefOf(u);
		if (IsFactory(d.kind) && d.tier > top.Of(d.kind) && !world.Barred(world.DefOf(u), team)) top.Of(d.kind) = d.tier;
	}
	return top;
}

int Brain::Helpers(const Team& t, int structure) const {
	int n = 0;
	for (const auto& [u, j] : t.jobs) n += j.target == structure ? 1 : 0;
	return n;
}

// ---------------------------------------------------------------------------- the next task

bool Brain::GenNear(Team& t, int unit, const Options& o, float reach) {
	Vec b;
	if (!Spot(t, o.First(Kind::Gen), t.gx, t.gz, reach, b)) return false;
	Build(t, unit, o.First(Kind::Gen), b, "gen");
	return true;
}

bool Brain::MexFor(Team& t, int unit, const Options& o) {
	const float f = Frame();
	const int i = PickPoint(t, unit, t.expanders.count(unit) != 0);
	if (i == NONE) return false;
	const float px = config.points[static_cast<size_t>(i)].x, pz = config.points[static_cast<size_t>(i)].z;
	const Vec b = world.BuildPos(o.First(Kind::Mex), {px, world.Height(px, pz), pz});
	state.points[i] = {unit, f + F(90)};   // DESIGN: the Lua's 90 s
	Build(t, unit, o.First(Kind::Mex), b, "mex");
	return true;
}

// 1c: one mass and one energy store near the generators, before the factories that follow
bool Brain::TaskStore(Team& t, int unit, const Options& o, const Counts& c) {
	const float f = Frame();
	for (size_t i = 0; i < 2; ++i) {   // DESIGN: the Lua's
		const Kind k = i == 0 ? Kind::Mstor : Kind::Estor;
		if (!o.Any(k) || c[k] >= 1 || (t.storePending[i] != NEVER && t.storePending[i] > f)) continue;
		Vec b;
		if (Spot(t, o.First(k), t.gx, t.gz, 700, b)) {   // DESIGN: the Lua's reach
			t.storePending[i] = f + F(20);   // DESIGN: the Lua's
			Build(t, unit, o.First(k), b, KindName(k));
			return true;
		}
		if (t.noStoreSpotLog < f) {
			t.noStoreSpotLog = f + F(30);   // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
			Emit(Make("store_no_spot", t.team).S("store", KindName(k)));
		}
	}
	return false;
}

// AI-020 v3 R6: with no attack, one point defence, one sensor and one anti-air defence once the stores' factory count stands
bool Brain::TaskDefences(Team& t, int unit, const Options& o, const Counts& c) {
	if (!DefencesOpen(c, A.store_after_fac, t.storeOffered)) return false;   // DESIGN: after the second factory, with the stores
	for (const Kind k : {Kind::Pd, Kind::Radar, Kind::AaDef}) {
		if (!o.Any(k)) continue;
		if (c[k] >= 1) {
			for (const int u : world.TeamUnits(t.team))   // a started one is finished first
				if (DefOf(u).kind == k && world.BeingBuilt(u)) { Help(t, unit, u, "finish"); return true; }
			continue;
		}
		const Point2 a = Toward(t.sx, t.sz, config.mapX / 2, config.mapZ / 2, 12 * MU);   // DESIGN: in front of the start, towards the map centre
		Vec b;
		if (!Spot(t, o.First(k), a.x, a.z, 700, b) && !Spot(t, o.First(k), t.gx, t.gz, 900, b)) continue;   // DESIGN: the stores' reach, then near the generators
		Build(t, unit, o.First(k), b, KindName(k));
		return true;
	}
	return false;
}

// 14-068: one staging pad per air base, two per army, once its economy
// supports construction. KT1 offers the pad to engineers starting at tier one.
bool Brain::TaskAirPad(Team& t, int unit, const Options& o, const Counts& c) {
	if (t.phase == "opening" || !o.Any(Kind::AirPad) || !c[Kind::FacAir] || c[Kind::AirPad] >= 2 || KindOf(unit) != Kind::Engineer) return false;
	Efficiency(t);
	if (t.effMass < 0.9f || t.effEnergy < 1.2f) return false;   // PARITY:14-068 air staging builder
	DropStale(t);
	const auto units = world.TeamUnits(t.team);
	BaseAreas served;
	for (const int u : units) {
		if (KindOf(u) != Kind::AirPad) continue;
		const Vec p = world.Position(u);
		served.Add(p.x, p.z);
	}
	for (const auto& [cell, r] : t.reserves)
		if (config.DefAt(r.def).kind == Kind::AirPad) served.Add(r.x, r.z);
	if (served.sites.size() >= 2) return false;
	for (const int u : units) {
		if (KindOf(u) != Kind::FacAir || world.BeingBuilt(u)) continue;
		const Vec p = world.Position(u);
		if (served.Contains(p.x, p.z)) continue;
		Vec site;
		if (!Spot(t, o.First(Kind::AirPad), p.x, p.z, EXPAND / 2, site)) continue;
		Build(t, unit, o.First(Kind::AirPad), site, "airpad");
		return true;
	}
	return false;
}

// The Gantry (owner, 2027-01-02): the fourth-tier units in its list are built only there. One stands per army; a lost one is
// built again, whether or not a giant is alive. What it builds is ProduceGiant's.
bool Brain::TaskGantry(Team& t, int unit, int def) {
	for (const int u : world.TeamUnits(t.team))
		if (DefOf(u).giantFactory && Alive(u)) return false;
	DropStale(t);
	for (const auto& [cell, r] : t.reserves)
		if (config.DefAt(r.def).giantFactory) return false;
	const Point2 a = Toward(t.sx, t.sz, config.mapX / 2, config.mapZ / 2, 22 * MU);   // DESIGN: where the factories go
	Vec p;
	if (!Spot(t, def, a.x, a.z, 900, p)) {   // DESIGN: the factories' reach
		if (t.noTechSpotLog < Frame()) {
			t.noTechSpotLog = Frame() + F(30);   // KT1 lint: allow frame-literal,number-label DESIGN: as TaskTech's, which shares it
			Emit(Make("gantry_no_spot", t.team).S("def", config.DefAt(def).name));
		}
		return false;
	}
	Build(t, unit, def, p, "gantry");
	return true;
}

// 14-075: mobile fourth-tier projects are built by engineers on the
// played roster. Only offer a project the builder actually has.
bool Brain::TaskGiant(Team& t, int unit, const Counts& c) {
	if (!c.tech.fac3 || !c.tech.units3 || KindOf(unit) != Kind::Engineer) return false;
	Tech::Have have = c.tech;
	have.giants = 0;
	have.giantOffered = true;
	if (Tech::NextStep(have) != Tech::Step::Giant) return false;
	if (const int gantry = GantryFor(config, DefOf(unit)); gantry != NONE) return TaskGantry(t, unit, gantry);
	if (c.tech.giants) return false;
	DropStale(t);
	for (const auto& [cell, r] : t.reserves) {
		const Def& d = config.DefAt(r.def);
		if (d.tier >= 4 && d.canMove) return false;
	}
	// Commander definitions include future engineering suites. Rank only legal orders.
	const Def& builder = DefOf(unit);
	for (const int id : builder.options) {
		if (builder.kind == Kind::Cu && !world.SuiteAllows(unit, id)) continue;
		const Def& d = config.DefAt(id);
		if (!d.Giant() || d.kind != Kind::Land) continue;
		Vec p;
		if (!Spot(t, id, t.rx, t.rz, EXPAND, p)) continue;
		Build(t, unit, id, p, "giant");
		return true;
	}
	return false;
}

// 1d: the next tier of the land, then the air factory, then the shipyard
bool Brain::TaskTech(Team& t, int unit, const Options& o, const Counts& c, Tiers& tops, float time) {
	const float f = Frame();
	const Store m = world.Mass(t.team);
	if (c[Kind::FacAir] < 1 && o.FacAt(Kind::FacAir, 1) != NONE && static_cast<float>(c.fac) + 1 >= A.air_factory_as) return false;   // AI-020 R4: the air factory before the next tier
	for (const Kind kk : {Kind::FacLand, Kind::FacAir, Kind::FacNav}) {
		const bool nav = kk == Kind::FacNav;
		const int def = tops.Of(kk) >= 1 ? o.FacAt(kk, tops.Of(kk) + 1) : NONE;
		if (def == NONE || !c.CanAdvance(config.DefAt(def).tier) || !UpgradeDue(t, nav, time, c[Kind::Mex], c[Kind::Naval])) continue;
		if (m.size > 0 && m.now < 0.3f * m.size && time < A.upgrade_force) continue;   // DESIGN: not while short of mass
		Point2 a = Toward(t.sx, t.sz, config.mapX / 2, config.mapZ / 2, 22 * MU);   // DESIGN: the Lua's
		if (nav && t.hasWater) a = t.water;
		Vec b;
		const bool site = Spot(t, def, a.x, a.z, nav ? 30 * MU : 900, b);   // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
		if (!site) {
			if (t.noTechSpotLog < f) {
				t.noTechSpotLog = f + F(30);   // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
				Emit(Make("tech_no_spot", t.team).S("to", config.DefAt(def).name).N("mex", c[Kind::Mex]));
			}
			continue;
		}
		t.facPending = f + F(10);   // DESIGN: the Lua's
		if (nav) t.navUpgraded = true;
		else t.upgrades = t.upgrades + 1;
		const Def& d = config.DefAt(def);
		Event e = Make("upgrade", t.team);
		e.N("unit", unit).S("to", d.name).S("how", "build").N("aix_tier", d.tier);
		if (d.classed) e.S("aix_class", d.cls);
		Emit(e);
		Build(t, unit, def, b, std::string(KindName(kk)) + "_t" + std::to_string(static_cast<int>(d.tier)));
		return true;
	}
	return false;
}

// 15-038: use an existing factory budget slot at an established resource
// site. An engineer already there need not travel back to the start.
bool Brain::TaskOutpost(Team& t, int unit, int land, int naval) {
	if (KindOf(unit) != Kind::Engineer) return false;
	const Vec p = world.Position(unit);
	const float dx = p.x - t.sx, dz = p.z - t.sz;
	if (dx * dx + dz * dz <= EXPAND * EXPAND) return false;
	bool held = false;
	for (const int u : world.UnitsIn(p.x, p.z, EXPAND, t.team)) {
		if (KindOf(u) == Kind::Mex && !world.BeingBuilt(u)) { held = true; break; }
	}
	if (!held) return false;
	DropStale(t);
	Vec site;
	if (naval != NONE && config.lobby.naval != 0) {
		const BaseAreas bases = Bases(t, true);
		Point2 water;
		if ((config.lobby.naval == UNLIMITED || static_cast<int>(bases.sites.size()) < config.lobby.naval)
				&& NearWater(p.x, p.z, water) && !bases.Contains(water.x, water.z)
				&& Spot(t, naval, water.x, water.z, 30 * MU, site)) {   // DESIGN: same yard search as the first
			t.facPending = Frame() + F(10);   // DESIGN: as for the home factory
			Build(t, unit, naval, site, "fac_nav");
			return true;
		}
	}
	const BaseAreas bases = Bases(t, false);
	if (!bases.Allows(config.lobby.land == UNLIMITED ? UNLIMITED : 1 + config.lobby.land, p.x, p.z)) return false;
	if (!Spot(t, land, p.x, p.z, EXPAND, site)) return false;
	t.facPending = Frame() + F(10);   // DESIGN: as for the home factory
	Build(t, unit, land, site, KindName(Kind::FacLand));
	return true;
}

// 2: factories one at a time, land first, the third an air factory; paced by the extractors
bool Brain::TaskFactory(Team& t, int unit, const Options& o, const Counts& c, Tiers& tops, float time) {
	const float f = Frame();
	const bool cheat = config.cheats.count(t.team) != 0;
	const float k = cheat ? A.cheat_income : 1.0f;
	const float extra = cheat ? 1.0f : 0.0f;
	if (!(o.Any(Kind::FacLand) || o.Any(Kind::FacAir)) || c.buildingFac || !(t.facPending < f)) return false;
	const float byTime = time < A.first_factory_at ? 0.0f : 1 + extra + std::floor((time - A.first_factory_at) * k / A.factory_every);
	const float byMex = 1 + extra + std::floor(static_cast<float>(c[Kind::Mex]) * k / 2);   // DESIGN: the Lua's
	const float want = std::min(std::min(A.max_factories, byTime), byMex);
	const float cf = static_cast<float>(c.fac) - t.upgrades - (t.navUpgraded ? 1.0f : 0.0f);
	if (!(cf < want || (c[Kind::FacAir] < 1 && cf + 1 >= A.air_factory_as))) return false;   // AI-020 R4: the first air factory is not held back by the pacing
	const bool air = cf + 1 == A.air_factory_as || (cf + 1 >= A.air_factory_as && c[Kind::FacAir] < 1)   // AI-020 R4: an air factory in every style
		|| (cf + 1 > A.air_factory_as && static_cast<float>(c[Kind::FacAir]) < static_cast<float>(c[Kind::FacLand]) / 2);   // DESIGN: the Lua's
	const auto At1 = [&](Kind kind) {   // the army's tier, else the best below it that this builder has
		for (float tier = std::max(1.0f, tops.Of(kind)); tier >= 1; tier = tier - 1)
			if (const int id = o.FacAt(kind, tier); id != NONE) return id;
		return NONE;
	};
	Kind kk = Kind::FacAir;
	if (!(air && At1(Kind::FacAir) != NONE) && At1(Kind::FacLand) != NONE) kk = Kind::FacLand;
	const int def = At1(kk);
	if (def != NONE && kk == Kind::FacLand && c[Kind::FacLand] > 0) {
		const bool offshore = t.hasWater && t.waterLine && c[Kind::FacNav] > 0 && static_cast<float>(c.fac) >= A.naval_after;
		if (TaskOutpost(t, unit, def, offshore ? At1(Kind::FacNav) : NONE)) return true;
	}
	const Point2 a = Toward(t.sx, t.sz, config.mapX / 2, config.mapZ / 2, 22 * MU);   // DESIGN: the Lua's
	Vec b;
	if (def == NONE || !Spot(t, def, a.x, a.z, 900, b)) return false;   // DESIGN: the Lua's
	t.facPending = f + F(10);   // DESIGN: the Lua's
	Build(t, unit, def, b, KindName(kk));
	return true;
}

// 2a: late in a match a strategic launcher and the matching missile defence
bool Brain::TaskStrike(Team& t, int unit, const Options& o, const Counts& c, float time) {
	if (!(time >= A.strike_at) || !(world.Income(t.team, true) >= A.strike_income)) return false;
	const std::map<std::string, int> seen = Seen(t);
	const auto strategic = seen.find("strategic");
	Vec b;
	if (o.Any(Kind::Abm) && c[Kind::Abm] < 1 && Ordered(t, Kind::Abm) < 1 && (c[Kind::Strike] >= 1 || (strategic != seen.end() && strategic->second > 0))
			&& Spot(t, o.First(Kind::Abm), t.sx, t.sz, 700, b)) {   // DESIGN: the Lua's
		Build(t, unit, o.First(Kind::Abm), b, "abm");
		return true;
	}
	if (o.Any(Kind::Strike) && static_cast<float>(c[Kind::Strike] + Ordered(t, Kind::Strike)) < A.strike_max && Spot(t, o.First(Kind::Strike), t.gx, t.gz, 900, b)) {   // DESIGN: the Lua's
		Build(t, unit, o.First(Kind::Strike), b, "strike");
		return true;
	}
	return false;
}

void Brain::Help(Team& t, int unit, int target, const char* what) {
	Give(t, unit, CMD_REPAIR, {static_cast<float>(target)}, what);
	SetJob(t, unit, what, NONE);
	Emit(Make("job_start", t.team).N("unit", unit).S("what", what));
	t.jobs[unit].target = target;
}

// 0. expanders
bool Brain::TaskExpand(Team& t, int unit, const Options& o, const Counts& c) {
	int n = 0;
	const std::set<int> held = t.expanders;
	for (const int e : held) {
		if (Alive(e)) ++n;
		else t.expanders.erase(e);
	}
	const bool ahead = c[Kind::Gen] > c[Kind::Mex];
	if (t.expanders.count(unit) == 0 && (n == 0 || ahead) && static_cast<float>(n) < ExpandersWanted(t)) {
		t.expanders.insert(unit);
		Emit(Make("expander", t.team).N("unit", unit).N("n", n + 1));
	}
	return t.expanders.count(unit) != 0 && ahead && MexFor(t, unit, o);
}

bool Brain::TaskFrames(Team& t, int unit, const Options& o, const Counts& c) {
	const Vec p = world.Position(unit);
	const bool isCu = KindOf(unit) == Kind::Cu;
	// 3. a factory frame with few helpers; 5. unfinished frames nearby
	int facFrame = NONE, nearFrame = NONE;
	float nd = 0;
	for (const int s : world.TeamUnits(t.team)) {
		const Def& d = DefOf(s);
		if (d.kind == Kind::None || d.canMove || !world.BeingBuilt(s)) continue;
		if (IsFactory(d.kind) || d.giantFactory || d.kind == Kind::Strike) {
			if (static_cast<float>(Helpers(t, s)) < (d.kind == Kind::Strike ? A.strike_helpers : 2.0f)) facFrame = s;   // DESIGN: the Lua's
			continue;
		}
		const Vec sp = world.Position(s);
		const float dist = (sp.x - p.x) * (sp.x - p.x) + (sp.z - p.z) * (sp.z - p.z);
		if (dist < (60 * MU) * (60 * MU) && Helpers(t, s) == 0 && (nearFrame == NONE || dist < nd)) {   // DESIGN: the Lua's reach
			nearFrame = s;
			nd = dist;
		}
	}
	if (facFrame != NONE) {
		Help(t, unit, facFrame, "help_factory");
		return true;
	}
	// 3b. a factory upgrading, at most two helpers
	if (!isCu) {
		for (const int s : world.UpgradeTasks()) {
			if (!Valid(s) || world.TeamOf(s) != t.team || !IsFactory(KindOf(s)) || Helpers(t, s) >= 2) continue;   // DESIGN: the Lua's
			Give(t, unit, CMD_GUARD, {static_cast<float>(s)}, "help_upgrade");
			SetJob(t, unit, "help_upgrade", s);
			Emit(Make("job_start", t.team).N("unit", unit).S("what", "help_upgrade"));
			return true;
		}
	}
	if (o.Any(Kind::Mex) && c[Kind::Gen] > c[Kind::Mex] && MexFor(t, unit, o)) return true;
	if (nearFrame != NONE) {
		Help(t, unit, nearFrame, "finish");
		return true;
	}
	return false;
}

// 14-050: the commander decision works in map units. Only consult current
// sightings, and leave the opening, existing build queue and upgrades intact.
bool Brain::Withdraw(Team& t, int unit, const Vec& p) {
	const Commander::Values v;
	Commander::Input in;
	in.health = world.HealthShare(unit);
	if (in.health >= v.runHealth) return false;
	in.x = p.x / MU;
	in.z = p.z / MU;
	const int ally = world.AllyOf(t.team);
	for (const int id : world.UnitsIn(p.x, p.z, v.runScan * MU, NONE)) {
		const int team = world.TeamOf(id);
		if (team == NONE || team == world.Gaia() || world.Allied(t.team, team) || !Visible(id, ally)
				|| !Alive(id) || world.BeingBuilt(id) || world.Transporter(id) != NONE) continue;
		const Def& enemy = DefOf(id);
		if (!enemy.canMove) continue;
		if (enemy.canFly) ++in.airNear;
		else ++in.landNear;
		if (enemy.tier >= 4 && !enemy.Generates()) in.giantNear = true;
	}
	if (!in.giantNear && in.airNear <= v.runCount && in.landNear <= v.runCount) return false;
	int shelter = NONE;
	float best = 0;
	for (const int id : world.TeamUnits(t.team)) {
		const Kind k = KindOf(id);
		if ((k != Kind::Pd && k != Kind::AaDef) || !Alive(id) || world.BeingBuilt(id)) continue;
		const Vec q = world.Position(id);
		const float d = (q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z);
		if (shelter != NONE && (d > best || (d == best && id > shelter))) continue;
		shelter = id;
		best = d;
		in.hasRunSpot = true;
		in.runX = q.x / MU;
		in.runZ = q.z / MU;
	}
	const auto decision = Commander::Decide(in, v);
	if (decision.act != Commander::Act::Retreat) return false;
	// Stop beside the structure, never order the commander into its footprint.
	const float clearance = (DefOf(unit).size + DefOf(shelter).size) * 0.5f + MU;
	if (best <= clearance * clearance) return false;
	const Point2 a = Toward(decision.x * MU, decision.z * MU, p.x, p.z, clearance);
	const Vec dest{a.x, world.Height(a.x, a.z), a.z};
	if (!world.CanStop(world.DefOf(unit), dest)) return false;
	Give(t, unit, CMD_MOVE, {dest.x, dest.y, dest.z}, "withdraw");
	SetJob(t, unit, "withdraw", shelter);
	return true;
}

void Brain::Task(Team& t, int unit) {
	if (world.Upgrading(unit) || world.Transporter(unit) != NONE) return;
	const Options o = OptionsOf(unit);
	if (o.Any(Kind::Mstor) || o.Any(Kind::Estor)) t.storeOffered = true;
	const Counts c = Count(t.team);
	const float f = Frame();
	const float time = f / static_cast<float>(config.fps);
	const bool isCu = KindOf(unit) == Kind::Cu;
	if (time < A.open_delay) {
		// AI-001 R1/R2 (AEV-01: first order 6.0 s, first construction 12.3 s): from 6 s the command unit gets its real first
		// build order, the generator at the place GenNear would choose, queued behind a pause (CMD_WAIT, synced; the
		// engine's CMD_TIMEWAIT is a UI-side selection command) that the AI lifts at open_delay (AiMain retask loop), so construction
		// still starts at open_delay (AI-009 v2 unchanged). The pause goes in without an event: the build order is the
		// first order the harness sees (first_order). Once: t.firstOrder (saved).
		Vec b;
		if (isCu && !t.firstOrder && time >= 6.0f && o.Any(Kind::Gen) && Spot(t, o.First(Kind::Gen), t.gx, t.gz, 700, b)) {   // PARITY m AEV-01 (6.0 s); DESIGN: GenNear's reach
			world.Give(unit, CMD_WAIT, {}, 0);
			world.Give(unit, -o.First(Kind::Gen), {b.x, b.y, b.z, 0}, OPT_SHIFT);
			t.firstOrder = true;
			Emit(Make("first_order", t.team));
			Emit(Make("order", t.team).N("unit", unit).N("cmd", -o.First(Kind::Gen)).S("why", "gen"));
			SetJob(t, unit, "gen", NONE);
			Emit(Make("job_start", t.team).N("unit", unit).S("what", "gen").N("x", b.x).N("z", b.z));
			t.retask[unit] = static_cast<float>(config.fps) * A.open_delay;
			return;
		}
		t.retask[unit] = std::min(F(A.open_delay), f + static_cast<float>(config.fps));
		return;
	}
	// 14-050: after the opening an idle commander that strayed too far
	// returns to its start before taking another task. Keep busy queues intact.
	if (isCu) {
		const Commander::Values v;
		const Vec p = world.Position(unit);
		if ((t.firstOrder || time >= v.openSeconds) && Withdraw(t, unit, p)) return;
		const float dx = p.x - t.sx, dz = p.z - t.sz;
		const float r = v.homeRadius * MU;
		if ((t.firstOrder || time >= v.openSeconds) && dx * dx + dz * dz > r * r) {
			// Newly built structures can cover the original spawn square.
			// Try the centre first, then the near side of the home perimeter.
			const int def = world.DefOf(unit);
			const auto home = [&](float x, float z) {
				if (x < 0 || x >= config.mapX || z < 0 || z >= config.mapZ) return false;
				const Vec at{x, world.Height(x, z), z};
				if (!world.CanStop(def, at)) return false;
				Give(t, unit, CMD_MOVE, {x, at.y, z}, "return_home");
				SetJob(t, unit, "return_home", NONE);
				return true;
			};
			if (home(t.sx, t.sz)) return;
			for (float ring = 4 * MU; ring < r; ring *= 2) {
				const Point2 near = Toward(t.sx, t.sz, p.x, p.z, ring);
				const float x = near.x - t.sx, z = near.z - t.sz;
				if (home(near.x, near.z) || home(t.sx - z, t.sz + x)
						|| home(t.sx + z, t.sz - x) || home(t.sx - x, t.sz - z)) return;
			}
			// No valid return spot. Fall through to useful work instead of
			// reissuing a guaranteed failure on every idle callback.
		}
	}
	const bool gen = o.Any(Kind::Gen), mex = o.Any(Kind::Mex);
	const int gens = c[Kind::Gen], mexes = c[Kind::Mex];
	SetPhase(t, c, time);
	const Eco eco = Economy(t);
	// 0a. a stalled economy is rebuilt first
	if (eco.energy && gen && GenNear(t, unit, o, 700)) return;   // DESIGN: the Lua's
	if (eco.mass && mex && gens > mexes + 1 && MexFor(t, unit, o)) return;
	if (eco.mass && gen && gens <= mexes + 1 && GenNear(t, unit, o, 700)) return;   // DESIGN: the Lua's
	if (!isCu && mex && TaskExpand(t, unit, o, c)) return;   // 0
	// 1. energy first, and whenever its store runs low
	const Store e = world.Energy(t.team);
	if (gen && (gens < 1 || (e.size > 0 && e.now < 0.4f * e.size)) && GenNear(t, unit, o, 700)) return;   // DESIGN: the Lua's share
	// 1b. a naval factory on a map with water near the start
	Tiers tops = FacTiers(t.team);
	const int navDef = o.FacAt(Kind::FacNav, 1);
	if (navDef != NONE && t.hasWater && c[Kind::FacNav] < 1 && config.lobby.naval != 0 && !c.buildingFac && t.facPending < f && static_cast<float>(c.fac) >= A.naval_after) {
		Vec b;
		if (Spot(t, navDef, t.water.x, t.water.z, 30 * MU, b)) {   // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
			t.facPending = f + F(10);   // DESIGN: the Lua's
			Build(t, unit, navDef, b, "fac_nav");
			return;
		}
	}
	if (static_cast<float>(c.fac) >= A.store_after_fac && (!c.buildingFac || static_cast<float>(c.fac) > A.store_after_fac)
			&& TaskStore(t, unit, o, c)) return;
	if (!c.buildingFac && t.facPending < f && TaskTech(t, unit, o, c, tops, time)) return;
	if (!eco.mass && !eco.energy && !eco.capped && TaskGiant(t, unit, c)) return;
	if (TaskAirPad(t, unit, o, c)) return;
	if (TaskFactory(t, unit, o, c, tops, time)) return;
	if (TaskDefences(t, unit, o, c)) return;
	if (TaskStrike(t, unit, o, c, time)) return;
	// 2b. more generators than extractors
	if (gen && gens <= mexes + 1 && GenNear(t, unit, o, 700)) return;   // DESIGN: the Lua's
	// 2c. second-tier economy structures
	if (o.Any(Kind::Mfab) && static_cast<float>(c[Kind::Mfab]) < A.mfab_max && e.size > 0 && e.now > 0.5f * e.size) {   // DESIGN: the Lua's share
		Vec b;
		if (Spot(t, o.First(Kind::Mfab), t.gx, t.gz, 700, b)) {   // DESIGN: the Lua's
			Build(t, unit, o.First(Kind::Mfab), b, "mfab");
			return;
		}
	}
	if (TaskFrames(t, unit, o, c)) return;
	// 6. more generators while the energy store is not full
	const bool energyFull = e.size > 0 && e.now >= (1 - A.stall_share) * e.size;
	if (gen && !energyFull && GenNear(t, unit, o, 900)) return;   // DESIGN: the Lua's
	if (!isCu && SalvageJob(t, unit)) return;
	if (Assist(t, unit)) return;
	Emit(Make("no_job", t.team).N("unit", unit));
	t.retask[unit] = f + Retask(A.engineer_retask);
}

} // namespace KT1::Core::AI
