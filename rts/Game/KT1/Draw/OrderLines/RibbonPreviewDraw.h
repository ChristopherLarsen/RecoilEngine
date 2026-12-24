/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13 part 2: the move preview in the ribbons' buffer and shader: the line from the deepest selected
// unit (or its last queued place) to the pointer, while the queue key is held and the "arrow line" option is on; on its
// planned route when the "pathfinding line" option is on too. And the formation drag's slot chevrons (UI-149 R6).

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
	// the formation drag's slot chevrons: the layout (rebuilt only when key changes), its draw, and the end of the drag
	bool FormationMatches(const char* key) const { return hasFormation && formationKey == key; }
	void SetFormation(const std::string& key, const std::vector<std::array<Core::OrderGeom::LuaNumber, 3>>& rings, float ax, float az,
	                  float bx, float bz, float w, const DrawView& view);
	struct FormationLook { bool ribbonStyle = true, shadows = false; float half = 0, width = 1, opacity = 1, anim = 1, epp = 0; };
	void DrawFormation(Ribbons& r, const FormationLook& look);
	void ClearFormation();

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
	bool loggedRoute = false;
	std::vector<Core::OrderGeom::Instance> formation;
	std::string formationKey;
	bool hasFormation = false;
	int formationEpoch = -1;
	int loggedFormation = -1;
};

} // namespace OrderLinesRibbons
} // namespace KT1

#endif
