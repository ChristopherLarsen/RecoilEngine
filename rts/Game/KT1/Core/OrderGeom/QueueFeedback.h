/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: queue feedback (D12, the port of game-build hud_queuefeedback.lua's bookkeeping and look). Engine-free.
// An order without Shift replaces the queue: the route the unit had (as of the last drawn frame) is kept as a grey ghost that
// fades and sinks out over replaceS seconds. An order with Shift is appended: a ring grows at its point over appendS seconds
// (the "+n" label stays with the widget: text). Routes sharing their points (8-elmo cells) within 0.05 s are kept once; so are
// appends within 16 elmos. Times are the widget's drawn sim time in seconds. Arithmetic in the Lua's float, in its order.

#ifndef KT1_CORE_ORDERGEOM_QUEUE_FEEDBACK_H
#define KT1_CORE_ORDERGEOM_QUEUE_FEEDBACK_H

#include <array>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

using DetMath::LuaNumber;

struct QueueLook {
	LuaNumber replaceS = 0.6f;                        // DESIGN: the replaced route's fade-out
	LuaNumber appendS = 0.8f;                         // DESIGN: the appended order's ring and number
	int maxUnits = 48;                                // PLACEHOLDER: selected units watched
	int maxPoints = 16;                               // PLACEHOLDER: orders read per route
	std::array<float, 3> ghost = {0.7f, 0.7f, 0.7f};    // PLACEHOLDER
	std::array<float, 3> append = {0.95f, 0.9f, 0.6f};  // PLACEHOLDER (sand)
	LuaNumber sameS = 0.05f;                          // DESIGN: the widget's "same event" window
	LuaNumber sameD = 16.0f;                          // DESIGN: appends this close are one
	LuaNumber cell = 8.0f;                            // DESIGN: a route's key cell, elmos
};

struct QPoint { LuaNumber x = 0, y = 0, z = 0; };
using Route = std::vector<QPoint>;                  // the unit's position, then its orders' points

// hud_queuefeedback Key: the cells of the route's order points (the unit's own position left out)
inline std::vector<std::pair<int, int>> RouteKey(const Route& pts, const QueueLook& look) {
	std::vector<std::pair<int, int>> k;
	for (size_t i = 1; i < pts.size(); ++i)
		k.emplace_back(static_cast<int>(std::floor(pts[i].x / look.cell)), static_cast<int>(std::floor(pts[i].z / look.cell)));
	return k;
}

// the ghost's look at an age (DrawWorld): alpha, sink (elmos added to the route's height) and the waypoint ring's radius
struct GhostFrame { LuaNumber alpha = 0, sink = 0, ringR = 0; };
inline GhostFrame GhostAt(LuaNumber age, const QueueLook& look) {
	const LuaNumber f = 1 - age / look.replaceS;
	GhostFrame g;
	g.sink = 4 - 8 * (1 - f);                      // DESIGN: the route sinks into the ground as it fades
	g.alpha = 0.8f * f;                            // DESIGN
	g.ringR = 7 * f + 2;                           // DESIGN
	return g;
}

// the appended order's ring at an age: alpha and radius
struct AppendFrame { LuaNumber alpha = 0, r = 0; };
inline AppendFrame AppendAt(LuaNumber age, const QueueLook& look) {
	const LuaNumber f = age / look.appendS;
	AppendFrame a;
	a.alpha = 1 - f;
	a.r = 10 + 22 * f;                             // DESIGN
	return a;
}

struct Ghost { std::vector<std::pair<int, int>> key; LuaNumber t = 0; Route pts; };
struct Append { LuaNumber t = 0, x = 0, y = 0, z = 0; int n = 0; };

// the widget's state: last routes, ghosts, appends
class QueueFeedback {
public:
	QueueLook look;
	std::unordered_map<int, Route> last;            // unit -> its route as of the last drawn frame (selected units only)
	std::vector<Ghost> ghosts;
	std::vector<Append> appends;
	int replaced = 0, appended = 0;                 // counts (the widget's tests)

	// hud_queuefeedback UnitCommand after its own filter (own team, not a state order): false when nothing was added.
	// shift: appended; buildOrder: cmd < 0; point: the order's point (hasPoint false when it has none); queued: the
	// unit's queue length before the order (its "+n" is queued + 1)
	bool Command(int unit, bool shift, bool buildOrder, bool hasPoint, const QPoint& point, int queued, LuaNumber now) {
		const auto it = last.find(unit);
		if (it == last.end()) return false;           // not a watched (selected) unit
		if (shift && buildOrder) return false;        // its place shows as its queued site
		if (shift) return hasPoint && AddAppend(point, queued + 1, now);
		return AddGhost(it->second, now);
	}

	bool AddGhost(const Route& pts, LuaNumber now) {
		if (pts.size() < 2) return false;
		std::vector<std::pair<int, int>> key = RouteKey(pts, look);
		for (const Ghost& g : ghosts) if (g.key == key && now - g.t < look.sameS) return false;
		ghosts.push_back(Ghost{std::move(key), now, pts});
		replaced += 1;
		return true;
	}

	bool AddAppend(const QPoint& p, int n, LuaNumber now) {
		for (const Append& a : appends)
			if (std::fabs(a.x - p.x) < look.sameD && std::fabs(a.z - p.z) < look.sameD && now - a.t < look.sameS) return false;
		appends.push_back(Append{now, p.x, p.y, p.z, n});
		appended += 1;
		return true;
	}

	// DrawWorld's pruning, newest first (the widget's loop order): calls ghost(g, frame) and append(a, frame) for each live
	// one and removes the ones past their time
	template <typename G, typename A> void Visit(LuaNumber now, G ghost, A append) {
		for (int i = static_cast<int>(ghosts.size()) - 1; i >= 0; --i) {
			const LuaNumber age = now - ghosts[i].t;
			if (age > look.replaceS) ghosts.erase(ghosts.begin() + i);
			else ghost(ghosts[i], GhostAt(age, look));
		}
		for (int i = static_cast<int>(appends.size()) - 1; i >= 0; --i) {
			const LuaNumber age = now - appends[i].t;
			if (age > look.appendS) appends.erase(appends.begin() + i);
			else append(appends[i], AppendAt(age, look));
		}
	}
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
