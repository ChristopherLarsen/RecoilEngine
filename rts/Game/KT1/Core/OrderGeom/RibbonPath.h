/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// D13 queued Path look: LuaUI/hud/orderline_geom.lua's Ahead, ShortByGap, LegPoints, RoundJoints and bounded NewPaths.
// Pure geometry and draw-side cache. The reader decides whether a unit drives directly and which estimated path it can see.

#ifndef KT1_CORE_ORDERGEOM_RIBBON_PATH_H
#define KT1_CORE_ORDERGEOM_RIBBON_PATH_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonPreview.h"

namespace KT1::Core::OrderGeom {

struct RibbonPath {
	std::vector<P3> points;
	size_t fineCount = 0;  // low-level nodes before the first coarse level
	uint32_t sampleDraw = 0;  // only populated for the one watched proof unit
	int sampleStep = -1;
	bool present = false;     // an empty estimate is still a Lua table
	bool HasEstimate() const { return present || !points.empty(); }   // existing readers may only fill points
};

struct RibbonLegTrace {
	int unit = -1, command = 0, step = -1;
	uint32_t draw = 0;
	P3 start{}, goal{}, stop{}, routeEnd{}, drawnEnd{};
	bool hasStop = false, usedStop = false, gap = false, triedTerrain = false, blocked = false;
	RibbonPath path;
	size_t nearest = 0;
	int slot = -1;
};

inline size_t NearestPathNode(const RibbonPath& path, LuaNumber x, LuaNumber z, const Pow& pw) {
	LuaNumber best = std::numeric_limits<LuaNumber>::infinity();
	size_t index = 0;     // one-based like GEOM.Nearest, 0 when empty
	for (size_t i = 0; i < path.points.size(); ++i) {
		const P3& p = path.points[i];
		const LuaNumber d = pw.Sq(p.x - x) + pw.Sq(p.z - z);
		if (d < best) { best = d; index = i + 1; }
	}
	return index;
}

inline bool EndsAtGoal(const P3& point, const P3& goal, const Pow& pw) {
	constexpr LuaNumber GOAL_NEAR_SQ = 64;    // DESIGN: the Lua's squared one-map-square arrival test
	return pw.Sq(point.x - goal.x) + pw.Sq(point.z - goal.z) <= GOAL_NEAR_SQ;
}

inline bool ShortByGap(const RibbonPath& path, const P3& goal, const Pow& pw) {
	const size_t n = path.points.size();
	if (n < 2 || path.fineCount < n - 1 || !EndsAtGoal(path.points.back(), goal, pw)) return false;
	constexpr LuaNumber SHORT_GAP = 40;        // DESIGN: a far appended goal after the last fine node
	const P3& p = path.points[n - 2];
	return pw.Sq(p.x - goal.x) + pw.Sq(p.z - goal.z) > pw.Sq(SHORT_GAP);
}

// A short path ends at the last reachable node, omitting any appended copies of its unreachable goal.
inline std::vector<P3> QueuedLegPoints(const P3& start, const P3& goal, const RibbonPath* path, bool shortLeg,
                                      const PreviewLook& look, const Pow& pw) {
	std::vector<P3> points{start};
	if (path == nullptr) { points.push_back(goal); return points; }
	const size_t first = NearestPathNode(*path, start.x, start.z, pw);
	size_t end = path->points.size();
	if (shortLeg) {
		while (end > first && EndsAtGoal(path->points[end - 1], goal, pw)) --end;
		points.insert(points.end(), path->points.begin() + first, path->points.begin() + end);
		return points;
	}
	if (end > first) {
		const P3& last = path->points.back();
		if (pw.Sq(last.x - goal.x) + pw.Sq(last.z - goal.z) <= pw.Sq(look.pathEndR)) {
			if (EndsAtGoal(last, goal, pw)) --end;
			points.insert(points.end(), path->points.begin() + first, path->points.begin() + end);
		}
	}
	points.push_back(goal);
	return points;
}

inline P3 JointPoint(const P3& a, const P3& ta, const P3& b, const P3& tb, LuaNumber t) {
	const LuaNumber t2 = t * t;
	const LuaNumber t3 = t2 * t;
	const LuaNumber h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t;
	const LuaNumber h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
	return {h00 * a.x + h10 * ta.x + h01 * b.x + h11 * tb.x, a.y,
	        h00 * a.z + h10 * ta.z + h01 * b.z + h11 * tb.z};
}

// Round a changed order through the shared waypoint, keeping each half in its original leg.
inline void RoundQueuedJoint(std::vector<P3>& a, std::vector<P3>& b) {
	if (a.size() < 2 || b.size() < 2) return;
	const P3 p = a.back();
	const P3& prev = a[a.size() - 2];
	const P3& next = b[1];
	LuaNumber d1x = p.x - prev.x, d1z = p.z - prev.z, d2x = next.x - p.x, d2z = next.z - p.z;
	const LuaNumber l1 = std::sqrt(d1x * d1x + d1z * d1z);
	const LuaNumber l2 = std::sqrt(d2x * d2x + d2z * d2z);
	constexpr LuaNumber MIN_LENGTH = 0.001f;   // DESIGN: ignore a degenerate segment
	if (l1 <= MIN_LENGTH || l2 <= MIN_LENGTH) return;
	d1x /= l1; d1z /= l1; d2x /= l2; d2z /= l2;
	constexpr LuaNumber STRAIGHT = 0.999f;     // DESIGN: straight continuations need no cut
	if (d1x * d2x + d1z * d2z >= STRAIGHT) return;
	const LuaNumber mx = d1x + d2x, mz = d1z + d2z;
	const LuaNumber ml = std::sqrt(mx * mx + mz * mz);
	if (ml == 0) return;                     // an exact reversal has no bisector; retain the original waypoint
	constexpr LuaNumber JOINT_R = 48, CUT_RATIO = 0.45f, JOINT_MID = 0.8f; // DESIGN: Lua's joint radius, cut cap and mid tangent
	constexpr int HALF = 8;                   // DESIGN: JOINT_SEG / 2
	const LuaNumber r = std::min({JOINT_R, CUT_RATIO * l1, CUT_RATIO * l2});
	const P3 ta{d1x * r, 0, d1z * r}, tb{d2x * r, 0, d2z * r};
	const P3 tm{(mx / ml) * r * JOINT_MID, 0, (mz / ml) * r * JOINT_MID};
	const P3 first{p.x - ta.x, p.y, p.z - ta.z}, last{p.x + tb.x, p.y, p.z + tb.z};
	a.back() = first;
	for (int k = 1; k < HALF; ++k) a.push_back(JointPoint(first, ta, p, tm, static_cast<LuaNumber>(k) / HALF));
	a.push_back(p);
	std::vector<P3> tail{p};
	for (int k = 1; k < HALF; ++k) tail.push_back(JointPoint(p, tm, last, tb, static_cast<LuaNumber>(k) / HALF));
	tail.push_back(last);
	tail.insert(tail.end(), b.begin() + 1, b.end());
	b.swap(tail);
}

class RibbonPathCache {
public:
	void Clear() { cache.clear(); cursor = 0; used = 0; }
	void Forget(int unit) { cache.erase(unit); }
	void ClearSampleStamp(int unit) {
		const auto entry = cache.find(unit);
		if (entry == cache.end()) return;
		entry->second.path.sampleDraw = 0;
		entry->second.path.sampleStep = -1;
	}

