/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: see PlacementRules.h. Ported exactly from gamedata/place_rules.lua (S28), operations in its order.

#include "PlacementRules.h"
#include "PlacementSite.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace KT1::Core::Placement {

namespace {

constexpr double EPS = 1e-3;             // DESIGN: place_rules EPS, touching edges and "inside"; KT1 lint: allow double the Lua computes this in double (place_rules.lua)
constexpr float HALF = 0.5f;             // DESIGN: halves

} // namespace

namespace Detail {

void Axis(double a, double b, double stride, std::vector<double>& out) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
	out.clear();
	if (b - a <= stride + EPS) {
		out.push_back((a + b) / 2);   // KT1 lint: allow number-label halving, as the Lua
		return;
	}
	double p = a + stride / 2;   // KT1 lint: allow double,number-label the Lua computes this in double, halving as place_rules.lua
	while (p < b - stride / 2 - EPS) {   // KT1 lint: allow number-label halving, as the Lua
		out.push_back(p);
		p = p + stride;
	}
	out.push_back(b - stride / 2);   // the last square ends at the far edge; KT1 lint: allow number-label halving, as the Lua
}

bool LayerOk(const Layers& layers, float h, float minSurfaceDepth, bool hasSub, float minSubDepth) {
	return (layers.land && h >= 0) || (layers.seaFloor && h < 0) || (layers.water && h < 0 && -h >= minSurfaceDepth)
		|| (layers.sub && hasSub && h < 0 && -h >= minSubDepth);
}

Rect Around(double x, double z, Half half) {   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
	return {static_cast<float>(x - half.x), static_cast<float>(z - half.z), static_cast<float>(x + half.x), static_cast<float>(z + half.z)};
}

} // namespace Detail

Half PlaceHalf(int xsize, int zsize, bool hasPlace, float placeX, float placeZ, int facing) {
	if (!hasPlace) return FootprintHalf(xsize, zsize, facing);
	const Half h{placeX * HALF, placeZ * HALF};
	return (facing == 1 || facing == 3) ? Half{h.z, h.x} : h;   // KT1 lint: allow number-label the east and west facings
}

bool SiteClash(const Rect& newBlock, const Rect& newPlace, const Rect& oldBlock, const Rect& oldPlace) {
	// PARITY: the original's skirts are exclusive and sit flush (UEB1101 mass extractor ring of UEB1105 storages, skirt 2 each):
	// skirt against skirt, touching edges allowed; blocking against either still clashes (a footprint never exceeds its skirt)
	return Overlap(newPlace, oldPlace) || Overlap(newBlock, oldPlace) || Overlap(newPlace, oldBlock);
}

bool SameBuildSite(int def, const Rect& site, int otherDef, const Rect& other) {
	constexpr float SAME = 1;   // DESIGN: game_placement's site tolerance in elmos
	return def == otherDef && std::fabs(site.x1 - other.x1) < SAME && std::fabs(site.z1 - other.z1) < SAME
		&& std::fabs(site.x2 - other.x2) < SAME && std::fabs(site.z2 - other.z2) < SAME;
}

bool QueuedBuildAssist(int team, int def, const Rect& block, const Rect& place, int otherTeam, int otherDef, const Rect& otherBlock,
	const Rect& otherPlace, bool unfinished) {
	return unfinished && team >= 0 && team == otherTeam && def == otherDef && SiteClash(block, place, otherBlock, otherPlace);
}

bool RedirectQueuedBuild(int def, const Rect& block, const Rect& place, int frameDef, const Rect& frameBlock, const Rect& framePlace, int building) {
	return building < 0 && def == frameDef && SiteClash(block, place, frameBlock, framePlace) && !SameBuildSite(def, block, frameDef, frameBlock);
}

