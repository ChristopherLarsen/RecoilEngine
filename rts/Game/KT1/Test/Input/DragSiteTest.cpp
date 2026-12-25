/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// OR17: the dragged queued build order's site (Core/Input/DragSite.h).

#include "../KT1Test.h"
#include "Game/KT1/Core/Input/DragSite.h"

#include <cmath>
#include <vector>

using namespace KT1::Core::Input;

namespace {
// a stand-in placement test: 16-elmo cells, nothing builds east of x = 500
DragSite Grid(const Point& p) {
	const Point at{std::round(p.x / 16.0f) * 16.0f, p.y, std::round(p.z / 16.0f) * 16.0f};
	return {at, at.x <= 500.0f};
}
}

KT1_CASE("INPUT-DRAGSITE-DROP", "a good site is snapped; a refused one or a release off the map leaves the order") {
	const auto good = BuildDrop(Point{101, 3, 58}, Grid);
	KT1_CHECK(good && good->x == 96.0f && good->y == 3.0f && good->z == 64.0f);
	KT1_CHECK(!BuildDrop(Point{600, 0, 0}, Grid));
	KT1_CHECK(!BuildDrop(std::nullopt, Grid));
}

KT1_CASE("INPUT-DRAGSITE-HIDDEN", "the node is hidden over a refused site, shown over a good one, and kept off the map") {
	KT1_CHECK(NodeHidden(false, Point{600, 0, 0}, Grid));
	KT1_CHECK(!NodeHidden(true, Point{100, 0, 0}, Grid));
	KT1_CHECK(NodeHidden(true, std::nullopt, Grid) && !NodeHidden(false, std::nullopt, Grid));
}

KT1_CASE("INPUT-DRAGSITE-OTHERS", "every queued build is in the way but the dragged one, in all the queues that have it") {
	const Order dragged{-7, 1, {96, 0, 64, 1}}, beside{-7, 2, {128, 0, 64, 1}}, other{-8, 3, {96, 0, 64, 0}},
		move{10, 4, {96, 0, 64}}, factory{-7, 5, {}};
	const std::vector<Queue> queues{{dragged, move, beside}, {factory, dragged, other}};
	std::vector<unsigned> tags;
	OtherBuildSites(queues, dragged.id, {96, 0, 64}, [&](const Order& c) { tags.push_back(c.tag); });
	KT1_CHECK((tags == std::vector<unsigned>{2, 3}));
	KT1_CHECK(IsBuildDrag(dragged.id) && !IsBuildDrag(move.id));
	KT1_CHECK(FacingOf(dragged) == 1 && FacingOf(move) == 0);
}