	template <typename Read>
	const RibbonPath* Get(int unit, Read read) {
		const auto old = cache.find(unit);
		if (old != cache.end()) return &old->second.path;
		if (used >= BUDGET) return nullptr;
		Cached& entry = cache[unit];
		ReadOnce(unit, entry, read);
		return &entry.path;
	}

	template <typename Read, typename Dirty>
	void Frame(const std::vector<int>& units, Read read, Dirty dirty) {
		const size_t reads = std::min(units.size(), BUDGET - used);
		for (size_t k = 0; k < reads; ++k) {
			cursor %= units.size();
			const int unit = units[cursor++];
			const auto [old, added] = cache.try_emplace(unit);
			Cached& entry = old->second;
			const Signature previous = entry.signature;
			const size_t previousNear = entry.near;
			ReadOnce(unit, entry, read);
			const size_t moved = previousNear > entry.near ? previousNear - entry.near : entry.near - previousNear;
			if (added || !(entry.signature == previous) || moved >= AHEAD_STEP) dirty(unit);
			else entry.near = previousNear;
		}
		used = 0;
	}

private:
	static constexpr size_t BUDGET = 4;          // PLACEHOLDER: PATH_PER_FRAME, total planned-path queries per draw
	static constexpr size_t AHEAD_STEP = 2;      // DESIGN: rebuilt after passing two path nodes
	struct Signature {
		size_t count = 0;  // GEOM.PathSig: node count and rounded end, independent of the fine-level boundary
		LuaNumber x = 0, z = 0;
		bool operator==(const Signature&) const = default;
	};
	struct Cached {
		RibbonPath path;
		Signature signature;
		size_t near = 0;
	};

	template <typename Read>
	void ReadOnce(int unit, Cached& entry, Read read) {
		++used;
		entry.path.points.clear();
		entry.path.fineCount = 0;
		entry.path.present = false;
		entry.path.sampleDraw = 0;
		entry.path.sampleStep = -1;
		entry.near = read(unit, entry.path);
		entry.signature = {};
		if (!entry.path.points.empty()) {
			const P3& p = entry.path.points.back();
			entry.signature = {entry.path.points.size(),
				std::floor(p.x + DetMath::HALF), std::floor(p.z + DetMath::HALF)};
		}
	}

	std::unordered_map<int, Cached> cache;
	size_t cursor = 0, used = 0;
};

} // namespace KT1::Core::OrderGeom

#endif