float FreeWidth(const Rect& a, const Rect& b, int axis) {
	const float alo = axis == 0 ? a.x1 : a.z1, ahi = axis == 0 ? a.x2 : a.z2;
	const float blo = axis == 0 ? b.x1 : b.z1, bhi = axis == 0 ? b.x2 : b.z2;
	return std::max({0.0f, blo - ahi, alo - bhi});
}

bool Passes(float width, float pathWidth) { return width > EPS && width >= pathWidth - EPS; }

void Samples(const Rect& rect, float stride, std::vector<Point>& out) {
	out.clear();
	std::vector<double> xs, zs;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
	Detail::Axis(rect.x1, rect.x2, stride, xs);
	Detail::Axis(rect.z1, rect.z2, stride, zs);
	for (const double x: xs)   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		for (const double z: zs) out.push_back({static_cast<float>(x), static_cast<float>(z)});   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
}

void SortBlockers(const Rect& site, int team, const std::vector<SiteUnit>& units, Blockers& b) {
	b = Blockers{};
	std::vector<int> sorted(units.size());
	for (size_t i = 0; i < units.size(); ++i) sorted[i] = static_cast<int>(i);
	std::stable_sort(sorted.begin(), sorted.end(), [&](int x, int y) { return units[x].id < units[y].id; });
	for (const int i: sorted) {
		const SiteUnit& u = units[i];
		if (u.carried || u.building || !Overlap(site, Around(u.x + u.offX, u.z + u.offZ, u.half))) continue;
		if (!u.airborne) ++b.ground;
		std::vector<int>* l = nullptr;
		if (u.team != team) l = u.airborne ? nullptr : &b.others;
		else if (u.idle) l = (u.moving && !u.airborne) ? &b.clearing : (!u.moving ? &b.move : nullptr);
		else if (!u.airborne) l = u.moving ? &b.moving : &b.busy;
		if (l != nullptr) l->push_back(i);
	}
}

Rect Union(const Rect& a, const Rect& b) {
	return {std::min(a.x1, b.x1), std::min(a.z1, b.z1), std::max(a.x2, b.x2), std::max(a.z2, b.z2)};
}

void StepAsideUnits(const Rect& pad, int team, const std::vector<SiteUnit>& units, std::vector<int>& move) {
	Blockers b;
	SortBlockers(pad, team, units, b);
	move.clear();
	for (const int i: b.move)
		if (!units[i].airborne) move.push_back(i);
}

Start Decide(const std::vector<SiteUnit>& units, const Blockers& b, const std::vector<Planned>& plan) {
	if (b.ground == 0) return Start::START;
	if (!b.others.empty() || !b.clearing.empty()) return Start::WAIT;
	int unplanned = 0;
	for (const int i: b.move) {
		const SiteUnit& u = units[i];
		if (u.airborne) continue;
		const bool planned = std::any_of(plan.begin(), plan.end(), [&](const Planned& p) { return p.id == u.id; });
		if (planned) return Start::WAIT;
		++unplanned;
	}
	if (!b.busy.empty() || unplanned > 0) return Start::ENGINE;
	return Start::PASS;
}

