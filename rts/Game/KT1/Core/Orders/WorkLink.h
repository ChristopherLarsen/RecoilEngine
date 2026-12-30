/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: which order a unit's own work belongs to. A Guard, Patrol or attack-move puts internal orders ahead of itself (an assist, the
// drive to a patrol point, an attack on the way). Each keeps the tag of the order it works for, so that taking that order out of the queue
// takes its work too, wherever either stands: behind a pause, or with the patrol point already at the queue's end. 0: no known order.
// A building's order does so too with the reclaim of what stands on its site: that is a plain order, only its link tells it from the player's own.
//
// An order type here has Tag(), Works() (the tag it works for), SetWorks(tag), Internal(), Owns() (its kind has such work), Patrol(), Wait(),
// SameSpot(order) and MoveTo(order). No engine include.

#ifndef KT1_CORE_ORDERS_WORK_LINK_H
#define KT1_CORE_ORDERS_WORK_LINK_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace KT1::Core::Orders {

// the order that work put ahead of `front` is for
template<class Order>
uint32_t WorksFor(const Order& front) {
	if (front.Works() != 0) return front.Works();
	return !front.Internal() && front.Owns() ? front.Tag() : 0;
}

// the tags of the work that goes with the selected orders
template<class Queue, class Selected>
std::vector<uint32_t> LinkedWork(const Queue& q, Selected selected) {
	std::vector<uint32_t> gone, work;
	for (size_t i = 0; i < q.size(); ++i)
		if (!q[i].Internal() && selected(q[i])) gone.push_back(q[i].Tag());
	for (size_t i = 0; i < q.size(); ++i)
		if (q[i].Works() != 0 && std::find(gone.begin(), gone.end(), q[i].Works()) != gone.end()) work.push_back(q[i].Tag());
	return work;
}

// a leading internal order knows whose it is: then the rule by place (OwnedLeadOnRemoval) has no say
template<class Queue>
bool LeadIsLinked(const Queue& q) {
	for (size_t i = 0; i < q.size() && q[i].Internal(); ++i)
		if (q[i].Works() != 0) return true;
	return false;
}

// A patrol point dragged elsewhere comes as a new point just before the old one, which then goes. The old one's work passes to the new
// one, and a drive to the old spot goes to the new spot. A new point is the newest patrol point of the queue and newer than the drive; if it was
// refused, or an older point stands there, nothing passes on and the drive goes with its point. True: the drive under way has changed (the first order, or the one behind a pause)
template<class Queue, class Selected>
bool MovePatrolWork(Queue& q, Selected selected) {
	bool drives = false;
	uint32_t newest = 0;
	for (size_t i = 0; i < q.size(); ++i)
		if (!q[i].Internal() && q[i].Patrol()) newest = std::max(newest, q[i].Tag());
	for (size_t i = 1; i < q.size(); ++i) {
		const auto& to = q[i - 1];
		const auto& from = q[i];
		if (from.Internal() || !from.Patrol() || !selected(from) || to.Internal() || !to.Patrol() || selected(to) || to.Tag() != newest) continue;
		for (size_t k = 0; k < q.size(); ++k) {
			if (!q[k].Internal() || q[k].Works() != from.Tag() || q[k].Tag() > newest) continue;
			q[k].SetWorks(to.Tag());
			if (!q[k].SameSpot(from)) continue;
			q[k].MoveTo(to);
			drives = drives || k == 0 || (k == 1 && q[0].Wait());
		}
	}
	return drives;
}

} // namespace KT1::Core::Orders

#endif
