/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13 part 2: the move preview drawn by the engine.
//
// Replaces:   hud_orderribbons' MovePreview and SetPreview (the ribbon look). The formation drag's unit ghosts are
//             UI/Input/KT1InputFormation.cpp's.
// Reads:      DrawView (Status, UnitCommands, UnitDefInfo, UnitDefModelRadius, GroundHeight, Visible, Feature), FrameFacts
//             (pointer, selection), the style command, and DrawOrderReads::PlanRoute when the pathfinding option is on.
// Draws:      the instances in the ribbons' buffer range MAX_INST - PREVIEW_MAX - MOVE_PV_MAX with the ribbons' shader.
// Differs:    a flyer has no ground path, so its line stays straight with the pathfinding option on.
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D13)

#include "Game/KT1/Draw/OrderLines/RibbonPreviewDraw.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"

#include <cmath>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/OrderLines/FactoryRally.h"
#include "Game/KT1/Draw/OrderLines/RibbonDraw.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesPort.h"
#include "Game/KT1/Host/DrawOrderReads.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawView.h"
#include "System/SpringMath.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace OrderLinesRibbons {

namespace {

namespace OG = Core::OrderGeom;
using OG::LuaNumber;

LuaNumber EngPow(LuaNumber a, LuaNumber b) { return math::pow(a, b); }   // the Lua's `^` (luai_numpow)
const OG::Pow PW{EngPow};

constexpr int MAX_INST = 16384;       // PLACEHOLDER (MAX_INST): the ribbons' buffer
constexpr int PREVIEW_MAX = 1024;     // PLACEHOLDER (PREVIEW_MAX): the formation preview's range at the top
constexpr int MOVE_PV_MAX = 256;      // DESIGN (MOVE_PV_MAX): the move preview's range, under the formation's
constexpr int MOVE_FIRST = MAX_INST - PREVIEW_MAX - MOVE_PV_MAX;
constexpr int FORMATION_FIRST = MAX_INST - PREVIEW_MAX;
constexpr int ROUTE_EVERY = 6;        // DESIGN (MOVE_PV_EVERY): frames between route requests
constexpr float ROUTE_STEP = 32.0f;   // DESIGN (MOVE_PV_STEP): elmos the ends move before the route is asked again
constexpr float ROUTE_RADIUS = 16.0f; // DESIGN: the route request's goal radius (the widget's RequestPath(..., 16))
constexpr float GLOW_W = 2.6f;        // DESIGN (GEOM.GLOW_W)
constexpr float MARK_LO = 3.5f;       // DESIGN (MARK_PX): a marker's least half size in pixels
constexpr float MARK_HI = 80.0f;      // DESIGN (MARK_PX): and its most
constexpr float ICON_LINES = 1440.0f; // DESIGN: zoom.z is the view's height over 1440 lines

// hud_orderribbons Target: a queued order's place
bool Target(const DrawView& view, const CommandView& c, LuaNumber& x, LuaNumber& z) {
	if (c.nParams >= 3) { x = c.params[0]; z = c.params[2]; return true; }   // DESIGN: the Lua's #p >= 3
	if (c.nParams != 1) return false;
	const int id = static_cast<int>(c.params[0]);
	if (view.Visible(id)) {
		UnitStatus s;
		if (!view.Status(id, s)) return false;
		x = s.pos.x; z = s.pos.z;
		return true;
	}
	FeatureView fv;
	if (!view.Feature(id - view.UnitCapacity(), fv)) return false;
	x = fv.pos.x; z = fv.pos.z;
	return true;
}

int Floor(LuaNumber v) { return static_cast<int>(std::floor(v)); }

} // namespace

