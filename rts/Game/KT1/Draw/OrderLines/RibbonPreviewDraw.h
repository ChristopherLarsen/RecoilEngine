/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13 part 2: the move preview in the ribbons' buffer and shader: the line from the deepest selected
// unit (or its last queued place) to the pointer, while the queue key is held and the "arrow line" option is on; on its
// planned route when the "pathfinding line" option is on too.

#ifndef KT1_DRAW_ORDERLINES_RIBBON_PREVIEW_DRAW_H
#define KT1_DRAW_ORDERLINES_RIBBON_PREVIEW_DRAW_H

#include <array>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonPreview.h"

namespace KT1 {

class DrawView;
class FrameFacts;

namespace OrderLinesRibbons {

class Ribbons;
struct Inputs;

class Previews {
public:
	// after the ribbons (DrawRibbons): the options, the queue key, the pointer and the selection decide it; the instances are
	// rebuilt only when its key changes
	void MoveFrame(Ribbons& r, const DrawView& view, const FrameFacts& facts, const Inputs& in);
	int MoveCount() const { return static_cast<int>(move.size()); }
	// bug 27 (owner 2026-12-26): each own selected factory's rally (with Shift, every own factory's) as a white ribbon with grey
	// edges from the factory through its rally points, drawn every frame; the factories drawn
	int RallyFrame(Ribbons& r, const DrawView& view, const FrameFacts& facts, const Inputs& in);
	int RallyCount() const { return static_cast<int>(rally.size()); }

private:
	void MoveNone() { move.clear(); hasKey = false; drewRoute = false; }
	const Core::OrderGeom::RibbonLook look{};
	const Core::OrderGeom::PreviewLook pl{};
	std::vector<Core::OrderGeom::Instance> move;
	std::array<int, 7> key{};
	bool hasKey = false;
	std::vector<Core::OrderGeom::P3> route;
	bool hasRoute = false;
	bool drewRoute = false;
	std::array<int, 4> routeKey{};
	int previewDef = -1;
	bool hasRouteKey = false;
	int pvAt = 0;
	int moveEpoch = -1;
	int loggedMove = -1;
	std::vector<Core::OrderGeom::Instance> rally;
	std::vector<int> rallyFacs, rallyTeam;
	int loggedRally = -1;
	bool loggedRoute = false;
};

} // namespace OrderLinesRibbons
} // namespace KT1

#endif
