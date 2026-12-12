/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Queue editing, copied queues and refused ground orders (LuaUI/lib/queue_edit.lua, queue_copy.lua, move_reach.lua). No engine include.

#ifndef KT1_CORE_INPUT_QUEUE_H
#define KT1_CORE_INPUT_QUEUE_H

#include "../HudKit/UnitText.h"

#include <cmath>
#include <optional>

namespace KT1::Core::Input {

struct Order {
	int id = 0;
	unsigned tag = 0;
	std::vector<float> params;
};
using Queue = std::vector<Order>;
struct Point { float x = 0, y = 0, z = 0; };

namespace QueueDetail {
constexpr int MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, GUARD = 25, REPAIR = 40, RECLAIM = 90, CAPTURE = 130, AMOVE = 39404;   // DESIGN: the engine's order ids, and ours
constexpr size_t PLACE = 3;               // DESIGN: x, y, z
constexpr float SAME = 4.0f;              // DESIGN: elmos, waypoints closer than this are the same
inline bool AtPoint(int id) { return id == MOVE || id == FIGHT || id == PATROL || id == AMOVE; }
enum class Want { None, Enemy, Friend, Any };
inline Want Target(int id) {
	switch (id) {
		case ATTACK: case CAPTURE: return Want::Enemy;
		case GUARD: case REPAIR: return Want::Friend;
		case RECLAIM: return Want::Any;
		default: return Want::None;
	}
}
} // namespace QueueDetail

inline bool Draggable(int id) { return id < 0 || QueueDetail::AtPoint(id) || QueueDetail::Target(id) != QueueDetail::Want::None; }
inline bool SamePlace(const std::vector<float>& params, const Point& p) {
	return std::abs(params[0] - p.x) <= QueueDetail::SAME && std::abs(params[2] - p.z) <= QueueDetail::SAME;   // DESIGN: x, y, z
}

// what a drop lands on; own: own or allied
struct Drop {
	enum class Kind { Unit, Feature, Ground } kind = Kind::Ground;
	int id = 0;
	Point at;
	bool own = false;
};
// the new params of an order that targets a unit or feature, dropped there; nothing: the order stays as it was (UI-151 v2 R5)
inline std::optional<std::vector<float>> Retarget(int cmd, const Drop& hit, int maxUnits) {
	using namespace QueueDetail;
	const auto want = cmd < 0 ? Want::None : Target(cmd);
	if (cmd < 0 || AtPoint(cmd)) {
		if (hit.kind == Drop::Kind::Ground) return std::vector<float>{hit.at.x, hit.at.y, hit.at.z};
		return std::nullopt;
	}
	if (want == Want::None) return std::nullopt;
	if (hit.kind == Drop::Kind::Unit) {
		if (want == Want::Any || (want == Want::Enemy) == !hit.own) return std::vector<float>{static_cast<float>(hit.id)};
		return std::nullopt;
	}
	if (hit.kind == Drop::Kind::Feature && cmd == RECLAIM) return std::vector<float>{static_cast<float>(maxUnits + hit.id)};
	return std::nullopt;
}
// the place (from 0) of the point waypoint at pos in a queue (UI-151 v2 R2 to R4)
inline std::optional<size_t> WaypointIn(const Queue& queue, const Point& pos) {
	for (size_t i = 0; i < queue.size(); ++i)
		if (Draggable(queue[i].id) && queue[i].params.size() >= QueueDetail::PLACE && SamePlace(queue[i].params, pos)) return i;
	return std::nullopt;
}
// UI-151 v2 R6: a drop outside the map is brought back inside
inline Point Inside(const Point& p, float mapX, float mapZ) {
	constexpr float MARGIN = 16.0f;       // DESIGN: elmos
	return {std::min(std::max(p.x, MARGIN), mapX - MARGIN), p.y, std::min(std::max(p.z, MARGIN), mapZ - MARGIN)};
}

// UI-152: a queue copied to every target, or spread over the targets in turn
struct Given {
	int unit = 0;
	struct One { Order order; bool shift = false; };
	std::vector<One> orders;
};
inline std::vector<Given> CopyPlan(const Queue& queue, const std::vector<int>& targets, bool distribute, bool append) {
	std::vector<Given> out;
	if (queue.empty()) return out;
	for (const int t: targets) out.push_back({t, {}});
	for (size_t k = 0; k < queue.size(); ++k)
		for (size_t i = 0; i < out.size(); ++i)
			// dealt one each; units beyond the number of orders start over, so all are spread across the orders
			if (!distribute || k % out.size() == i || (i >= queue.size() && i % queue.size() == k))
				out[i].orders.push_back({queue[k], append || !out[i].orders.empty()});
	std::erase_if(out, [](const Given& g) { return g.orders.empty(); });
	return out;
}

// the refusal reason of a ground order at a point whose ground is at groundY; nothing: the order is given (UIA-027)
inline const char* Refusal(const HudKit::Def* d, float groundY) {
	if (d == nullptr || d->speed == 0.0f || d->canFly) return nullptr;
	const auto mode = d->Param("eco_mode");
	const bool naval = d->minWaterDepth > 0.0f || mode == "surface ship" || mode == "submarine";
	return naval && groundY >= 0.0f ? "ships cannot go on land" : nullptr;
}
// the point moved onto the map, the far edge left out
inline Point OnMap(const Point& p, float mapX, float mapZ) {
	return {std::min(std::max(p.x, 0.0f), mapX - 1.0f), p.y, std::min(std::max(p.z, 0.0f), mapZ - 1.0f)};
}

// PARITY-VALUES: the area ground attack's spread (FAF lua sim/commands/area-attack-ground-order.lua, read for reference).
// count points over a disc of the given radius: the outer ring holds about 2 sqrt(count) of them, the rest fill the inside
// evenly, each turned on from the last by the golden angle. y is left at 0 for the caller's ground height.
inline std::vector<Point> AreaSpread(const Point& centre, float radius, int count) {
	std::vector<Point> out;
	if (count <= 0) return out;
	constexpr double RING = 2.0;                              // PARITY:area-attack-ground-order, outer ring share 2 sqrt(n)
	constexpr double TURN = 2.6180339887498949;               // PARITY:area-attack-ground-order, golden ratio squared
	constexpr double FULL = 6.2831853071795865;               // DESIGN: radians in a turn
	const double n = count;
	const double ring = std::round(RING * std::sqrt(n));
	const double inner = n - (ring + 1.0) / 2.0;
	for (int k = 1; k <= count; ++k) {
		const double r = (k > n - ring || inner <= 0.0) ? 1.0 : std::sqrt(k - 0.5) / std::sqrt(inner);
		const double a = FULL * k / TURN;
		out.push_back({centre.x + static_cast<float>(radius * r * std::cos(a)), 0.0f,
		               centre.z + static_cast<float>(radius * r * std::sin(a))});
	}
	return out;
}

} // namespace KT1::Core::Input

#endif
