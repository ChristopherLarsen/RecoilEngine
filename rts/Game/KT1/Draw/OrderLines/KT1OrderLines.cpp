/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: OrderLines (version 1), WORLDDRAW family (D12/D13). Its first part: the factory rally decal.
//
// Replaces:   the drawing of hud_rally.lua (DrawWorldPreUnit). The order lines, waypoints, acknowledgement marks, queue
//             feedback and ribbons follow (hud_orderlines, hud_queuefeedback, hud_orderribbons). Stand-down (game side): with
//             the system on ("on" mode), hud_rally's DrawWorldPreUnit skips its decals while Spring.KT1.Enabled("OrderLines") is
//             true (its rise bookkeeping goes on, as here);
//             the widget stays loaded for WG.hudRally (Get, Orders, Clear, the rally_clear action), which HUD widgets read.
// Switch:     mod option kt1_orderlines = 0 (default) / 1 / check, or the family's kt1_fam_worlddraw. Unsynced: draw only.
// Reads:      DrawView (UnitCapacity, Alive, Status, Feature, UnitRulesParam, GroundHeight) and FrameFacts (selection,
//             step and fraction). No Sim/ include. Numbers: the Lua's float (DetMath::LuaNumber), trig math::cos/sin.
// Draws:      WorldPreUnit: per selected factory with a rally (the rally gadget's rules params rally_n, rally_<i>_cmd, _t,
//             _x, _y, _z) a ground-draped white ring and flag at its last rally order (Core/OrderGeom/RallyDecal.h), with
//             the Lua's GL calls and state (depth test, no depth write, polygon offset -2 -2, no culling).
// Differs:    (1) the Lua also restarts the rise when an order is given to the factory (its UnitCommand) without changing
//             the rally; here the rise starts only when the drawn rally changes (no command events on the draw side yet).
//             (2) a factory's remembered rally is forgotten on the first drawn frame it is no longer alive (the Lua: on
//             UnitDestroyed). (3) the 64-factory cap takes the selection in ascending id order (the Lua: GetSelectedUnits
//             order), so past 64 selected factories the drawn subset may differ. (4) the decal draws before every Lua DrawWorldPreUnit (gfx_vision at layer -60 drew under
//             it): the same place once D09's vision overlay is native (order 7300 < 7310).
// Not:        isFactory is not tested: only factories carry rally_n (ord_rally.lua publishes for factory defs only).
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D12)

#include <algorithm>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/OrderGeom/ClassicLines.h"
#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include "Game/GameSetup.h"
#include "Rendering/GL/glExtra.h"
#include "System/Color.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Rendering/GL/myGL.h"
#include "Lua/LuaUtils.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "OrderLines";
constexpr float GAME_SPEED = 30.0f;   // GAME_SPEED, steps a second (the Lua's sim time base)   // KT1 lint: allow frame-literal draw side, the Lua's Game.gameSpeed

namespace OG = Core::OrderGeom;
using OG::LuaNumber;

LuaNumber EngCos(LuaNumber a) { return math::cos(a); }   // the Lua's math.cos
LuaNumber EngSin(LuaNumber a) { return math::sin(a); }

class OrderLines : public Rule, public DrawSystem {
public:
	// the last two: on by default (no), honours the check-mode contract (yes: it draws only)
	OrderLines() : Rule({NAME, 1, false, "hud_rally", false, true}) {}

