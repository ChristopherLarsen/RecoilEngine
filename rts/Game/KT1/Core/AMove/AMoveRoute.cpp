/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the route and the strip search (AMoveRoute.h; ord_orders.lua SegD2, RoutePoints, RouteD2, RouteNear,
// AdvanceLeg, SeenCells, StripEnemies). The arithmetic keeps the Lua's order of operations.

#include "AMoveRoute.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace KT1::Core::AMove {

namespace {
	// ex^2 + ez^2
	float Sq(float v) { return v * v; }

	int32_t CellOf(float v, float cell) { return static_cast<int32_t>(std::floor(v / cell)); }

	int64_t CellKey(int32_t a, int32_t b) { return static_cast<int64_t>(a) * 65536 + b; }   // DESIGN: the Lua's key

	float LegDistSq(const Route& route, int32_t i, float px, float pz) {
		const Point& a = route.points[i];
		const Point& b = route.points[i + 1];
		return SegmentDistSq(px, pz, a.x, a.z, b.x, b.z);
	}

	void MakeBoxes(Route& route, float g) {
		route.boxes.clear();
		for (size_t i = 0; i + 1 < route.points.size(); ++i) {
			const Point& a = route.points[i];
			const Point& b = route.points[i + 1];
			route.boxes.push_back({std::min(a.x, b.x) - g, std::max(a.x, b.x) + g, std::min(a.z, b.z) - g, std::max(a.z, b.z) + g});
		}
		route.boxRadius = g;
	}

	// the length of the way from (ax, az) through the points after the current leg's start
	float AheadLength(const Route& route, float ax, float az) {
		float length = 0, px = ax, pz = az;
		for (size_t i = route.leg + 1; i < route.points.size(); ++i) {
			const Point& p = route.points[i];
			length = length + std::sqrt(Sq(p.x - px) + Sq(p.z - pz));
			px = p.x;
			pz = p.z;
		}
		return length;
	}
}

void BuildRoute(Route& route, float x, float z, std::span<const Point> path, float gx, float gz) {
	route.points.clear();
	route.boxes.clear();
	route.leg = 0;
	route.boxRadius = 0;
	route.points.push_back({x, z});
	route.points.insert(route.points.end(), path.begin(), path.end());
	const Point last = route.points.back();
	// always one leg: a goal on the unit's own spot too
	if (route.points.size() < 2 || last.x != gx || last.z != gz) route.points.push_back({gx, gz});   // DESIGN: a leg has two points
}

float SegmentDistSq(float px, float pz, float ax, float az, float bx, float bz) {
	const float dx = bx - ax, dz = bz - az;
	const float l2 = dx * dx + dz * dz;
	const float zero = 0, one = 1;
	const float k = l2 > zero ? std::max(zero, std::min(one, ((px - ax) * dx + (pz - az) * dz) / l2)) : zero;
	const float qx = ax + dx * k - px, qz = az + dz * k - pz;
	return qx * qx + qz * qz;
}

float RouteDistSq(const Route& route, float px, float pz, float ax, float az) {
	const int32_t n = static_cast<int32_t>(route.points.size());
	if (route.leg + 1 >= n) return std::numeric_limits<float>::infinity();
	const Point& next = route.points[route.leg + 1];
	float best = SegmentDistSq(px, pz, ax, az, next.x, next.z);
	for (int32_t i = route.leg + 1; i + 1 < n; ++i) best = std::min(best, LegDistSq(route, i, px, pz));
	return best;
}

bool RouteNear(Route& route, float px, float pz, float ax, float az, float g) {
	const int32_t n = static_cast<int32_t>(route.points.size());
	if (route.leg + 1 >= n) return false;
	const float g2 = g * g;
	const Point& next = route.points[route.leg + 1];
	if (SegmentDistSq(px, pz, ax, az, next.x, next.z) <= g2) return true;
	if (route.boxes.empty() || route.boxRadius != g) MakeBoxes(route, g);
	for (int32_t i = route.leg + 1; i + 1 < n; ++i) {
		const LegBox& box = route.boxes[i];
		if (px >= box.minX && px <= box.maxX && pz >= box.minZ && pz <= box.maxZ && LegDistSq(route, i, px, pz) <= g2) return true;
	}
	return false;
}

void AdvanceLeg(Route& route, float x, float z) {
	int32_t best = route.leg;
	float bestD = std::numeric_limits<float>::infinity();
	for (int32_t i = route.leg; i + 1 < static_cast<int32_t>(route.points.size()); ++i) {
		const float d = LegDistSq(route, i, x, z);
		if (d < bestD) {
			best = i;
			bestD = d;
		}
	}
	route.leg = best;
}

void SeenCache::Init(int32_t allyTeams, int32_t maxUnits, float cellElmo) {
	armies.assign(static_cast<size_t>(std::max<int32_t>(0, allyTeams)), {});
	for (Army& army : armies) {
		army.all.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
		army.cells.reserve(army.all.capacity());
	}
	cell = cellElmo;
	builtAt = Orders::NO_STEP;
}

void SeenCache::Refresh(Orders::Step now, Orders::Step reuse) {
	if (builtAt != Orders::NO_STEP && now < builtAt + reuse && now >= builtAt) return;
	builtAt = now;
	for (Army& army : armies) {
		army.built = false;
		army.all.clear();
		army.cells.clear();
	}
}

bool SeenCache::Built(int32_t ally) const {
	return ally >= 0 && ally < static_cast<int32_t>(armies.size()) && armies[ally].built;
}

void SeenCache::Build(int32_t ally, std::span<const SeenUnit> seen) {
	if (ally < 0 || ally >= static_cast<int32_t>(armies.size())) return;
	Army& army = armies[ally];
	army.built = true;
	army.all.clear();
	army.cells.clear();
	for (const SeenUnit& u : seen) {
		army.all.push_back(u.id);
		army.cells.emplace_back(CellKey(CellOf(u.x, cell), CellOf(u.z, cell)), u.id);
	}
	std::sort(army.cells.begin(), army.cells.end());
}

std::span<const Orders::UnitId> SeenCache::All(int32_t ally) const {
	if (!Built(ally)) return {};
	return {armies[ally].all.data(), armies[ally].all.size()};
}

void SeenCache::Cells(int32_t ally, float x, float z, float r, std::vector<int64_t>& visited,
                      std::vector<Orders::UnitId>& out) const {
	if (!Built(ally)) return;
	const auto& cells = armies[ally].cells;
	for (int32_t a = CellOf(x - r, cell); a <= CellOf(x + r, cell); ++a) {
		for (int32_t b = CellOf(z - r, cell); b <= CellOf(z + r, cell); ++b) {
			const int64_t key = CellKey(a, b);
			const auto seenKey = std::lower_bound(visited.begin(), visited.end(), key);
			if (seenKey != visited.end() && *seenKey == key) continue;
			visited.insert(seenKey, key);
			auto it = std::lower_bound(cells.begin(), cells.end(), std::pair<int64_t, Orders::UnitId>(key, Orders::NO_UNIT));
			for (; it != cells.end() && it->first == key; ++it) out.push_back(it->second);
		}
	}
}

void StripCandidates(const Route& route, float ax, float az, const StripShape& shape, const SeenCache& seen,
                     int32_t ally, std::vector<int64_t>& visited, std::vector<Orders::UnitId>& out) {
	visited.clear();
	out.clear();
	const std::span<const Orders::UnitId> all = seen.All(ally);
	if (all.empty()) return;
	const float count = static_cast<float>(all.size());
	// with few enemies seen each is tested at once: about directPerCircle of them per circle walked
	if (shape.spacing <= 0 || count <= (AheadLength(route, ax, az) / shape.spacing + 2) * static_cast<float>(shape.directPerCircle)) {   // DESIGN: ord_orders.lua adds 2 circles for the ends
		out.assign(all.begin(), all.end());
		return;
	}
	float x0 = ax, z0 = az, due = 0;   // due: distance along the route to the next circle
	for (size_t i = route.leg + 1; i < route.points.size(); ++i) {
		const float x1 = route.points[i].x, z1 = route.points[i].z;
		const float dx = x1 - x0, dz = z1 - z0;
		const float len = std::sqrt(dx * dx + dz * dz);
		float at = due;
		while (at <= len) {
			const float t = len > 0 ? at / len : 0;
			seen.Cells(ally, x0 + dx * t, z0 + dz * t, shape.radius, visited, out);
			at = at + shape.spacing;
		}
		due = at - len;
		x0 = x1;
		z0 = z1;
	}
	seen.Cells(ally, x0, z0, shape.radius, visited, out);   // the goal end
}

} // namespace KT1::Core::AMove
