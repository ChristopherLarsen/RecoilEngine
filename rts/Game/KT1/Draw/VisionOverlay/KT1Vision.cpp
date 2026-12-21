/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: Vision (version 1), WORLDDRAW family (D09). Its first part: the jammer range ring.
//
// Replaces:   the drawing of gfx_jammer_ring.lua (the vision overlay itself and the minimap palette follow). Stand-down
//             (game side): with the system on the widget returns early while Spring.KT1.Enabled("Vision") is true, so one
//             capture run draws the same held frame off, then on (the 0 px proof).
// Switch:     mod option kt1_vision = 0 / 1 (default) / check, or the family's kt1_fam_worlddraw. Unsynced: draw only.
// Reads:      DrawView (Status, UnitDefInfo, UnitDefParam) and FrameFacts (selection, step and fraction). No Sim/ include.
// Draws:      WorldPreUnit: per selected jammer a ground-draped line loop at its jamming radius, and while on a ripple
//             running outward (Core/Vision/JammerRing.h), with the GL calls and state of the Lua's gl.DrawGroundCircle.
// Hook:       the layer-121 widget calls DrawJammerRings with its current Reduce motion setting. Older widgets use the phase fallback.
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D09)

#include <string>
#include <string_view>
#include <vector>

#include "VisionMotion.h"

#include "Game/KT1/Core/Vision/JammerRing.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "Rendering/GL/glExtra.h"
#include "Rendering/GL/myGL.h"
#include "System/Log/ILog.h"
#include "Rendering/GL/SubState.h"
#include "System/Color.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "Vision";
constexpr float GAME_SPEED = 30.0f;   // GAME_SPEED, steps a second (the Lua's Game.gameSpeed)   // KT1 lint: allow frame-literal draw side, the Lua's Game.gameSpeed

namespace JR = Core::Vision;

class Vision : public Rule, public DrawSystem {
public:
	// the last two: on by default (yes: draw proof HOLDS 2026-11-30), honours the check-mode contract (yes: it draws only)
	Vision() : Rule({NAME, 1, false, "gfx_jammer_ring", true, true}) {}

	void Start() override { DrawPhases::Add(this); }

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::WorldPreUnit); }
	int Order() const override { return 7300; }   // DESIGN: WORLDDRAW, after UNITDRAW's 7200
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	void Resumed() override { radiusOf.clear(); }

	void Draw(const DrawContext& ctx) override {
		drawView = &ctx.view;
		if (!widgetDraw) DrawJammerRings(ctx, VisionOverlay::ReducedMotion());
	}
	void Kill() override { drawView = nullptr; widgetDraw = false; }

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "UseWidgetDraw", LUseWidgetDraw);
		LuaPushRawNamedCFunc(L, "DrawJammerRings", LDrawJammerRings);
	}

private:
	static Vision* Self() { return static_cast<Vision*>(Registry::Get().Find(NAME)); }
	static int LUseWidgetDraw(lua_State* L) {
		auto* r = Self();
		if (r && !CLuaHandle::GetHandleSynced(L)) r->widgetDraw = lua_toboolean(L, 1);
		return 0;
	}
	static int LDrawJammerRings(lua_State* L) {
		auto* r = Self();
		if (!r || !r->widgetDraw || !r->Active() || !r->drawView || CLuaHandle::GetHandleSynced(L) || !LuaOpenGL::IsDrawingEnabled(L)) return 0;
		r->DrawJammerRings({DrawPhase::WorldPreUnit, *r->drawView, DrawPhases::Facts()}, lua_toboolean(L, 1));
		lua_pushinteger(L, r->loggedRings);
		return 1;
	}

	struct Ring { float3 pos; float radius; bool on; };

	// the def's ring radius, looked up once per def (U.JamRadius); 0: none
	float Radius(const DrawView& view, int defId) {
		if (defId < 0) return 0.0f;
		if (static_cast<size_t>(defId) >= radiusOf.size()) radiusOf.resize(defId + 1, -1.0f);
		float& r = radiusOf[defId];
		if (r < 0.0f) {
			UnitDefView def;
			std::string_view param;
			float spc = 0.0f;
			if (view.UnitDefParam(defId, "spc_jam_radius", param)) {
				try { spc = std::stof(std::string(param)); } catch (...) { spc = 0.0f; }   // tonumber: a bad value is none
			}
			if (view.UnitDefParam(defId, "spc_jam_enhancement", param)) spc = 0.0f;   // an upgrade's jammer: the input view draws its live ring
			r = JR::JamRadius(spc, view.UnitDefInfo(defId, def) ? def.jammerRadius : 0.0f, look);
		}
		return r;
	}

	// KT1 hot
	void DrawJammerRings(const DrawContext& ctx, bool reduceMotion) {
		rings.clear();
		for (const int id : ctx.facts.Selected()) {
			UnitStatus s;
			if (!ctx.view.Status(id, s)) continue;
			const float r = Radius(ctx.view, s.defId);
			if (r > 0.0f) rings.push_back({s.pos, r, s.active});
		}
		if (static_cast<int>(rings.size()) != loggedRings) {   // proof subject (lf_proof draw): rings drawn, on change only
			loggedRings = static_cast<int>(rings.size());
			LOG("[KT1VIS] rings %d", loggedRings);
		}
		int ripples = 0;
		if (!reduceMotion) {
			for (const Ring& ring : rings) if (ring.on) ++ripples;
		}
		if (loggedRipples != ripples || loggedHosted != widgetDraw || loggedSubjectRings != loggedRings) {
			loggedRipples = ripples;
			loggedHosted = widgetDraw;
			loggedSubjectRings = loggedRings;
			LOG("[KT1VIS] native %s rings %d ripples %d", widgetDraw ? "widget" : "phase", loggedRings, ripples);
		}
		if (rings.empty()) return;

		const float phase = JR::RipplePhase(ctx.facts.Step(), ctx.facts.StepFraction(), GAME_SPEED, look);
		using namespace GL::State;
		// the Lua's world draw state (LuaOpenGL::ResetGLState): blending, no depth test
		auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_FALSE),
		                          DepthMask(GL_FALSE));
		for (const Ring& g : rings) {
			glLineWidth(look.ringWidth);
			glSurfaceCircleLua(g.pos, g.radius, Colour(JR::RingAlpha(g.on, look)), look.ringSegments);
			const JR::Ripple rp = JR::RippleOf(g.radius, g.on, reduceMotion, phase, look);
			if (rp.alpha > 0.0f) {
				glLineWidth(look.rippleWidth);
				glSurfaceCircleLua(g.pos, rp.radius, Colour(rp.alpha), look.rippleSegments);
			}
		}
		glLineWidth(1.0f);
	}

	SColor Colour(float alpha) const {
		const float c[4] = {look.rgb[0], look.rgb[1], look.rgb[2], alpha};
		return SColor(c);
	}

	JR::JammerRingLook look;
	std::vector<float> radiusOf;   // [defId] elmos; -1 not yet looked up
	std::vector<Ring> rings;
	int loggedRings = -1;
	int loggedSubjectRings = -1;
	int loggedRipples = -1;
	bool loggedHosted = false;
	const DrawView* drawView = nullptr;
	bool widgetDraw = false;
};

} // namespace

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(Vision, 7300, Vision)

} // namespace KT1
