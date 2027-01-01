/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13 part 2: the move preview drawn by the engine.
//
// Replaces:   hud_orderribbons' MovePreview (the ribbon look). The formation drag's unit ghosts are
//             UI/Input/KT1InputFormation.cpp's.
// Reads:      DrawView (Status, UnitCommands, UnitDefInfo, UnitDefModelRadius, GroundHeight, Visible, Feature), FrameFacts
//             (pointer, selection), the style command, and DrawOrderReads::PlanRoute when the pathfinding option is on.
// Draws:      the instances in the ribbons' buffer range MAX_INST - PREVIEW_MAX - MOVE_PV_MAX with the ribbons' shader; the
//             builders' job lines (bug 27, Core/OrderGeom/WhiteLines.h) in the top range MAX_INST - PREVIEW_MAX; the factories'
//             rally lines as triangle strips (Core/OrderGeom/RallyRibbon.h: their opacity changes along the line).
// Differs:    a flyer has no ground path, so its line stays straight with the pathfinding option on.
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D13)

#include "Game/KT1/Draw/OrderLines/RibbonPreviewDraw.h"
#include "Game/KT1/Core/OrderGeom/DragPreview.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"
#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include "Game/KT1/Core/OrderGeom/RallyRibbon.h"
#include "Game/KT1/Core/OrderGeom/RibbonBook.h"
#include "Game/KT1/Core/OrderGeom/WhiteLines.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/OrderLines/FactoryRally.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesGL.h"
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
constexpr int PREVIEW_MAX = 1024;     // PLACEHOLDER (PREVIEW_MAX): kept free at the top (the formation preview's until UI-149 v9)
constexpr int MOVE_PV_MAX = 256;      // DESIGN (MOVE_PV_MAX): the move preview's range, under the formation's
constexpr int MOVE_FIRST = MAX_INST - PREVIEW_MAX - MOVE_PV_MAX;
constexpr int ROUTE_EVERY = 6;        // DESIGN (MOVE_PV_EVERY): frames between route requests
constexpr float ROUTE_STEP = 32.0f;   // DESIGN (MOVE_PV_STEP): elmos the ends move before the route is asked again
constexpr float ROUTE_RADIUS = 16.0f; // DESIGN: the route request's goal radius (the widget's RequestPath(..., 16))
constexpr float GLOW_W = 2.6f;        // DESIGN (GEOM.GLOW_W)
constexpr float ICON_LINES = 1440.0f; // DESIGN: zoom.z is the view's height over 1440 lines
constexpr int RALLY_FIRST = MAX_INST - PREVIEW_MAX;   // DESIGN (bug 27): the white lines take the free top range
constexpr int RALLY_MAX = PREVIEW_MAX;
constexpr int RALLY_FACTORIES = 64;   // DESIGN: hud_rally's 64 factories a frame (the white lines' cap before)
constexpr LuaNumber RALLY_RADIUS = 16;   // DESIGN: ThinHalf(nil), the thin line of one unit
// OWNER CHOICE 2026-12-26 (bug 27): white, its edges grey (RibbonShader.cpp: a pale ribbon's edge darkens)
constexpr std::array<float, 4> RALLY_COL{1.0f, 1.0f, 1.0f, 0.85f};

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

// the footprint a factory's rally line starts at; a mobile factory's model is longer than the ground it blocks
OG::RallyBox FootprintOf(const UnitStatus& s, const UnitDefView& d) {
	OG::RallyBox b;
	b.x = s.pos.x; b.z = s.pos.z;
	b.halfX = d.xsize * SQUARE_SIZE * 0.5f; b.halfZ = d.zsize * SQUARE_SIZE * 0.5f;
	if (!d.immobile) b.halfZ = std::max(b.halfZ, d.sizeZ * 0.5f);
	const float len = std::hypot(s.front.x, s.front.z);
	if (s.hasFront && len > 1e-3f) { b.fx = s.front.x / len; b.fz = s.front.z / len; }
	return b;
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
			bool rallyList = false;
			if (const auto* port = OrderLinesPort::Get()) {
				rallyList = Draw::FactoryRallyCommands(view, subject, -1, cmds);
				port->pending.Apply(subject, -1, cmds, rallyList);
			}
			OG::TheDragPreview().Apply(subject, cmds, 0, rallyList);    // bug 26: a dragged last waypoint is read at the pointer
		}
		OG::LastDestination(cmds, [&](const CommandView& c) { return Target(view, c, fx, fz); });
		if (ld.isFactory) {                                              // bug 7: from the factory's edge, or its rally mark's circle
			const OG::P3 from{fx, 0, fz}, to{tx, 0, tz};
			const auto cut = cmds.empty() ? OG::RallyCut({from, to}, FootprintOf(ls, ld), 0)
			                              : OG::RallyCut({to, from}, OG::RallyBox{tx, tz}, OG::RallyLook().decalD / 2);
			if (!cut.empty()) { const OG::P3& at = cmds.empty() ? cut.front() : cut.back(); fx = at.x; fz = at.z; }
		}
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
		// During the request throttle a previous route can belong to a different queue tail or pointer cell.
		const bool currentRoute = hasRoute && hasRouteKey && rk == routeKey;
		const std::array<int, 7> nk{cmd, Floor(fx), Floor(fz), Floor(tx), Floor(tz), (currentRoute ? 1 : 0) + (routing ? 2 : 0), in.oldHues ? 1 : 0};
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
			} else if (currentRoute) {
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
	u.look = {0.0f, in.lepp, OG::MARK_PX_LO, OG::MARK_PX_HI};
	r.DrawRange(MOVE_FIRST, n, u, in.shadows);
}