void Spots(const Rect& site, const SiteUnit& u, float cell, int rings, float gap, std::vector<Spot>& l) {
	l.clear();
	for (int k = 1; k <= rings; ++k) {
		const double ex = static_cast<double>(u.half.x) + gap + (k - 1) * static_cast<double>(cell);   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		const double ez = static_cast<double>(u.half.z) + gap + (k - 1) * static_cast<double>(cell);   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		const double x1 = site.x1 - ex, z1 = site.z1 - ez, x2 = site.x2 + ex, z2 = site.z2 + ez;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		const int nx = std::max(1, static_cast<int>(std::ceil((x2 - x1) / cell)));
		const int nz = std::max(1, static_cast<int>(std::ceil((z2 - z1) / cell)));
		const double sx = (x2 - x1) / nx, sz = (z2 - z1) / nz;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		for (int i = 0; i < nx; ++i) l.push_back({x1 + i * sx, z1, 0, k, 0});   // north edge, west to east
		for (int i = 0; i < nz; ++i) l.push_back({x2, z1 + i * sz, 0, k, 0});   // east edge, north to south
		for (int i = 0; i < nx; ++i) l.push_back({x2 - i * sx, z2, 0, k, 0});   // south edge, east to west
		for (int i = 0; i < nz; ++i) l.push_back({x1, z2 - i * sz, 0, k, 0});   // west edge, south to north
	}
	for (size_t i = 0; i < l.size(); ++i) {
		const double dx = l[i].x - u.x, dz = l[i].z - u.z;   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
		l[i].dist = dx * dx + dz * dz;
		l[i].order = static_cast<int>(i) + 1;
	}
	std::sort(l.begin(), l.end(), [](const Spot& a, const Spot& b) {
		if (a.dist != b.dist) return a.dist < b.dist;
		if (a.ring != b.ring) return a.ring < b.ring;
		return a.order < b.order;
	});
}

bool Under(const Rect& site, const Prop& f) {
	if (f.hx > 0 || f.hz > 0) return Overlap(site, Around(f.x, f.z, Half{f.hx, f.hz}));
	return f.x >= site.x1 - EPS && f.x <= site.x2 + EPS && f.z >= site.z1 - EPS && f.z <= site.z2 + EPS;
}

void PropsToClear(const Rect& site, const std::vector<Prop>& props, std::vector<int>& out, int onlyFeature) {
	out.clear();
	for (const Prop& f: props)
		if ((onlyFeature < 0 || f.id == onlyFeature) && Under(site, f)) out.push_back(f.id);
	std::sort(out.begin(), out.end());
}

void NearestFirst(std::vector<int>& ids, const std::vector<Prop>& props, float x, float z) {
	const auto distance = [&](int id) {
		for (const Prop& f: props)
			if (f.id == id) return (f.x - x) * (f.x - x) + (f.z - z) * (f.z - z);
		return std::numeric_limits<float>::infinity();
	};
	std::vector<std::pair<float, int>> order;
	for (const int id: ids) order.emplace_back(distance(id), id);
	std::sort(order.begin(), order.end());
	for (size_t i = 0; i < ids.size(); ++i) ids[i] = order[i].second;
}

const char* ReasonText(Reason r) {
	switch (r) {
		case Reason::NOT_LISTED: return "not in the builder's build list";
		case Reason::OUTSIDE_MAP: return "outside map";
		case Reason::WRONG_TERRAIN: return "wrong terrain";
		case Reason::TOO_STEEP: return "too steep";
		case Reason::OVERLAPS: return "overlaps structure";
		case Reason::ON_DEPOSIT: return "on a deposit";
		case Reason::NO_DEPOSIT: return "no deposit";
		case Reason::NONE: break;
	}
	return "";
}

bool SiteClearing(const QueueHead& q, const Prop& f, int maxUnits, bool ordered, int reclaimID, const Rect* nextRect) {
	if (!(q.hasFront && q.hasNext && q.frontId == reclaimID && q.frontParams == 1 && q.frontParam0 == float(f.id + maxUnits)))
		return false;
	if (ordered) return false;
	if (!(q.nextId < 0)) return false;
	return nextRect != nullptr && Under(*nextRect, f);
}

PropOrder PropReclaim(bool fixed, float metal, float energy, bool siteClearing, bool paysEnergy) {
	if (fixed) return siteClearing ? PropOrder::ALLOW : PropOrder::FIXED;
	if (metal <= 0 && energy > 0 && !paysEnergy) return PropOrder::ENERGY_ONLY;
	return PropOrder::ALLOW;
}

bool PropStepDestroys(bool fixed, float metal, float energy, float part) {
	return part < 0 && fixed && metal <= 0 && energy <= 0;
}

} // namespace KT1::Core::Placement