void Previews::MoveFrame(Ribbons& r, const DrawView& view, const FrameFacts& facts, const Inputs& in) {
	// The line is part of the command graph, so it needs the queue key and the "arrow line" option (both off: nothing, no path asked)
	const auto& sel = in.previewCommand.FromWidget() ? in.previewSelection : facts.Selected();
	const int cmd = in.previewCommand.Command(in.forced, DrawOrderReads::ActiveCommandId);
	UnitStatus ls;
	UnitDefView ld;
	const int subject = !(in.drawPathPreview && in.queue) ? -1 : OG::PreviewSubject(sel, [&](int id, float& depth) {
		UnitStatus s;
		if (!view.Status(id, s) || s.beingBuilt) return false;
		UnitDefView d;
		if (!view.UnitDefInfo(s.defId, d)) return false;
		depth = d.sizeZ;
		return true;
	});
	LuaNumber tx = 0, tz = 0;
	bool at = false;
	if (subject >= 0 && view.Status(subject, ls) && view.UnitDefInfo(ls.defId, ld)) {
		if (in.forced) { tx = in.forcedX; tz = in.forcedZ; at = true; }
		else {
			const RayHit& h = facts.Pointer().hit;
			if (h.kind == RayHit::Unit) { UnitStatus s; if (view.Status(h.unitId, s)) { tx = s.pos.x; tz = s.pos.z; at = true; } }
			else if (h.kind == RayHit::Feature) { FeatureView f; if (view.Feature(h.featureId, f)) { tx = f.pos.x; tz = f.pos.z; at = true; } }
			else if (h.kind != RayHit::Sky && h.kind != RayHit::None && h.hasGround) { tx = h.ground.x; tz = h.ground.z; at = true; }
		}
	}
	if (!at) { MoveNone(); hasRoute = false; hasRouteKey = false; route.clear(); }
	else {
		LuaNumber fx = ls.pos.x, fz = ls.pos.z;
		if (ls.defId != previewDef) {
			// The same cursor endpoints can switch from ground to air,
			// or to a larger footprint with a different path.
			previewDef = ls.defId;
			hasKey = hasRouteKey = hasRoute = false;
			route.clear();
		}
		std::vector<CommandView> cmds;                                  // from the subject's last queued place
		if (view.UnitCommands(subject, -1, cmds)) {
			if (const auto* port = OrderLinesPort::Get()) port->pending.Apply(subject, -1, cmds, Draw::FactoryRallyCommands(view, subject, -1, cmds));
		}
		OG::LastDestination(cmds, [&](const CommandView& c) { return Target(view, c, fx, fz); });
		const bool routing = in.pathPreview && !ld.canFly;               // DESIGN: a flyer has no ground path, its line is straight
		pvAt += 1;
		const std::array<int, 4> rk{Floor(fx / ROUTE_STEP), Floor(fz / ROUTE_STEP), Floor(tx / ROUTE_STEP), Floor(tz / ROUTE_STEP)};
		if (!routing) { hasRoute = false; hasRouteKey = false; route.clear(); }
		else if ((!hasRouteKey || rk != routeKey) && pvAt >= ROUTE_EVERY) {
			// The cursor may have stopped during the route throttle.
			// A new path still needs new geometry at identical endpoints.
			hasKey = false;
			pvAt = 0; routeKey = rk; hasRouteKey = true; hasRoute = false; route.clear();
			std::vector<float3> wp;
			if (DrawOrderReads::PlanRoute(ls.defId, float3(fx, view.GroundHeight(fx, fz), fz), float3(tx, view.GroundHeight(tx, tz), tz), ROUTE_RADIUS, wp) &&
			    wp.size() >= 2) {
				for (const float3& p : wp) route.push_back(OG::P3{p.x, p.y, p.z});
				hasRoute = true;
			}
		}
		const std::array<int, 7> nk{cmd, Floor(fx), Floor(fz), Floor(tx), Floor(tz), (hasRoute ? 1 : 0) + (routing ? 2 : 0), in.oldHues ? 1 : 0};
		if (!hasKey || nk != key) {
			key = nk; hasKey = true;
			LuaNumber radius = 16;                          // DESIGN: ThinHalf(nil)
			if (ls.defId > 0) radius = view.UnitDefModelRadius(ls.defId);
			auto H = [&view](LuaNumber x, LuaNumber z) { return view.GroundHeight(x, z); };
			std::vector<OG::P3> pts;
			if (!routing) {
				// straight: from the pointer to the subject, so the arrowhead is at the subject's end
				pts = {OG::P3{tx, 0, tz}, OG::P3{fx, 0, fz}};
				drewRoute = false;
			} else if (hasRoute) {
				pts.push_back(OG::P3{fx, H(fx, fz), fz});
				for (size_t i = 1; i < route.size(); ++i) pts.push_back(route[i]);
				pts = OG::CurvePreview(pts, pl);
				drewRoute = true;
			}                                                // a path not (yet) found: nothing
			move = OG::MovePreview(pts, OG::RibbonColour(OG::FamilyOf(cmd), in.oldHues), OG::Animated(cmd),
			                       OG::ThinHalf(radius, look), H, look, pl, PW);
			moveEpoch = -1;
		}
	}
	const int n = static_cast<int>(move.size()); const bool routed = n > 0 && drewRoute;
	if (n != loggedMove || routed != loggedRoute) {   // proof subjects: actually drawn instances and routing
		loggedMove = n;
		loggedRoute = routed;
		LOG("[KT1ORD] preview move %d routed %d", n, routed ? 1 : 0);
	}
	if (n == 0) return;
	if (moveEpoch != r.Epoch()) { r.WriteRange(MOVE_FIRST, move); moveEpoch = r.Epoch(); }
	RangeUniforms u;
	u.params = {in.time, in.pathLook ? 0.0f : 1.0f, GLOW_W, 0.0f};   // same look as the queue, no hovered leg
	u.zoom = {1.5f * in.epp, OG::ThinHalf(16, look), in.viewH / ICON_LINES, 0.0f};   // DESIGN: the widget's numbers
	u.tune = {in.width, in.opacity, in.anim, 0.0f};
	u.look = {0.0f, in.lepp, MARK_LO, MARK_HI};
	r.DrawRange(MOVE_FIRST, n, u, in.shadows);
}