// OWNER CHOICE 2026-12-19 (beyond the original, which shows only the rally orders' own marks), its look 2026-12-31 (playtest 1290
// bug 7, "B, fading ribbon"): from the edge of each own selected factory through its rally points to the last one's circle; with
// the queue key held, every factory of our own team, whose marks KT1OrderLines.cpp then draws too. Our team only, so an enemy
// factory never shows one. A dragged rally point is read at the pointer (bug 26).
int Previews::RallyFrame(Ribbons& r, const DrawView& view, const FrameFacts& facts, const Inputs& in) {
	const int team = view.Viewer().team;
	rallyFacs.assign(facts.Selected().begin(), facts.Selected().end());
	if (facts.Pointer().shift || in.queue) {
		view.TeamUnits(team, rallyTeam);
		for (const int u : rallyTeam) if (std::find(rallyFacs.begin(), rallyFacs.end(), u) == rallyFacs.end()) rallyFacs.push_back(u);
	}
	rally.clear();
	rallied.clear();
	rallyEpp = in.epp;
	strip.clear();
	strips.clear();
	int drawn = 0;
	auto H = [&view](LuaNumber x, LuaNumber z) { return view.GroundHeight(x, z); };
	const LuaNumber w = OG::LineHalf(OG::ThinHalf(RALLY_RADIUS, look), 1, look);
	std::vector<CommandView> cmds;
	std::vector<OG::P3> pts;
	for (const int u : rallyFacs) {
		if (drawn >= RALLY_FACTORIES) break;
		UnitStatus us;
		UnitDefView ud;
		if (!view.Status(u, us) || us.team != team) continue;
		cmds.clear();
		if (!Draw::RallyCommands(view, u, -1, cmds) || !view.UnitDefInfo(us.defId, ud)) continue;
		OG::TheDragPreview().Apply(u, cmds, 0, true);
		pts.assign(1, OG::P3{us.pos.x, 0, us.pos.z});
		bool mark = false;                              // the last point carries the mark
		for (const CommandView& c : cmds) {
			LuaNumber x = 0, z = 0;
			if (!Target(view, c, x, z)) continue;
			pts.push_back(OG::P3{x, 0, z});
			mark = OG::RallyKind(c.id);
		}
		if (pts.size() < 2) continue;
		rallied.push_back(u);
		const auto cut = OG::RallyCut(pts, FootprintOf(us, ud), mark ? OG::RallyLook().decalD / 2 : 0);
		const int n = OG::RallyStrip(cut, H, OG::RallyRibbonLook(), in.epp, in.width, in.opacity, PW, strip);
		if (n > 0) strips.push_back(n);
		drawn += 1;
	}
	DrawStrips();
	// bug 27 (owner 2026-12-26): the lines other HUD systems once drew thin (a builder to its job) as white ribbons too
	for (const auto& s : OG::TheWhiteLines().Frame()) {
		if (static_cast<int>(rally.size()) >= RALLY_MAX) break;
		pts.assign({OG::P3{s.ax, 0, s.az}, OG::P3{s.bx, 0, s.bz}});
		LuaNumber u0 = 0;
		const std::vector<OG::FPt> f = OG::Follow(pts, H, u0, look.lift, look, PW);
		OG::EmitRibbon(rally, look, f, {1.0f, 1.0f, 1.0f, RALLY_COL[3] * s.alpha}, 0, w, false, 0, false, 0);
		drawn += 1;
	}
	if (static_cast<int>(rally.size()) > RALLY_MAX) rally.resize(static_cast<size_t>(RALLY_MAX));
	const int n = static_cast<int>(rally.size());
	if (RallyCount() != loggedRally) {   // proof subject: the rally lines and white ribbons drawn, on change only
		loggedRally = RallyCount();
		LOG("[KT1ORD] rally ribbons %d instances %d", drawn, loggedRally);
	}
	if (n == 0 || !r.Ready(in.shadows)) return static_cast<int>(strips.size());
	r.WriteRange(RALLY_FIRST, rally);
	RangeUniforms ru;
	ru.params = {in.time, in.pathLook ? 0.0f : 1.0f, GLOW_W, 0.0f};   // the queue's look, no hovered leg
	ru.zoom = {1.5f * in.epp, OG::ThinHalf(16, look), in.viewH / ICON_LINES, 0.0f};   // DESIGN: as the move preview
	ru.tune = {in.width, in.opacity, in.anim, 0.0f};
	ru.look = {0.0f, in.lepp, OG::MARK_PX_LO, OG::MARK_PX_HI};
	r.DrawRange(RALLY_FIRST, n, ru, in.shadows);
	return drawn;
}

// the rally lines, white as their mark, in the same state (KT1OrderLines.cpp BeginState)
void Previews::DrawStrips() {
	if (strips.empty()) return;
	OrderLinesGL::State saved;
	saved.Save();
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(-2.0f, -2.0f);   // DESIGN: the mark's
	size_t at = 0;
	for (const int n : strips) {
		glBegin(GL_TRIANGLE_STRIP);
		for (const size_t end = at + static_cast<size_t>(n); at < end; ++at) {
			const OG::RallyVertex& v = strip[at];
			glColor4f(1.0f, 1.0f, 1.0f, v.a);
			glVertex3f(v.x, v.y, v.z);
		}
		glEnd();
	}
	saved.Restore();
}

} // namespace OrderLinesRibbons
} // namespace KT1
