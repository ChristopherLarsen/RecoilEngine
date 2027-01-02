/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: factories: what the army has seen, and the next product.

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/AI/AiBrain.h"
#include "Game/KT1/Core/AI/AiTech.h"
#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/HudBuild/Menu.h"

namespace KT1::Core::AI {

namespace {
constexpr const char* GANTRY_TURN = "gantry";   // the Gantries' turn, kept beside the roles' (Team::roleSeq); no role has this name
constexpr float GANTRY_DEAR = 4;         // DESIGN: a giant at more than this many times the price of the Gantry's cheapest fighting one is left to players
constexpr int TIERS = 4;                 // DESIGN: the Lua's tiers
constexpr float GOLDEN = 0.6180339887f;  // DESIGN: the Lua's golden-ratio step
size_t Turn(float seq, size_t n) { return static_cast<size_t>(DetMath::Mod(seq, static_cast<float>(n))); }
// A mobile producer's hull can be in a different domain from its products.
// All production decisions, including quotas, need the same domain.
Kind PlantOf(const Config& config, const Def& d) {
	if (!d.mobileFactory) return d.kind;
	for (const int id : d.options) {
		const Kind kind = config.DefAt(id).kind;
		if (kind == Kind::Air) return Kind::FacAir;
		if (kind == Kind::Naval) return Kind::FacNav;
	}
	return Kind::FacLand;
}
} // namespace

// 14-075: evaluate the economy gates again after a cancellation. The live
// queue and upgrade tasks already carry the pending state through saves.
void Brain::MexUpgrades(Team& t) {
	const Store energy = world.Energy(t.team);
	if (energy.size > 0 && energy.now < 0.1f * energy.size) return;   // DESIGN: low power
	Tech::Economy e;
	std::vector<Tech::Mex> mexes;
	for (const int u : world.TeamUnits(t.team)) {
		const Def& d = DefOf(u);
		if (d.kind != Kind::Mex && d.kind != Kind::Gen) continue;
		if (world.BeingBuilt(u)) continue;
		if (d.kind == Kind::Gen) {
			if (d.tier >= 2) e.power2 = true;
			continue;
		}
		const Vec p = world.Position(u);
		Order front;
		const bool queued = world.FirstCommand(u, front);
		if (world.Upgrading(u) && world.Paused(u)) world.Give(u, CMD_WAIT, {}, 0);   // it came from another army in the middle of it
		const bool pending = world.Upgrading(u) || (queued && front.id == CMD_UPGRADE);
		mexes.push_back({u, static_cast<int>(d.tier), p.x, p.z, pending, !queued && d.upgradeTo != NONE});
	}
	if (mexes.empty()) return;
	Efficiency(t);
	e.time = Seconds();
	e.massIncome = world.Income(t.team, true);
	e.energyIncome = world.Income(t.team, false);
	e.massEff = t.effMass;
	e.energyEff = t.effEnergy;
	e.massStored = world.Mass(t.team).now;
	const int pick = Tech::PickMexUpgrade(e, mexes, t.sx, t.sz);
	if (pick != NONE) Give(t, pick, CMD_UPGRADE, {}, "mex_upgrade");
}

bool Brain::Upgrade(Team& t, int factory, const Counts& c) {
	const Def& d = DefOf(factory);
	const float time = Seconds();
	const bool nav = d.kind == Kind::FacNav;
	if (d.upgradeTo == NONE || world.Barred(d.upgradeTo, t.team) || c.upgrading || !c.CanAdvance(config.DefAt(d.upgradeTo).tier) || !UpgradeDue(t, nav, time, c[Kind::Mex], c[Kind::Naval])) return false;
	const Store m = world.Mass(t.team);
	if (m.size > 0 && m.now < 0.3f * m.size) return false;   // DESIGN: not while short of mass
	world.Give(factory, CMD_UPGRADE, {}, 0);
	if (nav) t.navUpgraded = true;
	else t.upgrades = t.upgrades + 1;
	const Def& to = config.DefAt(d.upgradeTo);
	Event e = Make("upgrade", t.team);
	e.N("unit", factory).S("to", to.name);
	if (to.classed) e.S("aix_class", to.cls).N("aix_tier", to.clsTier);
	Emit(e);
	return true;
}

// AI-015 R4: enemy air near the base, in sight
bool Brain::SeeAir(Team& t) {
	const int ally = world.AllyOf(t.team);
	for (const int v : world.UnitsIn(t.sx, t.sz, A.aa_reach * MU, NONE)) {
		if (world.Allied(world.TeamOf(v), t.team) || !DefOf(v).canFly || !world.InLos(v, ally)) continue;
		t.airSeen = Frame();
		return true;
	}
	return false;
}

bool Brain::AirThreat(const Team& t) { return t.airSeen != NEVER && Frame() - t.airSeen <= F(A.aa_hold); }

int Brain::PickAir(const std::vector<int>& list, float seq, const std::vector<int>* offered) {
	std::vector<int> fighters;
	for (const int id : offered != nullptr ? *offered : list)
		if (config.DefAt(id).cls == "fighter") fighters.push_back(id);
	if (!fighters.empty() && DetMath::Mod(seq, A.air_other_every) != 0) return fighters[Turn(seq, fighters.size())];
	return list[Turn(seq, list.size())];
}

// Q124: a template's naval mixes, highest tier first
int Brain::TplPick(const Template& tpl, int factory, float n) {
	const std::vector<int> offers = Offers(factory);
	for (int tier = TIERS; tier >= 1; --tier) {
		struct Cand { int id; float w; };
		std::vector<Cand> cands;
		float total = 0;
		for (const auto* lists : {&tpl.raid, &tpl.escort}) {
			const auto list = lists->find(tier);
			if (list == lists->end()) continue;
			for (const Weighted& e : list->second) {
				const auto by = config.byCode.find(e.code);
				if (by == config.byCode.end() || std::find(offers.begin(), offers.end(), by->second) == offers.end()) continue;
				const Def& d = config.DefAt(by->second);
				if (!d.canMove || d.cls == "scout" || d.cls == "engineer" || d.cls == "anti_air") continue;
				cands.push_back({by->second, e.weight});
				total = total + e.weight;
			}
		}
		if (cands.empty() || !(total > 0)) continue;
		const float x = DetMath::Mod(n * GOLDEN, 1) * total;
		float acc = 0;
		for (const Cand& c : cands) {
			acc = acc + c.w;
			if (x < acc) return c.id;
		}
		return cands.back().id;
	}
	return NONE;
}

// the least work to build among the land and artillery units, the lowest def id on a tie
int Brain::Quickest(const Options& o) {
	int best = NONE;
	for (const Kind k : {Kind::Land, Kind::Arty}) {
		for (const int id : o[k]) {
			const float w = config.DefAt(id).buildTime;
			if (best == NONE || w < config.DefAt(best).buildTime || (w == config.DefAt(best).buildTime && id < best)) best = id;
		}
	}
	return best;
}

// ---------------------------------------------------------------------------- what the army has seen

bool Brain::Visible(int unit, int ally) {
	const Sight s = world.Seen(unit, ally);
	return s == Sight::NoTable ? world.InLos(unit, ally) : s == Sight::Seen;
}

AllySeen& Brain::Scan(Team& t, float f) {
	const int ally = world.AllyOf(t.team);
	AllySeen& s = state.seen[ally];
	if (s.frame == f) return s;   // an allied AI scanned this frame: shared
	s.frame = f;
	for (const int u : world.AllUnits()) {
		const int team = world.TeamOf(u);
		if (team == NONE || team == world.Gaia() || world.Allied(team, t.team) || !Visible(u, ally)) continue;
		const Def& d = DefOf(u);
		const char* kind = ThreatKind(d);
		if (kind == nullptr) continue;
		const Vec p = world.Position(u);
		const auto e = s.units.find(u);
		const bool recent = e != s.units.end() && e->second.kind == kind && f - e->second.frame <= F(A.seen_hold);
		const float first = recent ? e->second.first : f;
		s.units[u] = {kind, f, first, p.x, p.z, d.metalCost};
	}
	for (auto it = s.units.begin(); it != s.units.end();) {
		if (f - it->second.frame > F(A.seen_hold) || !Alive(it->first)) it = s.units.erase(it);
		else ++it;
	}
	return s;
}

// the sightings first made at least react_delay ago, by kind
std::map<std::string, int> Brain::Seen(const Team& t) {
	std::map<std::string, int> out;
	const auto s = state.seen.find(world.AllyOf(t.team));
	if (s == state.seen.end()) return out;
	const float f = Frame();
	for (const auto& [u, e] : s->second.units)
		if (f - e.frame <= F(A.seen_hold) && f - e.first >= F(A.react_delay)) ++out[e.kind];
	return out;
}

std::map<std::string, int> Brain::OwnRoles(int team) {
	std::map<std::string, int> have;
	for (const int u : world.TeamUnits(team)) {
		const std::string& r = DefOf(u).role;
		if (!r.empty()) ++have[r];
	}
	return have;
}

const Mix& Brain::BaseMix(Team& t) {
	if (config.baseMix) return *config.baseMix;
	const Template* tp = Tpl(t);
	if (tp == nullptr) return config.base;
	const auto army = tp->army.find(t.mapKind);
	if (army == tp->army.end()) return config.base;
	if (t.hasTplBase) return t.tplBase;
	Mix by;
	float tot = 0;
	for (int tier = 1; tier <= TIERS; ++tier) {
		const auto list = army->second.find(tier);
		if (list == army->second.end()) continue;
		for (const Weighted& e : list->second) {
			const auto id = config.byCode.find(e.code);
			if (id == config.byCode.end()) continue;
			const std::string& r = config.DefAt(id->second).role;
			if (r.empty() || !config.ArmyRole(r)) continue;
			by[r] = by[r] + e.weight;
			tot = tot + e.weight;
		}
	}
	if (tot <= 0) return config.base;
	Mix mix;
	for (const auto& [r, v] : config.base) mix[r] = v * 0.25f;           // DESIGN: a quarter the shared mix
	for (const auto& [r, v] : by) mix[r] = mix[r] + 0.75f * v / tot;     // DESIGN: three quarters the template
	t.hasTplBase = true;
	t.tplBase = mix;
	return t.tplBase;
}

// tier3-ai 1: the role furthest below its want, its highest tier, the units in turn
int Brain::PickByRole(Team& t, int factory) {
	std::map<std::string, std::vector<int>> byRole;
	std::map<std::string, float> top;
	for (const int id : Offers(factory)) {
		const Def& d = config.DefAt(id);
		if (d.role.empty() || !config.ArmyRole(d.role) || !d.canMove || d.testOnly) continue;
		const auto has = top.find(d.role);
		if (has == top.end() || d.tier > has->second) {
			byRole[d.role].clear();
			top[d.role] = d.tier;
		}
		if (d.tier == top[d.role]) byRole[d.role].push_back(id);
	}
	const std::map<std::string, int> seen = Seen(t);
	if (A.land_aa_unseen == 0 && PlantOf(config, DefOf(factory)) == Kind::FacLand && seen.count("air") == 0 && !AirThreat(t)) byRole.erase("anti_air");
	if (byRole.empty()) return NONE;
	std::vector<std::string> offered;
	for (const auto& [r, list] : byRole) offered.push_back(r);
	const RolePick pick = PickRole(offered, OwnRoles(t.team), seen, A.counter_weight, BaseMix(t), config.counter);
	std::vector<int>& list = byRole[pick.role];
	std::sort(list.begin(), list.end());
	const int seq = ++t.roleSeq[pick.role];
	const int id = list[static_cast<size_t>(seq - 1) % list.size()];
	std::string text;
	for (const char* k : {"air", "armour", "artillery", "naval", "submarine", "defence", "strategic"}) {
		const auto n = seen.find(k);
		if (n != seen.end()) text += (text.empty() ? "" : ",") + std::string(k) + ":" + std::to_string(n->second);
	}
	Emit(Make("role_pick", t.team).N("unit", factory).S("role", pick.role).S("def", config.DefAt(id).name)
		.S("seen", text.empty() ? "none" : text).S("want", Format("%.2f", static_cast<double>(pick.want))));   // KT1 lint: allow double printf's argument
	return id;
}

// ---------------------------------------------------------------------------- production jobs

Brain::Threat Brain::ThreatNear(const Team& t) {
	Threat out;
	const auto s = state.seen.find(world.AllyOf(t.team));
	if (s == state.seen.end()) return out;
	const float f = Frame(), r = A.threat_reach;
	for (const auto& [u, e] : s->second.units) {
		if (f - e.frame > F(A.seen_hold) || f - e.first < F(A.react_delay)) continue;
		const bool near = std::fabs(e.x - t.sx) <= r && std::fabs(e.z - t.sz) <= r;
		const float v = e.cost / A.threat_unit;
		if (e.kind == "air") {
			++out.airCount;
			if (near) out.air = out.air + v;
		}
		if (!near) continue;
		if (e.kind == "armour" || e.kind == "artillery") {
			out.land = out.land + v;
			out.surface = out.surface + v;
		}
		if (e.kind == "naval" || e.kind == "submarine") out.surface = out.surface + v;
		if (e.kind == "naval" || e.kind == "submarine") out.naval = out.naval + v;
		if (e.kind == "defence") out.surface = out.surface + v;
	}
	return out;
}

// R11: income over spending, averaged; a well-filled store counts as 2
void Brain::Efficiency(Team& t) {
	const float now = Frame();
	if (t.effFrame == now) return;
	const float dt = (now - (t.effFrame != NEVER ? t.effFrame : now)) / static_cast<float>(config.fps);
	const float a = t.hasEff && A.eff_window > 0 ? 1 - world.Exp(-dt / A.eff_window) : 1.0f;
	t.effFrame = now;
	const float mass = world.Mass(t.team).Efficiency(A.eff_stocked), energy = world.Energy(t.team).Efficiency(A.eff_stocked);
	t.effMass = t.hasEff ? t.effMass + a * (mass - t.effMass) : mass;
	t.effEnergy = t.hasEff ? t.effEnergy + a * (energy - t.effEnergy) : energy;
	t.hasEff = true;
}

// known: the factory offers units of the job domains (no pick then: no job is eligible)
int Brain::PickByJob(Team& t, int factory, bool& known) {
	std::vector<Offer> offered;
	for (const int id : Offers(factory)) {
		const Def& d = config.DefAt(id);
		if (!d.classed || !(d.domain == "land" || d.domain == "air" || d.domain == "naval") || !d.canMove || d.testOnly) continue;
		if (d.cls == "scout" || d.cls == "engineer" || d.cls == "transport" || d.cls == "commander" || d.cls == "factory") continue;
		offered.push_back({id, d.cls, static_cast<int>(d.clsTier), d.domain, d.ident});
	}
	known = !offered.empty();
	if (!known) return NONE;
	JobContext c;
	const Counts counts = Count(t.team);
	float ownAa = 0, landTier = 1;
	const Kind plant = PlantOf(config, DefOf(factory));
	const char* domain = plant == Kind::FacNav ? "naval" : plant == Kind::FacAir ? "air" : "land";
	for (const int u : world.TeamUnits(t.team)) {
		const Def& d = DefOf(u);
		if (world.BeingBuilt(u)) continue;
		if (d.classed) {
			// Support and anti-air are shared class names. A support ship
			// cannot fill a land factory's quota, or the other way around.
			if (d.domain == domain) {
				++c.haveTier[{d.cls, static_cast<int>(d.clsTier)}];
				++c.have[d.cls];
			}
			if (d.cls == "anti_air" && t.inWave.count(u) == 0) ownAa = ownAa + d.metalCost / A.threat_unit;
			if (d.cls == "support" && d.domain == "naval" &&
					std::find(t.navPool.begin(), t.navPool.end(), u) != t.navPool.end()) ++c.unassignedSupport;
		}
		if (!IsFactory(d.kind)) continue;
		if (d.tier >= 2) c.secondFac = true;   // DESIGN: the Lua's
		if (d.kind == Kind::FacLand) {
			landTier = std::max(landTier, d.tier);
			if (d.tier >= 3) {   // DESIGN: the Lua's
				c.thirdLand = true;
				++c.thirdLandCount;
			}
		}
		const int b = world.Building(u);
		if (b == NONE) continue;
		const Def& made = DefOf(b);
		if (made.cls == "fighter") ++c.fighterFactories;
		if (made.cls == "assault" && made.domain == "land" && u != factory) ++c.factoriesReacting;
	}
	const Threat th = ThreatNear(t);
	Efficiency(t);
	c.groups = &config.jobs.Groups(t.setting);
	c.effMass = t.effMass;
	c.effEnergy = t.effEnergy;
	c.landTiers = landTier;
	c.landThreat = th.land;
	c.airThreat = th.air;
	c.navalThreat = th.naval;
	c.surfaceThreat = th.surface;
	c.ownAaThreat = ownAa;
	c.enemyAirCount = th.airCount;
	c.landAaUnseen = A.land_aa_unseen != 0;   // AI-015 R2, AI-020 R5
	c.launchers = counts[Kind::Strike];
	c.cost = [this](int id) { return config.DefAt(id).metalCost; };
	const JobPick pick = PickJob(config.jobs, offered, c, [this](int n) { return n <= 1 ? 1 : world.Random(n); });
	Emit(Make("job_pick", t.team).N("unit", factory).S("job", pick.name.empty() ? "none" : pick.name)
		.S("def", pick.id != NONE ? config.DefAt(pick.id).name : "none").N("tied", pick.tied)
		.S("air", Format("%.1f/%.1f/%d", static_cast<double>(th.air), static_cast<double>(ownAa), th.airCount)));   // KT1 lint: allow double printf's argument
	return pick.id;
}

int Brain::EngQueued(const Team& t, int self) {
	int n = 0;
	const float now = Frame();
	for (const auto& [fac, at] : t.engOrder)
		if (fac != self && Valid(fac) && now - at < F(3) && world.Building(fac) == NONE) ++n;   // DESIGN: the Lua's 3 s
	return n;
}

// ---------------------------------------------------------------------------- the next product

int Brain::ProduceLand(Team& t, int factory, const Options& o, const Counts& c) {
	t.landSeq = t.landSeq + 1;
	const float n = t.landSeq;
	const float cap = std::floor(A.engineer_cap * (config.cheats.count(t.team) != 0 ? A.cheat_income : 1.0f));
	const bool even = DetMath::Mod(n, 2) == 0;   // DESIGN: the Lua's
	const bool engineer = o.Any(Kind::Engineer), scout = o.Any(Kind::Scout);
	const auto Room = [&]() {
		const int pending = EngQueued(t, factory);
		const Def& candidate = config.DefAt(o.First(Kind::Engineer));
		// Fill the opening workforce. A theoretical factory several tiers away cannot
		// reserve a spot. Once a higher factory exists, allow its first specialist
		// even if the opening quota filled. Count unfinished engineers and orders.
		if (candidate.tier >= 2 && candidate.tier > c.engineerTier) return cap > 0 && pending == 0;
		return static_cast<float>(c[Kind::Engineer] + pending) < cap;
	};
	const bool capped = t.waterLine && static_cast<float>(c[Kind::Land] + c[Kind::Arty]) >= A.land_cap_water
		&& !(o.Any(Kind::Land) && config.DefAt(o.First(Kind::Land)).tier >= 2 && static_cast<float>(c.land2) < A.water_cap_tier2);   // DESIGN: the Lua's
	const bool firstScout = scout && n == 1 && !t.scouted;
	if (firstScout) return o.First(Kind::Scout);
	if (engineer && config.DefAt(o.First(Kind::Engineer)).tier >= 2
			&& config.DefAt(o.First(Kind::Engineer)).tier > c.engineerTier && Room()) return o.First(Kind::Engineer);
	if (capped && scout && t.scoutDue && t.scoutAlive == NONE) {   // the cap is on the army, not on its eyes
		t.scoutDue = false;
		return o.First(Kind::Scout);
	}
	if (capped) return engineer && Room() && even ? o.First(Kind::Engineer) : NONE;
	if (engineer && Room() && (n <= 4 || even)) return o.First(Kind::Engineer);   // DESIGN: the Lua's first four
	if (!t.firstCombat && (o.Any(Kind::Land) || o.Any(Kind::Arty))) {
		t.firstCombat = true;
		return Quickest(o);
	}
	if (scout && t.scoutDue && t.scoutAlive == NONE) {
		t.scoutDue = false;
		return o.First(Kind::Scout);
	}
	bool known = false;
	int pick = PickByJob(t, factory, known);
	if (pick != NONE || known) return pick;
	pick = PickByRole(t, factory);
	if (pick != NONE) return pick;
	if (o.Any(Kind::Land)) return o[Kind::Land][Turn(n, o[Kind::Land].size())];
	return o.Any(Kind::Arty) ? o.First(Kind::Arty) : NONE;
}

int Brain::ProduceAir(Team& t, int factory, const Options& o, const Counts& c) {
	float want = 0;
	if (t.waterLine || t.detour) want = Seconds() >= A.trans_late_at ? A.trans_late : A.trans_early;
	if (o.Any(Kind::Trans) && TransportDue(config.jobs, want, c[Kind::Trans], config.DefAt(o.First(Kind::Trans)).transportTier) && t.airSeq >= 1)
		return o.First(Kind::Trans);
	if (!o.Any(Kind::Air)) return NONE;
	if (t.airSeq < A.air_fighter_open) {
		t.airSeq = t.airSeq + 1;
		return PickAir(o[Kind::Air], t.airSeq, o.fighter.empty() ? nullptr : &o.fighter);
	}
	t.airSeq = t.airSeq + 1;
	bool known = false;
	int pick = PickByJob(t, factory, known);
	if (pick != NONE || known) return pick;
	pick = PickByRole(t, factory);
	return pick != NONE ? pick : PickAir(o[Kind::Air], t.airSeq, nullptr);
}

int Brain::ProduceNaval(Team& t, int factory, const Options& o) {
	if (!o.Any(Kind::Naval)) return NONE;
	t.navSeq = t.navSeq + 1;
	int first = NONE;
	const Template* tp = Tpl(t);
	if (tp != nullptr && tp->hasNaval) first = TplPick(*tp, factory, t.navSeq);
	bool known = false;
	int pick = PickByJob(t, factory, known);
	if (pick != NONE || known) return pick;
	if (first != NONE) return first;
	pick = PickByRole(t, factory);
	return pick != NONE ? pick : o[Kind::Naval][Turn(t.navSeq, o[Kind::Naval].size())];
}

// A Gantry makes what the engineers made in the field before it: one fighting giant alive or under way for an army, its
// fighting units in turn, the cheapest first; one far dearer than that is passed over. Once the first was ordered or one is alive, a mobile
// generator may come between them: one alive, while the economy is short of what it makes.
int Brain::ProduceGiant(Team& t, int factory, const Eco& eco) {
	bool fighter = false, generator = false;
	for (const int u : world.TeamUnits(t.team)) {
		const Def& d = DefOf(u);
		fighter = fighter || d.gantryMade;   // not every fourth-tier unit: a satellite from an air factory does not hold the Gantry back
		generator = generator || d.Generates();
		if (u != factory && d.giantFactory && world.FactoryCommandCount(u) > 0) return NONE;   // ordered there, its frame not begun
	}
	std::vector<int> list = DefOf(factory).options;
	std::sort(list.begin(), list.end(), [this](int a, int b) {
		const float ca = config.DefAt(a).metalCost, cb = config.DefAt(b).metalCost;
		return ca != cb ? ca < cb : a < b;
	});
	const auto turn = t.roleSeq.find(GANTRY_TURN);
	const int made = turn != t.roleSeq.end() ? turn->second : 0;
	if ((made > 0 || fighter) && !generator) {
		for (const int id : list) {
			const Def& d = config.DefAt(id);
			if (d.Generates() && ((eco.mass && d.makeMass > 0) || (eco.energy && d.makeEnergy > 0))) return id;
		}
	}
	if (fighter) return NONE;
	DropStale(t);
	for (const auto& [cell, r] : t.reserves)
		if (config.DefAt(r.def).gantryMade) return NONE;
	std::erase_if(list, [this](int id) { return !config.DefAt(id).Fights(); });
	if (list.empty()) return NONE;
	const float most = GANTRY_DEAR * config.DefAt(list.front()).metalCost;
	std::erase_if(list, [this, most](int id) { return config.DefAt(id).metalCost > most; });
	return list[static_cast<size_t>(made) % list.size()];
}

void Brain::Produce(Team& t, int factory) {
	const Options o = OptionsOf(factory);
	const Counts c = Count(t.team);
	if (Upgrade(t, factory, c)) return;
	const Eco eco = Economy(t);
	if (eco.capped) {
		if (t.capHeld) return;
		t.capHeld = true;
		Emit(Make("hold", t.team).N("unit", factory).S("why", "capped"));
		return;
	}
	t.capHeld = false;
	const bool stalled = eco.mass || eco.energy;
	if (c.upgrading) {
		const Store m = world.Mass(t.team);
		if (m.size > 0 && m.now < A.upgrade_hold * m.size) {
			if (stalled) Emit(Make("hold", t.team).N("unit", factory).S("why", "stalled"));
			return;
		}
	}
	const Def& producer = DefOf(factory);
	const Kind k = PlantOf(config, producer);
	int pick = NONE;
	if (producer.giantFactory) pick = ProduceGiant(t, factory, eco);
	else if (k == Kind::FacLand) pick = ProduceLand(t, factory, o, c);
	else if (k == Kind::FacAir) pick = ProduceAir(t, factory, o, c);
	else if (k == Kind::FacNav) pick = ProduceNaval(t, factory, o);
	if (pick == NONE) return;
	const Def& d = config.DefAt(pick);
	if (stalled && d.kind != Kind::Engineer && !(producer.giantFactory && d.Generates())) {
		Emit(Make("hold", t.team).N("unit", factory).S("why", "stalled").S("what", d.name));
		return;
	}
	if (producer.giantFactory && d.Fights()) ++t.roleSeq[GANTRY_TURN];
	if (producer.mobileFactory) {
		// As for QueueProducts in HudUnitReads, BuilderCAI needs a site and Shift.
		const Vec p = world.Position(factory);
		world.Give(factory, -pick, {HudBuild::ProductSiteX(p.x, config.mapX), p.y, p.z}, OPT_SHIFT);
	} else {
		world.Give(factory, -pick, {}, 0);
	}
	if (d.kind == Kind::Engineer) t.engOrder[factory] = Frame();
	Event e = Make("job_start", t.team);
	e.N("unit", factory).S("what", d.name).B("factory", true);
	if (d.classed) e.S("aix_class", d.cls).N("aix_tier", d.clsTier);
	Emit(e);
}

} // namespace KT1::Core::AI