void Previews::SetFormation(const std::string& k, const std::vector<std::array<LuaNumber, 3>>& rings, float ax, float az, float bx, float bz,
                            float w, const DrawView& view) {
	formationKey = k; hasFormation = true;
	auto H = [&view](LuaNumber x, LuaNumber z) { return view.GroundHeight(x, z); };
	formation = OG::FormationPreview(rings, ax, az, bx, bz, w, H, look, pl, PW);
	formationEpoch = -1;
}

void Previews::ClearFormation() {
	formation.clear();
	formationKey.clear();
	hasFormation = false;
	formationEpoch = -1;
	if (loggedFormation > 0) LOG("[KT1ORD] preview formation 0");
	loggedFormation = 0;
}

void Previews::DrawFormation(Ribbons& r, const FormationLook& f) {
	const int n = static_cast<int>(formation.size());
	if (n != loggedFormation || (n > 0 && formationEpoch != r.Epoch())) {
		loggedFormation = n;
		LOG("[KT1ORD] preview formation %d", n);
	}
	if (n == 0) return;
	if (formationEpoch != r.Epoch()) { r.WriteRange(FORMATION_FIRST, formation); formationEpoch = r.Epoch(); }
	RangeUniforms u;
	u.params = {0.0f, f.ribbonStyle ? 1.0f : 0.0f, GLOW_W, 0.0f};
	u.zoom = {f.half, OG::ThinHalf(16, look), 0.0f, 0.0f};          // DESIGN: the widget's numbers
	u.tune = {f.width, f.opacity, f.anim, 0.0f};
	u.look = {0.0f, f.epp, MARK_LO, MARK_HI};
	r.DrawRange(FORMATION_FIRST, n, u, f.shadows);
}

} // namespace OrderLinesRibbons
} // namespace KT1
