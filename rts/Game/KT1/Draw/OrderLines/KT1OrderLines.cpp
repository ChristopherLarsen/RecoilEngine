/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: OrderLines (version 1), WORLDDRAW family (D12/D13). Its first part: the factory rally decal.
//
// Replaces:   the drawing of hud_rally.lua (DrawWorldPreUnit). The order lines, waypoints, acknowledgement marks, queue
//             feedback and ribbons follow (hud_orderlines, hud_queuefeedback, hud_orderribbons). Stand-down (game side): with
//             the system on, hud_rally's DrawWorldPreUnit returns at once while Spring.KT1.Enabled("OrderLines") is true;
//             the widget stays loaded for WG.hudRally (Get, Orders, Clear, the rally_clear action), which HUD widgets read.
// Switch:     mod option kt1_orderlines = 0 (default) / 1 / check, or the family's kt1_fam_worlddraw. Unsynced: draw only.
// Reads:      DrawView (UnitCapacity, Alive, Status, Feature, UnitRulesParam, GroundHeight) and FrameFacts (selection,
//             step and fraction). No Sim/ include.
// Draws:      WorldPreUnit: per selected factory with a rally (the rally gadget's rules params rally_n, rally_<i>_cmd, _t,
//             _x, _y, _z) a ground-draped white ring and flag at its last rally order (Core/OrderGeom/RallyDecal.h), with
//             the Lua's GL calls and state (depth test, no depth write, polygon offset -2 -2, no culling).
// Differs:    (1) the Lua also restarts the rise when an order is given to the factory (its UnitCommand) without changing
//             the rally; here the rise starts only when the drawn rally changes (no command events on the draw side yet).
//             (2) a factory's remembered rally is forgotten on the first drawn frame it is no longer alive (the Lua: on
//             UnitDestroyed). (3) the decal draws before every Lua DrawWorldPreUnit (gfx_vision at layer -60 drew under
//             it): the same place once D09's vision overlay is native (order 7300 < 7310).
// Not:        isFactory is not tested: only factories carry rally_n (ord_rally.lua publishes for factory defs only).
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D12)

#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GL/myGL.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "OrderLines";
constexpr double GAME_SPEED = 30.0;   // GAME_SPEED, steps a second (the Lua's sim time base)   // KT1 lint: allow frame-literal draw side, the Lua's Game.gameSpeed

namespace OG = Core::OrderGeom;

class OrderLines : public Rule, public DrawSystem {
public:
	// the last two: on by default (no), honours the check-mode contract (yes: it draws only)
	OrderLines() : Rule({NAME, 1, false, "hud_rally", false, true}) {}

	void Start() override { DrawPhases::Add(this); }

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::WorldPreUnit); }
	int Order() const override { return 7310; }   // DESIGN: WORLDDRAW, after the vision overlay's 7300
	bool Active() const override { return Enabled(); }
	void Resumed() override { lastKey.clear(); risen.clear(); }

	void Draw(const DrawContext& ctx) override { DrawRallies(ctx); }

private:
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

		const double now = (static_cast<double>(ctx.facts.Step()) + ctx.facts.StepFraction()) / GAME_SPEED;   // KT1 lint: allow double (the Lua's sim time)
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
			double k = 1.0;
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

		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDisable(GL_ALPHA_TEST);
		glDisable(GL_TEXTURE_2D);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_FALSE);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glEnable(GL_POLYGON_OFFSET_LINE);
		glEnable(GL_POLYGON_OFFSET_POINT);
		glPolygonOffset(-2.0f, -2.0f);   // DESIGN: the Lua's gl.PolygonOffset(-2, -2)
		glDisable(GL_CULL_FACE);
		glColor4f(1.0f, 1.0f, 1.0f, look.alpha);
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
		glBlendFunc(static_cast<GLenum>(saved.blendSrc), static_cast<GLenum>(saved.blendDst));
		glPolygonOffset(saved.offFactor, saved.offUnits);
		glColor4fv(saved.colour);
	}

	void DrawDecal(const DrawView& view, double x, double z, double k) {
		auto height = [&view, this](double px, double pz) {   // the Lua's H(x, z)
			const double h = view.GroundHeight(static_cast<float>(px), static_cast<float>(pz));   // KT1 lint: allow double (Lua number)
			return (h > 0.0 ? h : 0.0) + look.lift;
		};
		auto begin = [](OG::DecalPrim p) {
			glBegin(p == OG::DecalPrim::Strip ? GL_TRIANGLE_STRIP : (p == OG::DecalPrim::Quads ? GL_QUADS : GL_TRIANGLES));
		};
		auto vertex = [](double vx, double vy, double vz) { glVertex3f(static_cast<float>(vx), static_cast<float>(vy), static_cast<float>(vz)); };
		auto end = []() { glEnd(); };
		OG::EmitDecal(x, z, k, look, height, begin, vertex, end);
	}

	struct Saved {
		GLboolean depthTest = GL_FALSE, depthMask = GL_TRUE, blend = GL_FALSE, cull = GL_FALSE, tex = GL_FALSE, alphaTest = GL_FALSE;
		GLboolean offFill = GL_FALSE, offLine = GL_FALSE, offPoint = GL_FALSE;
		GLint depthFunc = GL_LEQUAL, blendSrc = GL_SRC_ALPHA, blendDst = GL_ONE_MINUS_SRC_ALPHA;
		float offFactor = 0.0f, offUnits = 0.0f;
		float colour[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	};

	OG::RallyLook look;
	std::unordered_map<int, std::string> lastKey;   // factory id -> its rally as last drawn (a change raises the flag)
	std::unordered_map<int, double> risen;          // factory id -> drawn sim time of the last rise
	std::vector<OG::RallyOrder> orders;
	Saved saved;
	int loggedRallies = -1;
};

} // namespace

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(OrderLines, 7310, OrderLines)

} // namespace KT1
