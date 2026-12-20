/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <vector>

namespace KT1::Core::Orders {
// DS-000060: the original keeps patrol and guard work in child tasks, so a
// unit's queue as the player sees it holds only player commands. Ours keeps
// that work as internal queue entries: drop them all, and show the rules'
// waypoint step (39401) as the player's Move. Order needs id and internal.
constexpr int VISIBLE_STEP = 39401, VISIBLE_MOVE = 10;
template<class Order>
std::vector<Order> VisibleQueue(std::vector<Order> all, int most = -1) {
	std::vector<Order> out;
	for (auto& o : all) {
		if (most >= 0 && static_cast<int>(out.size()) >= most) break;
		if (o.id == VISIBLE_STEP) { o.id = VISIBLE_MOVE; o.internal = false; out.push_back(std::move(o)); }
		else if (!o.internal) out.push_back(std::move(o));
	}
	return out;
}
}
