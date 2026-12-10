/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Queued path and ribbon first-leg geometry (hud_orderribbons and orderline_geom).
#include "Game/KT1/Core/OrderGeom/RibbonBook.h"

#include <cmath>

namespace KT1::Core::OrderGeom {

namespace {

// UI-153 v12 R26: a player-given patrol (three or more points, R25) is drawn as one curved closed loop, each leg bowed outward,
// away from the loop's middle, along its whole length; the drawn line ignores obstacles (it is not the walked route, ORD-004 R16)
constexpr LuaNumber BOW_AT_START = 0.0535;   // PARITY m CG-13: order_lines.cg08.patrol_bow_mid_from_start [0.050, 0.057], its middle (share of the leg)
constexpr LuaNumber BOW_BETWEEN = 0.0415;    // PARITY m CG-13: order_lines.cg08.patrol_bow_mid_between_points [0.040, 0.043], its middle
constexpr LuaNumber BOW_SHAPE = 1.6;         // DESIGN: profile u - 1.6 u^2 (u = t(1-t)): the quarter offset is 0.875 of the middle
                                             // (order_lines.cg08.patrol_bow_quarter_ratio [0.8, 0.95]); the slope at the ends stays finite
constexpr int BOW_STEPS = 16;                // DESIGN: pieces a bowed leg
constexpr LuaNumber BOW_FADE = 0.25;         // DESIGN: the unit's own leg bows fully at the loop's start, straight a quarter of the leg away
constexpr int BOW_LEAST_POINTS = 3;          // R25: the player's patrol holds the start too; a scripted two-point patrol stays straight
constexpr int PATROL_ID = 15;                // CMD.PATROL

LuaNumber BowProfile(LuaNumber t) {
	const LuaNumber u = t * (1 - t);
	constexpr LuaNumber MID = 0.25 - BOW_SHAPE * 0.0625;   // the profile at t = 0.5
	return (u - BOW_SHAPE * u * u) / MID;
}

std::vector<P3> Bowed(const P3& a, const P3& b, LuaNumber cx, LuaNumber cz, LuaNumber share) {
	const LuaNumber dx = b.x - a.x, dz = b.z - a.z;
	const LuaNumber len = std::sqrt(dx * dx + dz * dz);
	constexpr LuaNumber SHORTEST = 1;           // DESIGN: elmos
	if (len < SHORTEST || share <= 0) return {a, b};
	LuaNumber nx = dz / len, nz = -dx / len;
	if (((a.x + b.x) / 2 - cx) * nx + ((a.z + b.z) / 2 - cz) * nz < 0) { nx = -nx; nz = -nz; }   // outward
	const LuaNumber peak = share * len;
	std::vector<P3> out;
	out.reserve(BOW_STEPS + 1);
	for (int k = 0; k <= BOW_STEPS; ++k) {
		const LuaNumber t = static_cast<LuaNumber>(k) / BOW_STEPS;
		const LuaNumber o = peak * BowProfile(t);
		out.push_back({a.x + dx * t + nx * o, a.y + (b.y - a.y) * t, a.z + dz * t + nz * o});
	}
	return out;
}

// the loop: the queue's trailing patrol points and PatrolClosing's leg back to the first of them. Leg i (first <= i < n-1) runs
// from point i-1 (for i == first: from the unit) to point i; the closing leg n-1 from the last point to the first.
void BowPatrolLoop(const std::vector<RLeg>& legs, std::vector<std::vector<P3>>& out) {
	const int n = static_cast<int>(legs.size());
	if (n < 2 || !legs.back().closing) return;
	int first = n - 1;
	while (first > 0 && legs[first - 1].id == PATROL_ID && !legs[first - 1].closing) --first;
	const int last = n - 2;
	if (last - first + 1 < BOW_LEAST_POINTS) return;
	LuaNumber cx = 0, cz = 0;
	for (int i = first; i <= last; ++i) { cx += legs[i].x; cz += legs[i].z; }
	cx /= (last - first + 1);
	cz /= (last - first + 1);
	// R25's start, where the order was given: first in the queue while the unit still stands there (the engine queues it
	// ahead of the clicked points), last once the unit has walked on (the patrol moves a reached point to the back)
	constexpr LuaNumber AT_POINT = 8;           // DESIGN: elmos
	const P3 unit = out[first].empty() ? P3{} : out[first].front();
	const LuaNumber fx = unit.x - legs[first].x, fz = unit.z - legs[first].z;
	const bool standing = first == 0 && !out[first].empty() && std::sqrt(fx * fx + fz * fz) < AT_POINT;
	const int start = standing ? first : last;
	const auto from = [&](int i) { return i == n - 1 ? last : i - 1; };
	const auto to = [&](int i) { return i == n - 1 ? first : i; };
	for (int i = first; i < n; ++i) {
		if (out[i].empty()) continue;
		const P3 a = out[i].front(), b = out[i].back();
		LuaNumber share = (to(i) == start || (i != first && from(i) == start)) ? BOW_AT_START : BOW_BETWEEN;
		if (i == first) {
			if (i > 0) continue;                    // from an earlier order's point: not part of the loop
			// the unit's own leg lies on the loop only while it stands at the start; walking, it is a straight line (R25)
			const LuaNumber lx = b.x - a.x, lz = b.z - a.z;
			const LuaNumber len = std::sqrt(lx * lx + lz * lz);
			const LuaNumber sx = a.x - legs[start].x, sz = a.z - legs[start].z;
			const LuaNumber keep = len > 0 ? 1 - std::sqrt(sx * sx + sz * sz) / (BOW_FADE * len) : 0;
			if (keep <= 0) continue;
			share = BOW_AT_START * keep;
		}
		out[i] = Bowed(a, b, cx, cz, share);
	}
}

} // namespace

std::vector<std::vector<P3>> RibbonBook::MakeLegs(RGroup& g, const REntry& lead, P3 start, const RibbonReader& rd) {
	P3 stop{};
	const bool pathed = HasEstimatedLeg(g, lead);
	const bool sawStop = !g.legs.empty() && (pathLook || pathed) && rd.Stop(lead.unit, stop.x, stop.z);
	const bool hasStop = sawStop && OrdStop(g.legs.front().x, g.legs.front().z, stop.x, stop.z, look, pw);
	const RibbonPath* path = nullptr;
	if (pathed && (pathLook || !hasStop)) {
		path = paths.Get(lead.unit, [&](int unit, RibbonPath& data) { return ReadPath(unit, data, rd); });
	}
	const PreviewLook pathLookValues{};
	constexpr size_t DIRECT_POINTS = 2;  // DESIGN: a straight leg has only its start and end
	std::vector<std::vector<P3>> out;
	out.reserve(g.legs.size());
	g.pathLegs = 0;
	for (size_t i = 0; i < g.legs.size(); ++i) {
		const RLeg& l = g.legs[i];
		const P3 goal{i == 0 && hasStop ? stop.x : l.x, l.y, i == 0 && hasStop ? stop.z : l.z};
		const RibbonPath* planned = i == 0 && path != nullptr && path->HasEstimate() ? path : nullptr;
		const bool gap = planned != nullptr && !hasStop && ShortByGap(*planned, goal, pw);
		const bool triedTerrain = planned != nullptr && !hasStop && !gap;
		const bool blocked = triedTerrain && rd.GoalBlocked(lead.unit, goal);
		const bool unreachable = gap || blocked;
		std::vector<P3> points = QueuedLegPoints(start, goal, pathLook || unreachable ? planned : nullptr,
			unreachable, pathLookValues, pw);
		if (!pathLook && unreachable) {
			const P3 end = points.back();
			points = {start, {end.x, goal.y, end.z}};
		} else if (points.size() > DIRECT_POINTS) {
			points = Smooth(points, pathLookValues);
			if (points.size() > DIRECT_POINTS) ++g.pathLegs;
		}
		if (i == 0 && lead.unit == watchedUnit) {
			legTrace = RibbonLegTrace{
				lead.unit, l.id, watchStep, watchDraw, start, {l.x, l.y, l.z}, stop, points.back(), {},
				sawStop, hasStop, gap, triedTerrain, blocked, path == nullptr ? RibbonPath{} : *path,
				planned == nullptr ? 0 : NearestPathNode(*planned, start.x, start.z, pw)
			};
		}
		start = points.back();
		out.push_back(std::move(points));
	}
	BowPatrolLoop(g.legs, out);                // UI-153 v12 R26
	// UI-153 v11 R21: the ribbon look rounds its corners too (every joint between line legs; the path look keeps its own rule)
	for (size_t i = 1; i < g.legs.size(); ++i) {
		const RLeg& a = g.legs[i - 1];
		const RLeg& b = g.legs[i];
		if (!a.build && !b.build && (a.id != b.id || !pathLook)) RoundQueuedJoint(out[i - 1], out[i]);
	}
	return out;
}

} // namespace KT1::Core::OrderGeom
