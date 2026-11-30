/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13 part 2: hud_orderribbons' two previews drawn by the engine, in the ribbons' buffer and shader
// (Ribbons' ranges above the group slots): the move preview (MovePreview: while an attack-move, patrol, attack or manual fire is
// being placed, the line from the selection to the pointer, on its planned route, ending in an arrowhead) and the formation
// preview (SetPreview and DrawPreview: hud_formation's chevrons and facing arrow while a formation is dragged).

#ifndef KT1_DRAW_ORDERLINES_RIBBON_PREVIEW_DRAW_H
#define KT1_DRAW_ORDERLINES_RIBBON_PREVIEW_DRAW_H

#include <array>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonPreview.h"

struct lua_State;

namespace KT1 {

class DrawView;
class FrameFacts;

namespace OrderLinesRibbons {

class Ribbons;
struct Inputs;

class Previews {
public:
	static constexpr int MeanMax = 64;   // DESIGN: first 64 selected units read for the preview's start
	// MovePreview and its draw, after the ribbons (DrawRibbons): the active command (or the check's forced one), the pointer,
	// the selection and the queue key decide it; the instances are rebuilt only when its key changes
	void MoveFrame(Ribbons& r, const DrawView& view, const FrameFacts& facts, const Inputs& in);
	// SetPreview: the formation preview's layout (rebuilt only when key changes); DrawPreview's draw; ClearPreview
	bool FormationMatches(const char* key) const { return hasFormation && formationKey == key; }
	void SetFormation(const std::string& key, const std::vector<std::array<Core::OrderGeom::LuaNumber, 3>>& rings, float ax, float az,
	                  float bx, float bz, float w, const DrawView& view);
	struct FormationLook { bool ribbonStyle = true, shadows = false; float half = 0, width = 1, opacity = 1, anim = 1, epp = 0; };
	void DrawFormation(Ribbons& r, const FormationLook& look);
	void ClearFormation() { formation.clear(); formationKey.clear(); hasFormation = false; formationEpoch = -1; }
	int MoveCount() const { return static_cast<int>(move.size()); }
	int FormationCount() const { return static_cast<int>(formation.size()); }

private:
	void MoveNone() { move.clear(); hasKey = false; drewRoute = false; }
	const Core::OrderGeom::RibbonLook look{};
	const Core::OrderGeom::PreviewLook pl{};
	// the move preview (movePv, pvRoute, pvRouteKey, pvAt)
	std::vector<Core::OrderGeom::Instance> move;
	std::array<int, 7> key{};
	bool hasKey = false;
	std::vector<Core::OrderGeom::P3> route;
	bool hasRoute = false;
	bool drewRoute = false;
	std::array<int, 4> routeKey{};
	bool hasRouteKey = false;
	int pvAt = 0;
	int moveEpoch = -1;
	int loggedMove = -1;
	bool loggedRoute = false;
	// the formation preview
	std::vector<Core::OrderGeom::Instance> formation;
	std::string formationKey;
	bool hasFormation = false;
	float formationW = 0;
	int formationEpoch = -1;
	int loggedFormation = -1;
};

// Spring.KT1.OrderLines.SetPreview(key, rings, ax, az, bx, bz, w) -> true; DrawPreview{ style, shadows, half, width, opacity,
// anim, epp } -> true when drawn; ClearPreview(). Nothing while the system is off (the widget draws).
int LuaSetPreview(lua_State* L, Ribbons& r, const DrawView* view, bool active);
int LuaDrawPreview(lua_State* L, Ribbons& r, bool active);
int LuaClearPreview(lua_State* L, Ribbons& r);

} // namespace OrderLinesRibbons
} // namespace KT1

#endif
