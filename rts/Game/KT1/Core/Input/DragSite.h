/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// OR17: a dragged queued build order is tested as a placement is. No engine include.
// PARITY:faf-re moho/sim/CWldSession.cpp:6002-6162 (ProcessCommandDrag): a refused site hides the dragged node and the release
// there leaves the order where it was; else the order goes to the site snapped to the building's footprint. The test is the
// placement's (faf-re moho/unit/core/UserUnit.cpp:3240 USERUNIT_CanBeBuiltAt), with the dragged order itself not in the way.

#ifndef KT1_CORE_INPUT_DRAGSITE_H
#define KT1_CORE_INPUT_DRAGSITE_H

#include "Queue.h"

#include <optional>

namespace KT1::Core::Input {

inline bool IsBuildDrag(int cmd) { return cmd < 0; }

// a build order's params: x, y, z, then the facing
inline int FacingOf(const Order& c) {
	return c.params.size() > QueueDetail::PLACE ? static_cast<int>(c.params[QueueDetail::PLACE]) : 0;
}

// what the placement test made of a ground point: the snapped site, and whether the building may go there
struct DragSite {
	Point at;
	bool valid = false;
};

// whether the node is hidden, after a move to `ground`; off the map it stays as it was
template <typename Check> bool NodeHidden(bool was, const std::optional<Point>& ground, Check check) {
	return ground ? !check(*ground).valid : was;
}
// where the order goes at the release; nothing: it stays
template <typename Check> std::optional<Point> BuildDrop(const std::optional<Point>& ground, Check check) {
	if (!ground) return std::nullopt;
	const DragSite site = check(*ground);
	return site.valid ? std::optional<Point>(site.at) : std::nullopt;
}

// each(order) for the queued build orders of these queues that the new site must be clear of: all but the dragged order (that
// building at that place, in whichever queue has it), so it may lie over its own old site
template <typename Queues, typename Each> void OtherBuildSites(const Queues& queues, int dragged, const Point& pos, Each each) {
	for (const auto& queue: queues)
		for (const Order& c: queue) {
			if (!IsBuildDrag(c.id) || c.params.size() < QueueDetail::PLACE) continue;
			if (c.id == dragged && SamePlace(c.params, pos)) continue;
			each(c);
		}
}

} // namespace KT1::Core::Input

#endif
