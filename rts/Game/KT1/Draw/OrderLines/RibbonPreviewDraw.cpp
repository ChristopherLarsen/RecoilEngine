/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13 part 2: hud_orderribbons' move preview and formation preview drawn by the engine.
//
// Replaces:   hud_orderribbons' MovePreview with its draw in DrawEngine (the ribbon look), and SetPreview, DrawPreview and
//             ClearPreview (called by hud_formation) while the system is on. The widget keeps the inputs it hands over until
//             FRAME owns them: the queue key (QueueKey), the checks' forced placement (previewAt), the far-view fade's half width,
//             width and opacity (farview_fade), the elmos per pixel, the look's width, opacity and animation.
// Reads:      DrawView (Status, UnitCommands, UnitDefInfo, UnitDefModelRadius, GroundHeight, Visible, Feature), FrameFacts
//             (pointer), the widget's active command and selection, and DrawOrderReads::PlanRoute
//             (Spring.RequestPath from unsynced code).
// Draws:      the instances in the ribbons' buffer ranges the widget used (move preview at MAX_INST - PREVIEW_MAX - MOVE_PV_MAX,
//             formation at MAX_INST - PREVIEW_MAX) with the ribbons' shader at the selected intensities.
// Selection:  hud_orderribbons supplies the first selected ids in Spring.GetSelectedUnits() order when placing a preview.
//             That order chooses the Shift leader and the first 64 positions in the mean. Older widgets use FrameFacts.
// Differs:    the route's path is deleted at once (the Lua's when its userdata is collected). The formation layout is built
//             when it is drawn (the Lua: when hud_formation hands it), from the last layout handed over.
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D13)

#include "Game/KT1/Draw/OrderLines/RibbonPreviewDraw.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"
#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include <string>

#include <cmath>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/OrderLines/RibbonDraw.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesPort.h"
#include "Game/KT1/Host/DrawOrderReads.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawView.h"
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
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

// A factory's rally orders (rules params rally_n, rally_<i>_cmd, _t, _x, _y, _z), a unit target resolved when seen
void FactoryRallyEnd(const DrawView& view, int unit, LuaNumber& x, LuaNumber& z) {
	float n = 0;
	if (!view.UnitRulesParam(unit, "rally_n", n) || n < 1) return;
	std::vector<OG::RallyOrder> orders;
	for (int i = 1; i <= static_cast<int>(n); ++i) {
		const std::string p = "rally_" + std::to_string(i) + "_";
		float cmd = 0, t = 0, px = 0, py = 0, pz = 0;
		if (!view.UnitRulesParam(unit, p + "cmd", cmd) || cmd == 0) continue;
		view.UnitRulesParam(unit, p + "t", t);
		OG::RallyOrder o;
		o.cmd = static_cast<int>(cmd);
		if (t == 0) {
			view.UnitRulesParam(unit, p + "x", px); view.UnitRulesParam(unit, p + "y", py); view.UnitRulesParam(unit, p + "z", pz);
			o.hasPoint = true; o.x = px; o.y = py; o.z = pz;
		} else {
			UnitStatus s;
			if (view.Status(static_cast<int>(t), s)) { o.hasPoint = true; o.x = s.pos.x; o.y = s.pos.y; o.z = s.pos.z; }
		}
		orders.push_back(o);
	}
	OG::RallyQueueEnd(orders, x, z);
}

int Floor(LuaNumber v) { return static_cast<int>(std::floor(v)); }

} // namespace

