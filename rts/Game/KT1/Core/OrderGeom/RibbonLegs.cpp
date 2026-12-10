/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Queued path and ribbon first-leg geometry (hud_orderribbons and orderline_geom).
#include "Game/KT1/Core/OrderGeom/RibbonBook.h"

namespace KT1::Core::OrderGeom {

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
	// UI-153 v11 R21: the ribbon look rounds its corners too (every joint between line legs; the path look keeps its own rule)
	for (size_t i = 1; i < g.legs.size(); ++i) {
		const RLeg& a = g.legs[i - 1];
		const RLeg& b = g.legs[i];
		if (!a.build && !b.build && (a.id != b.id || !pathLook)) RoundQueuedJoint(out[i - 1], out[i]);
	}
	return out;
}

} // namespace KT1::Core::OrderGeom
