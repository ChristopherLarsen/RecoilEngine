/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: what the rules share: the values in use, build lists, sites, ways, orders.

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "Game/KT1/Core/AI/AiBrain.h"

namespace KT1::Core::AI {

std::string Format(const char* format, ...) {
	va_list args;
	va_start(args, format);
	va_list again;
	va_copy(again, args);
	const int n = std::vsnprintf(nullptr, 0, format, args);
	va_end(args);
	std::string out(static_cast<size_t>(std::max(n, 0)), ' ');
	if (n > 0) std::vsnprintf(out.data(), out.size() + 1, format, again);
	va_end(again);
	return out;
}

// ---------------------------------------------------------------------------- values

void Brain::UseConfig() {
	A = config.values;
	state.usingTeam = NONE;
}

void Brain::AfterLoad() {
	MatchGone();
	const int team = state.usingTeam;
	UseConfig();
	if (const Team* t = Find(team)) Use(*t);
}

Team* Brain::Find(int team) {
	const auto it = state.teams.find(team);
	return it != state.teams.end() ? &it->second : nullptr;
}

std::string SideKey(std::string side) {
	for (char& c : side) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return side;
}

const Template* Config::TemplateOf(const std::string& side) const {
	const auto it = templates.find(SideKey(side));
	return it != templates.end() ? &it->second : nullptr;
}

const Template* Brain::Tpl(const Team& t) const { return config.TemplateOf(t.side); }

// the army's level over the shared values; a template (data=design) sets a few between them
void Brain::Use(const Team& t) {
	if (state.usingTeam == t.team) return;
	state.usingTeam = t.team;
	A = TeamValues(t);
}

Values Brain::TeamValues(const Team& t) const {
	Values values = config.values;
	if (const Template* tp = Tpl(t)) {
		const auto e = tp->economy.find(t.mapKind);
		if (e != tp->economy.end()) {
			if (e->second.engineers) values.engineer_cap = *e->second.engineers;
			if (e->second.hasFactories) values.max_factories = e->second.land + e->second.air + e->second.naval;
		}
		if (tp->raidSize) values.naval_wave = *tp->raidSize;
	}
	const auto level = config.levels.find(t.setting);
	if (level != config.levels.end()) {
		for (const auto& [name, v] : level->second)
			if (float* field = values.Find(name)) *field = v;
	}
	return values;
}

float Brain::Retask(float seconds) const { return std::floor(seconds * static_cast<float>(config.fps) + 0.5f); }   // DESIGN: the Lua's

Event Brain::Make(const char* kind, int team) { return Event{kind, team, world.Frame(), {}}; }

// ---------------------------------------------------------------------------- build lists

int Options::FacAt(Kind k, float tier) const {
	const auto by = facBy.find(k);
	if (by == facBy.end()) return NONE;
	const auto it = by->second.find(static_cast<int>(tier));
	return it != by->second.end() ? it->second : NONE;
}

std::vector<int> Brain::Offers(int unit) {
	std::vector<int> out = DefOf(unit).options;
	const int team = world.TeamOf(unit);
	std::erase_if(out, [&](int id) { return world.Barred(id, team) || !world.MayMake(unit, id, team); });
	return out;
}

// by kind the highest tier on offer (extractors stay tier 1)
Options Brain::OptionsOf(int unit) {
	Options t;
	std::array<float, KINDS> top{};
	std::array<bool, KINDS> has{};
	float fighterTop = 0;
	bool anyFighter = false;
	// Commander definitions include future engineering suites. Rank only legal orders.
	const Def& builder = DefOf(unit);
	for (const int id : Offers(unit)) {
		if (builder.kind == Kind::Cu && !world.SuiteAllows(unit, id)) continue;
		const Def& d = config.DefAt(id);
		const Kind k = d.kind;
		if (k == Kind::Air && d.cls == "fighter") {
			if (!anyFighter || d.tier > fighterTop) {
				t.fighter.clear();
				fighterTop = d.tier;
				anyFighter = true;
			}
			if (d.tier == fighterTop) t.fighter.push_back(id);
		}
		if (IsFactory(k)) t.facBy[k].emplace(static_cast<int>(d.tier), id);
		if (k == Kind::None || k == Kind::Other || (k == Kind::Mex && d.tier > 1)) continue;
		if (!has[At(k)] || d.tier > top[At(k)]) {
			t.of[At(k)].clear();
			top[At(k)] = d.tier;
			has[At(k)] = true;
		}
		if (d.tier == top[At(k)]) t.of[At(k)].push_back(id);
	}
	return t;
}

Counts Brain::Count(int team) {
	Counts c;
	for (const int u : world.TeamUnits(team)) {
		const Def& d = DefOf(u);
		const Kind k = d.kind;
		if (k == Kind::None) continue;
		++c.n[At(k)];
		if (k == Kind::Engineer) {
			c.engineerTier = std::max(c.engineerTier, d.tier);
			if (d.tier >= 2) ++c.eng2;   // Lua reports a count, independent of the highest tier in production.
		}
		if (d.tier >= 4 && d.canMove && !d.Generates()) ++c.tech.giants;  // including a frame in progress
		const bool underConstruction = world.BeingBuilt(u);
		if (!underConstruction) {
			if (k == Kind::Mex) {
				if (d.upgradeTo != NONE) c.extractorCanUpgrade = true;
				if (d.tier >= 2) ++c.tech.eco2;
			}
			if (IsFactory(k)) {
				if (d.tier >= 3) ++c.tech.fac3;
				else if (d.tier >= 2) ++c.tech.fac2;
			}
			if (IsCombat(k) || k == Kind::Naval) {
				if (d.tier == 3) ++c.tech.units3;
				else if (d.tier == 2) ++c.tech.units2;
			}
		}
		if ((k == Kind::Land || k == Kind::Arty) && d.tier >= 2) ++c.land2;   // DESIGN: the Lua's
		if (!IsFactory(k)) continue;
		++c.fac;
		if (underConstruction) c.buildingFac = true;
		if (world.Upgrading(u)) c.upgrading = true;
	}
	return c;
}

// ---------------------------------------------------------------------------- sites

bool Brain::FreePoint(float x, float z) {
	for (const int u : world.UnitsIn(x, z, 24, NONE))   // DESIGN: the Lua's 24 elmos
		if (KindOf(u) == Kind::Mex) return false;
	return true;
}

// a build order a builder holds on its front is a claim on the cell (the original's per-brain build reserves; BLD-005 v3)
void Brain::Reserve(Team& t, int unit, int def, const Vec& p) {
	t.reserves[{static_cast<int>(p.x), static_cast<int>(p.z)}] = {unit, def, p.x, p.z};
}

void Brain::DropStale(Team& t) {
	for (auto it = t.reserves.begin(); it != t.reserves.end();) {
		const struct Reserve& r = it->second;
		Order front;
		if (!Alive(r.unit) || world.TeamOf(r.unit) != t.team || !world.FirstCommand(r.unit, front) || front.id != -r.def) {
			it = t.reserves.erase(it);
			continue;
		}
		++it;
	}
}

int Brain::Ordered(Team& t, Kind kind) {
	DropStale(t);
	int n = 0;
	for (const auto& [cell, r] : t.reserves) n += config.DefAt(r.def).kind == kind && world.Building(r.unit) == NONE ? 1 : 0;
	return n;
}

bool BaseAreas::Contains(float x, float z) const {
	return std::any_of(sites.begin(), sites.end(), [=](const Point2& p) {
		const float dx = p.x - x, dz = p.z - z;
		return dx * dx + dz * dz <= EXPAND * EXPAND;
	});
}
void BaseAreas::Add(float x, float z) {
	if (!Contains(x, z)) sites.push_back({x, z});
}
bool BaseAreas::Allows(int limit, float x, float z) const {
	return limit == UNLIMITED || static_cast<int>(sites.size()) < limit || Contains(x, z);
}

BaseAreas Brain::Bases(Team& t, bool naval) {
	BaseAreas out;
	const auto add = [&](Kind k, float x, float z) {
		if (IsFactory(k) && naval == (k == Kind::FacNav)) out.Add(x, z);
	};
	if (!naval) out.Add(t.sx, t.sz);   // the start is free, even if no expansions are allowed
	for (const int u : world.TeamUnits(t.team)) {
		const Kind k = KindOf(u);
		if (!IsFactory(k) || !Alive(u)) continue;
		const Vec p = world.Position(u);
		add(k, p.x, p.z);
	}
	for (const auto& [cell, r] : t.reserves) add(config.DefAt(r.def).kind, r.x, r.z);
	return out;
}

// whether a structure at (p) would strictly overlap a live reservation
bool Brain::Reserved(Team& t, int def, const Vec& p) {
	const float half = config.DefAt(def).size * 0.5f;
	const Placement::Rect want = Placement::Around(p.x, p.z, {half, half});
	for (const auto& e : t.reserves) {
		const float h = config.DefAt(e.second.def).size * 0.5f;
		if (Placement::Overlap(want, Placement::Around(e.second.x, e.second.z, {h, h}))) return true;
	}
	return false;
}

// a spot near (ax, az) on the placement grid, clear of other structures; the search goes on at the ring of the last one
bool Brain::Spot(Team& t, int def, float ax, float az, float maxR, Vec& out) {
	const Def& d = config.DefAt(def);
	const float gap = d.place ? 0.0f : A.structure_gap * MU;
	float step = d.size + gap;
	const float cyl = step;
	if (d.place) step = step / 2;   // DESIGN: the Lua's
	const SpotKey key{def, static_cast<int>(std::floor(ax)), static_cast<int>(std::floor(az))};
	const NoSpotKey fkey{def, std::get<1>(key), std::get<2>(key), maxR};   // DESIGN: the Lua's
	const auto no = state.noSpotUntil.find(fkey);
	if (no != state.noSpotUntil.end() && no->second > Frame()) return false;
	DropStale(t);
	const bool naval = d.kind == Kind::FacNav;
	int limit = IsFactory(d.kind) ? (naval ? config.lobby.naval : config.lobby.land) : UNLIMITED;
	BaseAreas bases;
	if (limit != UNLIMITED) {
		bases = Bases(t, naval);
		if (!naval) ++limit;  // home plus the allowed expansions
	}
	// Placement caches are shared. A team's limit cannot rule a site out for another team.
	const bool capped = limit != UNLIMITED && static_cast<int>(bases.sites.size()) >= limit;
	const auto ring = state.firstRing.find(key);
	const int from = capped ? 0 : std::max(0, (ring != state.firstRing.end() ? ring->second : 0) - 1);
	const int to = static_cast<int>(std::floor(maxR / step));
	const auto Try = [&](int i, int j) {
		const float x = ax + static_cast<float>(i) * step, z = az + static_cast<float>(j) * step;
		if (!(x > 64 && z > 64 && x < config.mapX - 64 && z < config.mapZ - 64)) return false;   // DESIGN: the Lua's map border
		if (Placement::OnCell(config.points, x, z, config.pointCell) >= 0) return false;
		const Vec b = world.BuildPos(def, {x, world.Height(x, z), z});
		if (!bases.Allows(limit, b.x, b.z)) return false;
		if (!world.TestBuild(def, b) || world.PlacementRefuses(def, b, t.team)) return false;
		for (const int o : world.UnitsIn(b.x, b.z, cyl - 1, NONE))
			if (!DefOf(o).canMove) return false;
		if (Reserved(t, def, b)) return false;
		out = b;
		return true;
	};
	for (int r = from; r <= to; ++r) {
		for (int i = -r; i <= r; ++i) {
			for (int side = r == 0 ? 1 : 0; side < 2; ++side) {   // DESIGN: the Lua's
				const int j = side == 0 ? -r : r;
				if (!Try(i, j) && !Try(j, i)) continue;
				if (!capped) state.firstRing[key] = r;
				return true;
			}
		}
	}
	if (!capped) state.noSpotUntil[fkey] = Frame() + F(10);   // DESIGN: the Lua's 10 s
	return false;
}

Point2 Brain::Toward(float ax, float az, float bx, float bz, float d) {
	const float dx = bx - ax, dz = bz - az;
	const float l = std::sqrt(dx * dx + dz * dz);
	if (l < 1) return {ax, az};
	return {ax + dx / l * d, az + dz / l * d};
}

// ---------------------------------------------------------------------------- ways

Brain::Way Brain::FindRoute(const std::string& move, float x0, float z0, float x1, float z1) {
	Way way;
	if (move.empty() || A.path_queries == 0) {
		way.noApi = true;
		return way;
	}
	const float f = Frame();
	Paths& q = state.paths;
	if (q.frame != f) {
		q.frame = f;
		q.used = 0;
	}
	const float c = A.path_cell;
	const auto Cell = [c](float v) { return static_cast<int>(std::floor(v / c)); };
	const Paths::Key key{move, Cell(x0), Cell(z0), Cell(x1), Cell(z1)};
	const auto held = q.cache.find(key);
	const bool known = held != q.cache.end();
	if (known && f - held->second->frame <= A.path_ttl * static_cast<float>(config.fps)) {
		q.hits = q.hits + 1;
		way.r = held->second;
		return way;
	}
	if (q.used >= A.path_budget) {
		q.pending = q.pending + 1;
		if (known) way.r = held->second;   // a stale way is better than none
		way.pending = true;                // the Lua says "pending" beside the stale way too
		return way;
	}
	q.used = q.used + 1;
	q.queries = q.queries + 1;
	auto r = std::make_shared<Route>();
	r->frame = f;
	std::vector<Vec> wp;
	const Vec from{x0, world.Height(x0, z0), z0}, to{x1, world.Height(x1, z1), z1};
	if (world.RequestPath(move, from, to, A.path_goal_radius, wp) && !wp.empty()) {
		float px = wp[0].x, pz = wp[0].z;
		r->pts.push_back({px, pz});
		for (size_t i = 1; i < wp.size(); ++i) {
			const float dx = wp[i].x - px, dz = wp[i].z - pz;
			r->len = r->len + std::sqrt(dx * dx + dz * dz);
			px = wp[i].x;
			pz = wp[i].z;
			r->pts.push_back({px, pz});
		}
		const float dx = px - x1, dz = pz - z1;
		const float gap = std::sqrt(dx * dx + dz * dz);
		r->ok = gap <= A.path_reach_slack;
		r->len = r->len + gap;
	}
	if (!known) {
		if (q.size >= A.path_cache_max) {
			q.cache.clear();
			q.size = 0;
		}
		q.size = q.size + 1;
	}
	q.cache[key] = r;
	way.r = r;
	return way;
}

// the point a share of the way along
Point2 Brain::AlongRoute(const Route& r, float share) {
	const float want = r.len * share;
	float run = 0;
	for (size_t i = 1; i < r.pts.size(); ++i) {
		const Point2 a = r.pts[i - 1], b = r.pts[i];
		const float dx = b.x - a.x, dz = b.z - a.z;
		const float l = std::sqrt(dx * dx + dz * dz);
		if (run + l >= want && l > 0) {
			const float t = (want - run) / l;
			return {a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t};
		}
		run = run + l;
	}
	return r.pts.back();
}

// ---------------------------------------------------------------------------- orders

void Brain::Give(Team& t, int unit, int cmd, const std::vector<float>& params, const char* why) {
	world.Give(unit, cmd, params, 0);
	if (!t.firstOrder && KindOf(unit) == Kind::Cu) {
		t.firstOrder = true;
		Emit(Make("first_order", t.team));
	}
	if (why != nullptr) Emit(Make("order", t.team).N("unit", unit).N("cmd", cmd).S("why", why));
}

} // namespace KT1::Core::AI