void Previews::MoveFrame(Ribbons& r, const DrawView& view, const FrameFacts& facts, const Inputs& in) {
	const int cmd = in.previewCommand.Command(in.forced, DrawOrderReads::ActiveCommandId);
	const auto& sel = in.previewCommand.FromWidget() ? in.previewSelection : facts.Selected();
	if (!OG::PreviewKind(cmd) || sel.empty()) { MoveNone(); hasRoute = false; hasRouteKey = false; }
	else {
		const bool straight = OG::PreviewStraight(cmd);
		LuaNumber tx = 0, tz = 0;
		bool at = false;
		if (in.forced) { tx = in.forcedX; tz = in.forcedZ; at = true; }
		else {
			const RayHit& h = facts.Pointer().hit;
			if (straight && h.kind == RayHit::Unit) { UnitStatus s; if (view.Status(h.unitId, s)) { tx = s.pos.x; tz = s.pos.z; at = true; } }
			else if (straight && h.kind == RayHit::Feature) { FeatureView f; if (view.Feature(h.featureId, f)) { tx = f.pos.x; tz = f.pos.z; at = true; } }
			else if (h.kind != RayHit::Sky && h.kind != RayHit::None && h.hasGround) { tx = h.ground.x; tz = h.ground.z; at = true; }
		}
		if (!at) MoveNone();
		else {
			LuaNumber fx = 0, fz = 0;
			int k = 0;
			for (size_t i = 0; i < sel.size() && i < static_cast<size_t>(MeanMax); ++i) {
				UnitStatus s;
				if (view.Status(sel[i], s)) { fx = fx + s.pos.x; fz = fz + s.pos.z; k += 1; }
			}
			if (k == 0) move.clear();   // the Lua: movePv.n = 0, its key kept
			else {
				fx = fx / static_cast<LuaNumber>(k); fz = fz / static_cast<LuaNumber>(k);
				const int lead = sel.front();
				UnitStatus ls;
				const bool hasLead = view.Status(lead, ls);
				UnitDefView ld;
				const bool hasDef = hasLead && view.UnitDefInfo(ls.defId, ld);
				const int def = hasDef ? ls.defId : -1;
				if (def != previewDef) {
					// The same cursor endpoints can switch from ground to air,
					// or to a larger footprint with a different path.
					previewDef = def;
					hasKey = hasRouteKey = hasRoute = false;
					route.clear();
				}
				if (in.queue) {                                     // Shift: from the leader's last queued place
					std::vector<CommandView> cmds;
					if (view.UnitCommands(lead, -1, cmds)) {
						if (const auto* port = OrderLinesPort::Get()) port->pending.Apply(lead, -1, cmds);
					}
					OG::LastDestination(cmds, [&](const CommandView& c) { return Target(view, c, fx, fz); });
					FactoryRallyEnd(view, lead, fx, fz);              // a factory's rally: from its last published point
				}
				pvAt += 1;
				const std::array<int, 4> rk{Floor(fx / ROUTE_STEP), Floor(fz / ROUTE_STEP), Floor(tx / ROUTE_STEP), Floor(tz / ROUTE_STEP)};
				if (straight) { hasRoute = false; hasRouteKey = false; route.clear(); }
				else if ((!hasRouteKey || rk != routeKey) && pvAt >= ROUTE_EVERY) {
					// The cursor may have stopped during the route throttle.
					// A new path still needs new geometry at identical endpoints.
					hasKey = false;
					pvAt = 0; routeKey = rk; hasRouteKey = true; hasRoute = false; route.clear();
					std::vector<float3> wp;
					if (hasDef && !ld.canFly &&
					    DrawOrderReads::PlanRoute(ls.defId, float3(fx, view.GroundHeight(fx, fz), fz), float3(tx, view.GroundHeight(tx, tz), tz), ROUTE_RADIUS, wp) &&
					    wp.size() >= 2) {   // DESIGN: the Lua's #wp >= 2
						for (const float3& p : wp) route.push_back(OG::P3{p.x, p.y, p.z});
						hasRoute = true;
					}
				}
				const std::array<int, 7> nk{cmd, Floor(fx), Floor(fz), Floor(tx), Floor(tz), hasRoute ? 1 : 0, in.oldHues ? 1 : 0};
				if (!hasKey || nk != key) {
					key = nk; hasKey = true;
					LuaNumber radius = 16;                          // DESIGN: ThinHalf(nil), the Lua's radius or 16
					if (hasLead && ls.defId > 0) radius = view.UnitDefModelRadius(ls.defId);
					auto H = [&view](LuaNumber x, LuaNumber z) { return view.GroundHeight(x, z); };
					move = OG::MovePreview(fx, fz, tx, tz, straight, hasRoute ? &route : nullptr, OG::RibbonColour(OG::FamilyOf(cmd), in.oldHues),
					                       OG::Animated(cmd), OG::ThinHalf(radius, look), H, look, pl, PW, &drewRoute);
					moveEpoch = -1;
				}
			}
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
	formationKey = k; hasFormation = true; formationW = w;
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

// SetPreview(key, rings, ax, az, bx, bz, w) -> true (nothing: the system is off, the widget keeps its own)
int LuaSetPreview(lua_State* L, Ribbons& r, const DrawView* view, bool active) {
	if (CLuaHandle::GetHandleSynced(L) || view == nullptr || !active) return 0;
	const char* k = luaL_checkstring(L, 1);
	if (r.Preview().FormationMatches(k)) {
		lua_pushboolean(L, true);
		return 1;
	}
	luaL_checktype(L, 2, LUA_TTABLE);
	std::vector<std::array<LuaNumber, 3>> rings;
	for (int i = 1;; ++i) {
		lua_rawgeti(L, 2, i);
		if (!lua_istable(L, -1)) { lua_pop(L, 1); break; }
		std::array<LuaNumber, 3> ring{};
		for (int j = 0; j < 3; ++j) { lua_rawgeti(L, -1, j + 1); ring[j] = lua_tonumber(L, -1); lua_pop(L, 1); }   // DESIGN: x, z, r
		rings.push_back(ring);
		lua_pop(L, 1);
	}
	r.Preview().SetFormation(k, rings, luaL_checkfloat(L, 3), luaL_checkfloat(L, 4), luaL_checkfloat(L, 5), luaL_checkfloat(L, 6),
	                         luaL_checkfloat(L, 7), *view);
	lua_pushboolean(L, true);
	return 1;
}

// DrawPreview{ style, shadows, half, width, opacity, anim, epp } -> true (nothing: the engine cannot draw it, the widget does)
int LuaDrawPreview(lua_State* L, Ribbons& r, bool active) {
	if (CLuaHandle::GetHandleSynced(L) || !active || !lua_istable(L, 1)) return 0;
	auto num = [L](const char* k, float def) { lua_getfield(L, 1, k); const float v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : def; lua_pop(L, 1); return v; };
	Previews::FormationLook f;
	lua_getfield(L, 1, "style"); f.ribbonStyle = !(lua_isstring(L, -1) && std::string(lua_tostring(L, -1)) == "path"); lua_pop(L, 1);
	lua_getfield(L, 1, "shadows"); f.shadows = lua_toboolean(L, -1); lua_pop(L, 1);
	f.half = num("half", 0.0f); f.width = num("width", 1.0f); f.opacity = num("opacity", 1.0f); f.anim = num("anim", 1.0f); f.epp = num("epp", 0.0f);
	if (!r.Ready(f.shadows)) return 0;
	r.Preview().DrawFormation(r, f);
	lua_pushboolean(L, true);
	return 1;
}

int LuaClearPreview(lua_State* L, Ribbons& r) {
	if (CLuaHandle::GetHandleSynced(L)) return 0;
	r.Preview().ClearFormation();
	return 0;
}

} // namespace OrderLinesRibbons
} // namespace KT1