	void Start() override { DrawPhases::Add(this); }

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::WorldPreUnit) | PhaseBit(DrawPhase::World); }
	int Order() const override { return 7310; }   // DESIGN: WORLDDRAW, after the vision overlay's 7300
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }   // check: the Lua draws alone (a draw system compares by capture)
	// the rise bookkeeping is kept (an A/B capture turns the system off for one side of a held shot; clearing it would
	// drop a rise the Lua side, which keeps counting while it stands down, still draws); the proof line prints again
	void Resumed() override { loggedRallies = -1; loggedSegs = -1; }

	// Spring.KT1.OrderLines.SetView{ hidden, held, force, style, hues }: hud_orderlines' state each frame (its Update), so the
	// engine draws exactly what the widget would: hidden (hud.hidden or its off switch), held (QueueKey), force (forceAll),
	// style (Style()), hues (the profile's orderhues). Before the first call: the mod options and the Shift key.
	void PushLua(lua_State* L) override { LuaPushRawNamedCFunc(L, "SetView", LSetView); }

	void Draw(const DrawContext& ctx) override {
		if (ctx.phase == DrawPhase::WorldPreUnit) DrawRallies(ctx);
		else if (ctx.phase == DrawPhase::World) DrawClassic(ctx);
	}

private:
	// ---- classic order lines and waypoint decals (hud_orderlines DrawWorld, its classic part) ----
	static constexpr int MAX_UNITS = 300;   // PLACEHOLDER (hud_orderlines MAX_UNITS): units drawn while Shift shows everything
	static constexpr int MAX_CMDS = 24;     // PLACEHOLDER (MAX_CMDS): queued orders drawn per unit
	static constexpr LuaNumber WAYPOINT_R = 7.0f;   // DESIGN (WAYPOINT_R), elmos

	// mod options read once: ui_orderlines (the look) and ui_orderlines_hash (the shown/hidden check)
	void ReadOptions() {
		if (optionsRead) return;
		optionsRead = true;
		const auto& o = CGameSetup::GetModOptions();
		const auto s = o.find("ui_orderlines");
		classicOption = s != o.end() && s->second == "classic";
		const auto h = o.find("ui_orderlines_hash");
		hideAll = h != o.end() && h->second == "hide";
		forceAll = h != o.end() && h->second == "show";
	}

	// hud_orderlines Target: the place of a queued order, false for none
	bool Target(const DrawView& view, const CommandView& c, LuaNumber& x, LuaNumber& y, LuaNumber& z) const {
		if (c.nParams >= 3) { x = c.params[0]; y = c.params[1]; z = c.params[2]; return true; }   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (c.nParams != 1) return false;
		const int id = static_cast<int>(c.params[0]);
		if (view.Visible(id)) {
			UnitStatus us;
			if (!view.Status(id, us)) return false;
			x = us.pos.x; y = us.pos.y; z = us.pos.z;
			return true;
		}
		FeatureView fv;
		if (!view.Feature(id - view.UnitCapacity(), fv)) return false;
		x = fv.pos.x; y = fv.pos.y; z = fv.pos.z;
		return true;
	}

	// hud_orderlines Entries
	void Entries(const DrawView& view, const std::vector<int>& list, std::vector<OG::Entry>& out) {
		out.clear();
		for (const int u : list) {
			UnitStatus us;
			if (!view.Status(u, us)) continue;
			UnitDefView def;
			const bool hasDef = view.UnitDefInfo(us.defId, def);
			view.UnitCommands(u, MAX_CMDS, cmds);
			OG::Entry e;
			for (const CommandView& c : cmds) {
				const OG::Fam fam = OG::FamilyOf(c.id);
				LuaNumber x = 0.0f, y = 0.0f, z = 0.0f;
				if (fam == OG::Fam::None || !Target(view, c, x, y, z)) continue;
				OG::Leg l;
				l.id = c.id; l.fam = fam; l.x = x; l.y = y; l.z = z;
				l.hasTarget = c.nParams == 1;
				l.target = c.params[0];
				e.legs.push_back(l);
			}
			if (e.legs.empty()) continue;
			e.unit = u; e.x = us.pos.x; e.y = us.pos.y; e.z = us.pos.z;
			e.factory = hasDef && def.isFactory;
			e.air = hasDef && def.canFly;
			out.push_back(std::move(e));
		}
	}

	// hud_orderlines DestinationDecal, in the colour already set (col, 0.9)
	void DestinationDecal(const OG::Leg& l, const SColor& col) const {
		const OG::MarkKind kind = OG::MarkKindOf(l.id);
		const std::vector<OG::Seg> segs = kind == OG::MarkKind::None ? std::vector<OG::Seg>{} : OG::Segs(kind, WAYPOINT_R, segTrig);
		const float3 p(l.x, l.y, l.z);
		if (kind == OG::MarkKind::None || (segs.empty() && !OG::Ringed(kind))) { glSurfaceCircleLua(p, WAYPOINT_R, col, 10); return; }   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (OG::Ringed(kind) || kind == OG::MarkKind::Move || kind == OG::MarkKind::AMove) glSurfaceCircleLua(p, WAYPOINT_R, col, 16);   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (kind == OG::MarkKind::Patrol) glSurfaceCircleLua(p, WAYPOINT_R * 0.55f, col, 12);   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (!segs.empty()) {
			glBegin(GL_LINES);
			for (const OG::Seg& q : segs) { glVertex3f(l.x + q.x1, l.y + 2, l.z + q.z1); glVertex3f(l.x + q.x2, l.y + 2, l.z + q.z2); }   // DESIGN: the Lua's numbers (params, segments, offsets)
			glEnd();
		}
	}

	void DrawClassic(const DrawContext& ctx) {
		ReadOptions();
		int segs = 0;
		const bool shown = view.set ? (!view.hidden && view.classic && (view.held || view.force))
		                            : (!hideAll && classicOption && (ctx.facts.Pointer().shift || forceAll));   // GEOM.ShownUnits (UI-150 v2 R1, R2)
		if (shown) {
			const DrawView& dv = ctx.view;
			dv.TeamUnits(dv.Viewer().team, units);
			if (static_cast<int>(units.size()) > MAX_UNITS) units.resize(MAX_UNITS);
			Entries(dv, units, entries);
			if (!entries.empty()) {
				const std::vector<OG::Group> groups = OG::Groups(entries);
				SaveState();
				glDisable(GL_DEPTH_TEST);
				glDisable(GL_POLYGON_OFFSET_FILL);
				glDisable(GL_POLYGON_OFFSET_LINE);
				glDisable(GL_POLYGON_OFFSET_POINT);
				glLineWidth(2.0f);   // DESIGN: the Lua's gl.LineWidth(2)
				for (const OG::Group& g : groups) {
					LuaNumber px = 0.0f, py = 0.0f, pz = 0.0f;
					if (g.n > 1) { px = g.x; pz = g.z; py = dv.GroundHeight(px, pz); }
					else { const OG::Entry& m = entries[g.members[0]]; px = m.x; py = m.y; pz = m.z; }
					for (const OG::Leg& l : g.legs) {
						const auto& c = view.oldHues ? OG::PaletteOld(l.fam) : OG::PaletteNew(l.fam);
						glColor4f(c[0], c[1], c[2], 0.75f);   // DESIGN: the Lua's line alpha
						glBegin(GL_LINES);
						glVertex3f(px, py + 4, pz);   // DESIGN: the Lua's numbers (params, segments, offsets)
						glVertex3f(l.x, l.y + 4, l.z);   // DESIGN: the Lua's numbers (params, segments, offsets)
						glEnd();
						const float rgba[4] = {c[0], c[1], c[2], 0.9f};   // DESIGN: the Lua's waypoint alpha
						glColor4fv(rgba);
						DestinationDecal(l, SColor(rgba));
						segs += 1;
						px = l.x; py = l.y; pz = l.z;
					}
				}
				EndState();
			}
		}
		if (segs != loggedSegs) {   // proof subject (lf_proof draw): classic legs drawn, on change only
			loggedSegs = segs;
			LOG("[KT1ORD] lines %d", segs);
		}
	}

	// hud_rally Orders + PointOf: the factory's rally orders with their points, from the rally gadget's rules params
	void Orders(const DrawView& view, int fac, std::vector<OG::RallyOrder>& out) {
		out.clear();
		float n = 0.0f;
		if (!view.UnitRulesParam(fac, "rally_n", n)) n = 0.0f;
		const int maxUnits = view.UnitCapacity();
		for (int i = 1; i <= static_cast<int>(n); ++i) {
			const std::string p = "rally_" + std::to_string(i) + "_";
			float cmd = 0.0f;
			if (!view.UnitRulesParam(fac, p + "cmd", cmd)) continue;
			float t = 0.0f;
			if (!view.UnitRulesParam(fac, p + "t", t)) t = 0.0f;
			OG::RallyOrder o;
			o.cmd = static_cast<int>(cmd);
			if (t != 0.0f) {
				const int id = static_cast<int>(t);
				if (id >= maxUnits) {
					FeatureView fv;
					if (view.Feature(id - maxUnits, fv)) { o.hasPoint = true; o.x = fv.pos.x; o.y = fv.pos.y; o.z = fv.pos.z; }
				} else {
					UnitStatus us;
					if (view.Status(id, us)) { o.hasPoint = true; o.x = us.pos.x; o.y = us.pos.y; o.z = us.pos.z; }
				}
			} else {
				float x = 0.0f, y = 0.0f, z = 0.0f;
				if (view.UnitRulesParam(fac, p + "x", x) && view.UnitRulesParam(fac, p + "y", y) && view.UnitRulesParam(fac, p + "z", z)) {
					o.hasPoint = true; o.x = x; o.y = y; o.z = z;
				}
			}
			out.push_back(o);
		}
	}

	// not hot: at most 64 selected factories a frame (the Lua's cap)
	void DrawRallies(const DrawContext& ctx) {
		const DrawView& view = ctx.view;
		for (auto it = lastKey.begin(); it != lastKey.end(); ) { if (view.Alive(it->first)) ++it; else it = lastKey.erase(it); }
		for (auto it = risen.begin(); it != risen.end(); ) { if (view.Alive(it->first)) ++it; else it = risen.erase(it); }

		const LuaNumber now = (static_cast<LuaNumber>(ctx.facts.Step()) + ctx.facts.StepFraction()) / GAME_SPEED;   // the Lua's Now()
		int drawn = 0;
		bool stateSet = false;
		for (const int u : ctx.facts.Selected()) {
			if (drawn >= look.maxFactories) break;
			Orders(view, u, orders);
			const OG::Rally r = OG::RallyOf(orders);
			const std::string key = OG::RallyKey(r);
			const auto lk = lastKey.find(u);
			if (lk != lastKey.end() && lk->second != key && r.set) risen[u] = now;
			lastKey[u] = key;
			if (!r.set) continue;
			LuaNumber k = 1.0f;
			const auto rs = risen.find(u);
			if (rs != risen.end()) {
				const OG::Rise rise = OG::RiseAt(now - rs->second, look);
				if (rise.done) risen.erase(rs); else k = rise.k;
			}
			if (!stateSet) { BeginState(); stateSet = true; }
			DrawDecal(view, r.x, r.z, k);
			drawn += 1;
		}
		if (stateSet) EndState();
		if (drawn != loggedRallies) {   // proof subject (lf_proof draw): rally decals drawn, on change only
			loggedRallies = drawn;
			LOG("[KT1ORD] rallies %d", drawn);
		}
	}

	// the Lua's state for the decals (LuaOpenGL::ResetGLState, then DepthTest(true), DepthMask(false), PolygonOffset(-2, -2),
	// Culling(false)); restored after
	void BeginState() {
		SaveState();
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glEnable(GL_POLYGON_OFFSET_LINE);
		glEnable(GL_POLYGON_OFFSET_POINT);
		glPolygonOffset(-2.0f, -2.0f);   // DESIGN: the Lua's gl.PolygonOffset(-2, -2)
		glColor4f(1.0f, 1.0f, 1.0f, look.alpha);
	}

	// saves what EndState puts back, then sets the Lua's world state (ResetGLState; no depth test, no depth write)
	void SaveState() {
		glGetFloatv(GL_LINE_WIDTH, &saved.lineWidth);
		glGetBooleanv(GL_DEPTH_TEST, &saved.depthTest);
		glGetBooleanv(GL_DEPTH_WRITEMASK, &saved.depthMask);
		glGetBooleanv(GL_BLEND, &saved.blend);
		glGetBooleanv(GL_CULL_FACE, &saved.cull);
		glGetBooleanv(GL_TEXTURE_2D, &saved.tex);
		glGetBooleanv(GL_ALPHA_TEST, &saved.alphaTest);
		saved.offFill = glIsEnabled(GL_POLYGON_OFFSET_FILL);
		saved.offLine = glIsEnabled(GL_POLYGON_OFFSET_LINE);
		saved.offPoint = glIsEnabled(GL_POLYGON_OFFSET_POINT);
		glGetIntegerv(GL_DEPTH_FUNC, &saved.depthFunc);
		glGetIntegerv(GL_BLEND_SRC, &saved.blendSrc);
		glGetIntegerv(GL_BLEND_DST, &saved.blendDst);
		glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &saved.offFactor);
		glGetFloatv(GL_POLYGON_OFFSET_UNITS, &saved.offUnits);
		glGetFloatv(GL_CURRENT_COLOR, saved.colour);
		glGetIntegerv(GL_CURRENT_PROGRAM, &saved.program);
		glGetBooleanv(GL_COLOR_WRITEMASK, saved.colourMask);
		glGetIntegerv(GL_POLYGON_MODE, saved.polygonMode);
		glGetBooleanv(GL_LIGHTING, &saved.lighting);
		glGetIntegerv(GL_BLEND_EQUATION_RGB, &saved.blendEq);
		glGetIntegerv(GL_BLEND_SRC_ALPHA, &saved.blendSrcA);
		glGetIntegerv(GL_BLEND_DST_ALPHA, &saved.blendDstA);
		glGetIntegerv(GL_SHADE_MODEL, &saved.shadeModel);
		glUseProgram(0);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glDisable(GL_LIGHTING);
		glBlendEquation(GL_FUNC_ADD);
		glShadeModel(GL_SMOOTH);

		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDisable(GL_ALPHA_TEST);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_FALSE);
		glDisable(GL_CULL_FACE);
	}

	static void Set(GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); }

	void EndState() {
		Set(GL_DEPTH_TEST, saved.depthTest);
		glDepthMask(saved.depthMask);
		Set(GL_BLEND, saved.blend);
		Set(GL_CULL_FACE, saved.cull);
		Set(GL_TEXTURE_2D, saved.tex);
		Set(GL_ALPHA_TEST, saved.alphaTest);
		Set(GL_POLYGON_OFFSET_FILL, saved.offFill);
		Set(GL_POLYGON_OFFSET_LINE, saved.offLine);
		Set(GL_POLYGON_OFFSET_POINT, saved.offPoint);
		glDepthFunc(static_cast<GLenum>(saved.depthFunc));
		glBlendFuncSeparate(static_cast<GLenum>(saved.blendSrc), static_cast<GLenum>(saved.blendDst), static_cast<GLenum>(saved.blendSrcA),
		                    static_cast<GLenum>(saved.blendDstA));
		glBlendEquation(static_cast<GLenum>(saved.blendEq));
		glShadeModel(static_cast<GLenum>(saved.shadeModel));
		Set(GL_LIGHTING, saved.lighting);
		glPolygonMode(GL_FRONT, static_cast<GLenum>(saved.polygonMode[0]));
		glPolygonMode(GL_BACK, static_cast<GLenum>(saved.polygonMode[1]));
		glColorMask(saved.colourMask[0], saved.colourMask[1], saved.colourMask[2], saved.colourMask[3]);
		glUseProgram(static_cast<GLuint>(saved.program));
		glPolygonOffset(saved.offFactor, saved.offUnits);
		glColor4fv(saved.colour);
		glLineWidth(saved.lineWidth);
	}

	void DrawDecal(const DrawView& view, LuaNumber x, LuaNumber z, LuaNumber k) {
		auto height = [&view, this](LuaNumber px, LuaNumber pz) {   // the Lua's H(x, z): math.max(ground, 0) + LIFT
			const LuaNumber h = view.GroundHeight(px, pz);
			return std::max(h, 0.0f) + look.lift;
		};
		auto begin = [](OG::DecalPrim p) {
			glBegin(p == OG::DecalPrim::Strip ? GL_TRIANGLE_STRIP : (p == OG::DecalPrim::Quads ? GL_QUADS : GL_TRIANGLES));
		};
		auto vertex = [](LuaNumber vx, LuaNumber vy, LuaNumber vz) { glVertex3f(vx, vy, vz); };
		auto end = []() { glEnd(); };
		OG::EmitDecal(x, z, k, look, trig, height, begin, vertex, end);
	}

	struct Saved {
		GLboolean depthTest = GL_FALSE, depthMask = GL_TRUE, blend = GL_FALSE, cull = GL_FALSE, tex = GL_FALSE, alphaTest = GL_FALSE;
		GLboolean offFill = GL_FALSE, offLine = GL_FALSE, offPoint = GL_FALSE;
		GLint depthFunc = GL_LEQUAL, blendSrc = GL_SRC_ALPHA, blendDst = GL_ONE_MINUS_SRC_ALPHA;
		float offFactor = 0.0f, offUnits = 0.0f;
		float colour[4] = {1.0f, 1.0f, 1.0f, 1.0f};
		float lineWidth = 1.0f;
		GLint program = 0, polygonMode[2] = {GL_FILL, GL_FILL}, blendEq = GL_FUNC_ADD, blendSrcA = GL_ONE, blendDstA = GL_ZERO;
		GLint shadeModel = GL_SMOOTH;
		GLboolean colourMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE}, lighting = GL_FALSE;
	};

	OG::RallyLook look;
	const OG::Trig trig{EngCos, EngSin, math::PI};
	const OG::SegTrig segTrig{EngCos, EngSin, math::PI};
	struct WidgetView { bool set = false, hidden = false, held = false, force = false, classic = false, oldHues = false; };
	WidgetView view;
	static OrderLines* Self() { return static_cast<OrderLines*>(Registry::Get().Find(NAME)); }
	static int LSetView(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || !lua_istable(L, 1)) return 0;
		WidgetView v;
		v.set = true;
		lua_getfield(L, 1, "hidden"); v.hidden = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, 1, "held"); v.held = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, 1, "force"); v.force = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, 1, "style"); v.classic = lua_isstring(L, -1) && std::string(lua_tostring(L, -1)) == "classic"; lua_pop(L, 1);
		lua_getfield(L, 1, "hues"); v.oldHues = lua_isstring(L, -1) && std::string(lua_tostring(L, -1)) == "old"; lua_pop(L, 1);
		r->view = v;
		return 0;
	}
	bool optionsRead = false, classicOption = false, hideAll = false, forceAll = false;
	std::vector<int> units;
	std::vector<CommandView> cmds;
	std::vector<OG::Entry> entries;
	int loggedSegs = -1;
	std::unordered_map<int, std::string> lastKey;   // factory id -> its rally as last drawn (a change raises the flag)
	std::unordered_map<int, LuaNumber> risen;          // factory id -> drawn sim time of the last rise
	std::vector<OG::RallyOrder> orders;
	Saved saved;
	int loggedRallies = -1;
};

} // namespace

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(OrderLines, 7310, OrderLines)

} // namespace KT1
