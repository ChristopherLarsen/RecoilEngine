/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: UnitBars (version 1). The in-world status bars and marks over units (UNITDRAW D11), ported from
// hud_bars.lua as the Lua has it (port, then correct). The rules are Core/IconLexicon/BarState (tested engine-free).
//
// Replaces:   the drawing of the widget hud_bars.lua. The HudBars panel (UI/HudMarks) is the host: its DrawScreen (layer -46, the
//             Lua's place among the HUD widgets) calls UnitBars::Draw, and its steps set the options.
// Switch:     mod option kt1_unitbars = 0 / 1 (default). Unsynced: draw only. No check mode (a draw system: pixel proof).
// Config:     data/kt1/unitbars.json (BarConfig in Core/IconLexicon/BarState.h has the keys, defaults and labels); per def
//             customParams hud_bar_size / hud_bar_height / hud_bar_offset (elmos, the blueprint LifeBar values)
// Reads:      DrawView and FrameFacts only; the HUD's choices and its effective selection from the HudBars panel (Options, Draw); the level-of-
//             detail factor from ZoomGates::DetailFactor(config.hide_sweep). No Sim/ include; no pointer kept.
// Draws:      from the HudBars panel (the Screen phase only keeps the frame's view and facts), in the Lua visible quad
//             order. Rectangle ranges and the engine font's countdowns are submitted at their positions in the widget's sequence.
// Timer:      KT1::UnitBars
// Doc:        game-build docs/engine/rules/unitbars.md

#include "Game/KT1/Host/UnitWork.h"
#include "BarInstance.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/DrawHost/IdBits.h"
#include "Game/KT1/Core/DrawHost/VisibleUnitOrder.h"
#include "Game/KT1/Core/IconLexicon/GhostBar.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/Common/InstanceBatch.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
#include "Rendering/Fonts/glFont.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1::UnitBars {

namespace CB = Core::UnitBars;

namespace {

constexpr const char* NAME = "UnitBars";
constexpr float GAME_FPS = ::GAME_SPEED;  // the widget's SELFD_FPS = Game.gameSpeed, steps a second
constexpr int MARKS_PER_UNIT = 16;         // DESIGN: instance room per unit (8 bar rectangles and the veterancy marks)
constexpr int GROWTH = 2;                  // DESIGN: the instance room at least doubles when a frame needs more
constexpr int ALL_TEAMS = -1;              // DESIGN: the engine's all-access team
constexpr int EXTRA_UNITS = 64;            // DESIGN: room for selected and hovered units past the cap
constexpr int FIRST_UNITS = 300;           // DESIGN: the first room with no cap; the batch grows past it
// gl.Text(..., "co") inside hud_bars' DrawScreen: the matrices are the Lua's, in pixels (no FONT_NORM)
constexpr int FONT_OPTIONS_PIXELS = FONT_NEAREST | FONT_CENTER | FONT_OUTLINE;
constexpr float OUTLINE_GREY = 0.15f;      // DESIGN (stock): gl.Text's dark outline colour
constexpr float OUTLINE_ALPHA = 0.8f;      // DESIGN (stock)
constexpr float HALF = 0.5f;               // DESIGN (stock CalcViewPortCoordinates): clip space to view px
constexpr float BAR_CLEAR = 2.0f;          // DESIGN (owner 2026-12-19): elmos between the model's drawn sphere and the bar

// the unit parameters read for every bar, each frame: made once, since the longer ones would each take memory at every read
namespace Param {
const std::string CMD_UPGRADING = "cmd_upgrading";
const std::string CMD_UPGRADE_PROGRESS = "cmd_upgrade_progress";
const std::string ECO_UPGRADE_STATE = "eco_upgrade_state";
const std::string ECO_UPGRADE_PROGRESS = "eco_upgrade_progress";
const std::string VET_LEVEL = "vet_level";
const std::string SELFD_FRAME = "selfd_frame";
const std::string SELFD_CANCEL_FRAME = "selfd_cancel_frame";
const std::string SHIELD_HEALTH = "shield_health";
const std::string SHIELD_UP = "shield_up";
const std::string SPC_FUEL = "spc_fuel";
const std::string SPC_SILO_PROGRESS = "spc_silo_progress";
} // namespace Param

CB::BarState state;
Core::UnitBars::BarOptions options;     // set by the HudBars panel; defaults: no HUD

int LDrawn(lua_State* L) {
	lua_pushnumber(L, state.drawn);
	return 1;
}

// Shown(unitID) -> whether that unit's health bar was drawn in the last drawn bar pass, and that pass's draw frame (RND-006 R9)
unsigned shownFrame = 0;
int LShown(lua_State* L) {
	const int id = luaL_checkint(L, 1);
	const auto& ids = state.healthShown;
	lua_pushboolean(L, std::find(ids.begin(), ids.end(), id) != ids.end());
	lua_pushnumber(L, shownFrame);
	return 2;
}

bool live = false;   // the GL side is set up and drawing; while false hud_bars draws itself
bool (*hostedDraw)(const std::vector<int>&) = nullptr;   // set while the system exists
int LLive(lua_State* L) {
	lua_pushboolean(L, live);
	return 1;
}

const char* const VS = R"(#version 330
layout (location = 0) in vec2 corner;
layout (location = 1) in vec4 rect;
layout (location = 2) in vec4 colour;
uniform vec2 viewSize;
out vec4 vColour;
void main() {
	vColour = colour;
	vec2 p = mix(rect.xy, rect.zw, corner * 0.5 + 0.5);
	gl_Position = vec4(p / viewSize * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* const FS = R"(#version 330
in vec4 vColour;
out vec4 frag;
void main() { frag = vColour; }
)";

// per def, read once: what the widget read of UnitDefs each frame
struct DefFacts {
	bool known = false;
	float size = 0.0f;             // customParams.hud_bar_size, elmos (PARITY:BAR-SIZE LifeBarSize); 0: the config's
	float height = 0.0f;           // customParams.hud_bar_height (LifeBarHeight)
	float offset = 0.0f;           // customParams.hud_bar_offset (LifeBarOffset)
	float shieldMax = 0.0f;        // customParams.shd_max_health
	float fuelCapacity = 0.0f;     // customParams.spc_fuel_capacity
	float modelHeight = 0.0f;      // the model's height, elmos (a ghost's bar clearance)
	bool noModel = false;          // no model to draw: a bar there would float over nothing (parity: bars only on drawn units)
	bool hideBars = false;         // customParams.hud_hide_bars (recheck 02-007: this unit never shows a life bar)
};

// Lua tonumber(s): the whole string a number (spaces around it allowed), else false and `out` untouched
bool ParseNumber(std::string_view s, float& out) {
	const std::string text(s);
	char* end = nullptr;
	const float v = std::strtof(text.c_str(), &end);
	if (end == text.c_str()) return false;
	while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r') ++end;
	if (*end != '\0' || !std::isfinite(v)) return false;
	out = v;
	return true;
}

class UnitBarsDraw : public Rule, public DrawSystem {
public:
	// on by default (D11 proven: L12633)
	UnitBarsDraw() : Rule({NAME, 1, false, "LuaUI/Widgets/hud_bars.lua", true, false})   {}

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}
	void Start() override {
		self = this;
		hostedDraw = [](const std::vector<int>& units) {
			return self != nullptr && self->DrawHosted(units);
		};
		DrawPhases::Add(this);
	}
	~UnitBarsDraw() override {
		if (self == this) { self = nullptr; hostedDraw = nullptr; }
	}
	void PushLua(lua_State* L) override {
		if (CLuaHandle::GetHandleSynced(L)) return;
		const luaL_Reg calls[] = {{"Drawn", LDrawn}, {"Live", LLive}, {"Shown", LShown}};
		for (const luaL_Reg& call: calls) {
			lua_pushstring(L, call.name);
			lua_pushcfunction(L, call.func);
			lua_rawset(L, -3);
		}
	}

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Screen); }
	int Order() const override { return 0; }
	bool Active() const override { return Enabled(); }
	void Resumed() override { batch.Instances().MarkAll(); }

	// the Screen phase (before every widget's DrawScreen): keeps this frame's view and facts for hud_bars' call
	void Draw(const DrawContext& ctx) override {
		frameView = &ctx.view;
		frameFacts = &ctx.facts;
		frameStamp = globalRendering->drawFrame;
	}

	// from the HudBars panel's DrawScreen; false: not drawn
	bool DrawHosted(const std::vector<int>& units) {
		// only this frame's facts (the Screen phase ran this frame), and once a frame: a second call is the widget's to draw
		if (!Enabled() || frameView == nullptr || frameFacts == nullptr || frameStamp != globalRendering->drawFrame) return false;
		if (drewStamp == frameStamp) return false;
		drewStamp = frameStamp;
		const DrawContext ctx{DrawPhase::Screen, *frameView, *frameFacts};
		static const unsigned TIMER = hashString((std::string("KT1::") + NAME).c_str());
		const ScopedTimer timer(TIMER);
		return DrawBars(ctx, units);
	}

	bool DrawBars(const DrawContext& ctx, const std::vector<int>& units) {
		if (!InitGL(ctx.view)) return false;
		Collect(ctx, units);
		Upload();
		if (!batch.Valid()) return false;
		const CameraFacts& cam = ctx.facts.Camera();
		const bool drawText = !state.texts.empty() && font != nullptr && cam.viewW > 0 && cam.viewH > 0;
		if (drawText) font->SetOutlineColor(OUTLINE_GREY, OUTLINE_GREY, OUTLINE_GREY, OUTLINE_ALPHA);
		batch.DrawInterleaved([&](auto drawRange) {
			CB::DrawInOrder(state, [&](int first, int count) {
				using namespace GL::State;
				auto gl = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_FALSE),
				                       DepthMask(GL_FALSE), Culling(GL_FALSE));
				shader->Enable();
				shader->SetUniform("viewSize", static_cast<float>(cam.viewW), static_cast<float>(cam.viewH));
				drawRange(first, count);
				shader->Disable();
			}, [&](const CB::BarText& t) {
				if (drawText) DrawText(t);
			});
		});
		return true;
	}

	void Kill() override {
		frameView = nullptr;
		frameFacts = nullptr;
		batch.Kill();
		if (shader != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", NAME);
		shader = nullptr;
		failed = false;
		live = false;
		used = 0;
		capacity = 0;
		defs.clear();
		state.Begin();
	}
	// the buffer size and the per-def values come from the config: built again at the next draw
	void ConfigReloaded() override { Kill(); }

private:
	bool InitGL(const DrawView& view) {
		if (batch.Valid()) return true;
		if (failed) return false;
		failed = true;
		shader = shaderHandler->CreateProgramObject("[KT1]", NAME);
		shader->AttachShaderObject(shaderHandler->CreateShaderObject(VS, "", GL_VERTEX_SHADER));
		shader->AttachShaderObject(shaderHandler->CreateShaderObject(FS, "", GL_FRAGMENT_SHADER));
		shader->Link();
		if (!shader->IsValid()) {
			LOG_L(L_WARNING, "[KT1] %s shader: %s", NAME, shader->GetLog().c_str());
			return false;
		}
		const int units = (config.max_bars > 0) ? config.max_bars : FIRST_UNITS;
		capacity = (units + EXTRA_UNITS) * MARKS_PER_UNIT;
		InstanceBatch<BarInstance>::Config c;
		c.name = "KT1UnitBars";
		c.idCapacity = capacity;
		if (!InitBatch(c)) return false;
		state.Init(units);
		ReadDefs(view);
		failed = false;
		live = true;
		return true;
	}

	void ReadDefs(const DrawView& view) {
		const int n = view.UnitDefCount();
		defs.assign(static_cast<size_t>(n) + 1, DefFacts{});
		for (int id = 1; id <= n; ++id) {
			UnitDefView info;
			if (!view.UnitDefInfo(id, info)) continue;
			DefFacts& d = defs[id];
			d.known = true;
			const float height = view.UnitDefModelHeight(id);
			std::string_view s;
			if (view.UnitDefParam(id, "hud_bar_size", s)) ParseNumber(s, d.size);
			if (view.UnitDefParam(id, "hud_bar_height", s)) ParseNumber(s, d.height);
			if (view.UnitDefParam(id, "hud_bar_offset", s)) ParseNumber(s, d.offset);
			if (view.UnitDefParam(id, "shd_max_health", s)) ParseNumber(s, d.shieldMax);
			if (view.UnitDefParam(id, "spc_fuel_capacity", s)) ParseNumber(s, d.fuelCapacity);
			d.hideBars = view.UnitDefParam(id, "hud_hide_bars", s) && s == "1";
			d.noModel = info.modelName.empty() || !(height > 0.0f);
			d.modelHeight = height;
		}
	}

	const DefFacts* DefOf(int defId) const {
		return (defId > 0 && static_cast<size_t>(defId) < defs.size() && defs[defId].known) ? &defs[defId] : nullptr;
	}

	// Lua CamZoom: the camera state's dist, else the camera's height above the ground
	float CameraZoom(const DrawContext& ctx) const {
		if (ctx.facts.ZoomDist() >= 0.0f) return ctx.facts.ZoomDist();
		const float3& p = ctx.facts.Camera().pos;
		return p.y - std::max(ctx.view.GroundHeight(p.x, p.z), 0.0f);
	}

	// hud_select appends inspected allies and enemies to the HUD selection. Both visibility and cap
	// decisions use this snapshot, even after the pointer has moved away from the inspected unit.
	void ReadSelection(const std::vector<int>& units, int unitCapacity) {
		if (selected.Capacity() != unitCapacity) selected.Init(unitCapacity);
		else selected.Clear();
		for (const int u: units) if (u >= 0 && u < unitCapacity) selected.Set(u);
	}

	// KT1 hot
	void Collect(const DrawContext& ctx, const std::vector<int>& units) {
		state.Begin();
		shownFrame = frameStamp;
		const bool hoverOnly = !options.bars;   // port 18-045: with bars off the unit under the pointer still shows its own
		Core::IconLexicon::HudOptions shownOptions = options;
		shownOptions.bars = true;
		const float zoom = CameraZoom(ctx), detail = ZoomGates::DetailFactor(config.hide_sweep);
		if (!CB::BarsShown(config, shownOptions, zoom, detail)) return;
		const bool showCountdown = CB::CountdownShown(config, zoom, detail);
		const DrawView& view = ctx.view;
		const FrameFacts& facts = ctx.facts;
		const ViewerView viewer = view.Viewer();
		const PointerFacts& pointer = facts.Pointer();
		const int hovered = (pointer.hit.kind == RayHit::Unit) ? pointer.hit.unitId : -1;
		if (hoverOnly && hovered < 0) return;
		const CameraFacts& cam = facts.Camera();
		const float step = static_cast<float>(facts.Step());
		// PARITY:BAR-FUEL the original's blink runs on its 10 Hz sim ticks, the drawn frame's fraction included
		constexpr double ORIGINAL_TICK_S = 0.1;   // PARITY:BAR-FUEL the original's sim tick, seconds
		const double ticks = (static_cast<double>(facts.Step()) + facts.StepFraction()) /
		                     static_cast<double>(std::max(1, Core::Rate::Every(ORIGINAL_TICK_S)));
		const bool lit = CB::FuelBlinkLit(config, ticks);
		ReadSelection(units, view.UnitCapacity());
		view.ReadVisibleUnitsInQuadOrder(viewer.fullView ? ALL_TEAMS : viewer.allyTeam, viewer.fullView, visibleUnits);
		CB::VisitUntilCap(state, config, visibleUnits.Ids(), hovered, [&](int id) { return selected.Test(id); },
		                  [&](CB::BarUnitFacts& u) {
			const int id = u.id;
			if (hoverOnly && !u.hovered) return;
			UnitStatus st;
			if (!view.Status(id, st)) return;
			u.allied = st.readAsAlly;
			u.mine = viewer.fullView || st.team == viewer.team || HudUnits::Commands(st.team);   // also a common or a handed-over army
			u.seen = u.allied || st.inLos;   // R4: in sight now, never radar or fog
			if (!st.hasHealth || !(st.maxHealth > 0.0f)) return;
			{
				ObjectDrawState draw;
				if (!view.UnitDrawState(id, draw)) return;
				if (draw.noDraw || draw.drawMask == 0) return;   // the draw pass skips this unit: no bar over nothing
				if (view.Carried(id) && !options.ShowsAttachment(draw.inVoid)) return;
			}
			u.health = st.health;
			u.maxHealth = st.maxHealth;
			float v = 0.0f;
			// An enhancement or a structure upgrade is work on the unit doing it (the original's SetWorkProgress); a unit
			// being built shows its health row only (PARITY:BAR-ROW).
			float upgrade = -1.0f;
			if (view.UnitRulesParam(id, Param::CMD_UPGRADING, v) && v == 1.0f)
				upgrade = view.UnitRulesParam(id, Param::CMD_UPGRADE_PROGRESS, v) ? v : 0.0f;
			else if (u.allied && view.UnitRulesParam(id, Param::ECO_UPGRADE_STATE, v) && v == 2.0f)   // DESIGN: active structure upgrade
				upgrade = view.UnitRulesParam(id, Param::ECO_UPGRADE_PROGRESS, v) ? v : 0.0f;
			u.veterancy = view.UnitRulesParam(id, Param::VET_LEVEL, v) ? static_cast<int>(v) : 0;
			if (u.allied && showCountdown) {   // PARITY:SELFD-TEXT hidden when zoomed far out
				if (view.UnitRulesParam(id, Param::SELFD_FRAME, v) && v > 0.0f)
					u.selfDestructSeconds = std::max(0.0f, (v - step) / GAME_FPS);
				else if (view.UnitRulesParam(id, Param::SELFD_CANCEL_FRAME, v) && v > 0.0f)
					u.selfDestructCancelAge = std::max(0.0f, (step - v) / GAME_FPS);
			}
			const DefFacts* d = DefOf(st.defId);
			if (d != nullptr && d->noModel) return;
			if (d != nullptr && d->hideBars) return;   // recheck 02-007: a def that hides its bars
			// UI5c: an ally or an enemy shows its health only (Core ExtraRows), so the rest is not read
			if (u.mine && d != nullptr && d->shieldMax > 0.0f && view.UnitRulesParam(id, Param::SHIELD_HEALTH, v)) {
				u.hasShield = true;
				float upV = 0.0f;
				u.shieldUp = view.UnitRulesParam(id, Param::SHIELD_UP, upV) && upV == 1.0f;
				u.shield = u.shieldUp ? std::max(0.0f, std::min(1.0f, v / d->shieldMax)) : 0.0f;
			}
			if (u.mine && d != nullptr && d->fuelCapacity > 0.0f) {   // hud.Fuel(u)
				const bool known = view.UnitRulesParam(id, Param::SPC_FUEL, v);
				CB::ReadFuel(u, d->fuelCapacity, known, v, lit);
			}
			if (u.mine && view.UnitRulesParam(id, Param::SPC_SILO_PROGRESS, v) && v > 0.0f && v < 1.0f) u.work = v;
			else if (u.mine && UnitWorkProgress(id, v)) u.work = v;
			else if (u.mine && upgrade >= 0.0f) u.work = upgrade;
			if (u.mine && view.FireClock(id, v)) { u.reloading = true; u.reload = v; }   // PARITY:06-018
			// PARITY:BAR-SIZE the drawn position dropped by (def offset + ui offset) along the camera's up axis, then
			// projected; the size is world units at that depth
			if (d != nullptr) { u.barSize = d->size; u.barHeight = d->height; }
			float drop = ((d != nullptr) ? d->offset : 0.0f) + config.offset;
			// DESIGN (owner 2026-12-19, over PARITY:BAR-SIZE): a bar never covers its unit. It drops at least to just under
			// the model's drawn bounding sphere (seen along the view), so the bar's top edge clears the model.
			UnitView shape;
			if (view.Unit(id, shape)) {
				const float3 mid = st.drawPos + (shape.drawMidPos - shape.drawPos);
				const float half = HALF * ((d != nullptr && d->height > 0.0f) ? d->height : config.height);
				const float under = shape.drawRadius + half + BAR_CLEAR - (mid - st.drawPos).dot(cam.up);
				drop = std::max(drop, under);
			}
			const float3 at = st.drawPos - cam.up * drop;
			Project(cam, at, u.screen);
			float side[3];
			Project(cam, at + cam.right, side);   // one elmo along the view's x axis
			u.pxPerElmo = std::hypot(side[0] - u.screen[0], side[1] - u.screen[1]);
			u.viewHeight = static_cast<float>(cam.viewH);
			if (const float below = Icons::Below(id); below > 0.0f) {
				float centre[3];
				Project(cam, st.drawPos, centre);
				u.iconFoot = centre[1] - below;
			}
			CB::AddUnitBars(state, config, options, u);
		});
		if (!viewer.fullView) CollectGhosts(ctx, viewer.allyTeam, hovered, hoverOnly);
	}

	// PARITY: structure ghosts (enemy structures remembered under fog) show their life bar and build fraction as last seen.
	// Only the army's intel memory is read for the values (Core GhostBarOf), never the live unit: no info leak. The live
	// unit is read only to know whether the viewer sees it now (then its live bar above draws instead).
	void CollectGhosts(const DrawContext& ctx, int allyTeam, int hovered, bool hoverOnly) {
		const auto* records = IntelMemoryApi::Records(allyTeam);
		if (records == nullptr) return;
		const DrawView& view = ctx.view;
		const CameraFacts& cam = ctx.facts.Camera();
		for (const auto& [id, record] : *records) {
			CB::BarUnitFacts u;
			u.id = id;
			u.hovered = id == hovered;
			u.selected = false;   // a ghost is never in the selection
			if (hoverOnly && !u.hovered) continue;
			if (!CB::UnderCap(state, config, u)) continue;
			UnitStatus st;
			const bool exists = !record.dead && view.Status(id, st);
			if (exists && st.readAsAlly) continue;   // given to the viewer's side since: its own bar draws
			const CB::GhostBar ghost = CB::GhostBarOf(record, exists && st.inLos);
			if (!ghost.show) continue;
			const DefFacts* d = DefOf(record.def);
			if (d == nullptr || d->noModel || d->hideBars) continue;
			u.seen = true;
			u.health = ghost.health;
			u.maxHealth = ghost.maxHealth;
			u.ghostBuild = ghost.build;
			u.barSize = d->size;
			u.barHeight = d->height;
			// DESIGN: no drawn sphere for a ghost; the def's model height stands in for it (half above the base as the
			// sphere's middle, half as its radius), so the bar clears the ghost as the live bar clears its unit
			const float3 base(record.x, view.GroundHeight(record.x, record.z), record.z);
			const float radius = HALF * d->modelHeight;
			const float half = HALF * (d->height > 0.0f ? d->height : config.height);
			const float under = radius + half + BAR_CLEAR - (float3(0.0f, radius, 0.0f)).dot(cam.up);
			const float drop = std::max(d->offset + config.offset, under);
			const float3 at = base - cam.up * drop;
			const float4 clip = cam.viewProj * float4(at, 1.0f);
			if (!(clip.w > 0.0f)) continue;   // behind the camera
			Project(cam, at, u.screen);
			float side[3];
			Project(cam, at + cam.right, side);
			u.pxPerElmo = std::hypot(side[0] - u.screen[0], side[1] - u.screen[1]);
			u.viewHeight = static_cast<float>(cam.viewH);
			// off screen (the live bars' units are culled by the visible quads): a bar's width as margin
			const float margin = u.pxPerElmo * (d->size > 0.0f ? d->size : config.width);
			if (u.screen[0] < -margin || u.screen[0] > cam.viewW + margin || u.screen[1] < -margin || u.screen[1] > cam.viewH + margin)
				continue;
			CB::AddUnitBars(state, config, options, u);
		}
	}

	// Spring.WorldToScreenCoords (CCamera::CalcViewPortCoordinates)
	static void Project(const CameraFacts& cam, const float3& p, float (&out)[3]) {
		const float4 clip = cam.viewProj * float4(p, 1.0f);
		const float w = clip.w;
		out[0] = static_cast<float>(cam.viewW) * (clip.x / w + 1.0f) * HALF;
		out[1] = static_cast<float>(cam.viewH) * (clip.y / w + 1.0f) * HALF;
		out[2] = (clip.z / w + 1.0f) * HALF;
	}

	// the frame's rectangles into slots 0..n-1 in order; the tail removed from the top down so the order stays
	void Upload() {
		InstanceStore<BarInstance>& store = batch.Instances();
		const int want = static_cast<int>(state.instances.size());
		if (want > capacity) Grow(want);
		const int n = std::min(want, capacity);
		for (int i = 0; i < n; ++i) store.Set(i, state.instances[i]);
		for (int i = used - 1; i >= n; --i) store.Remove(i);
		used = n;
	}

	// DESIGN: the instance layout, the shader's locations 1 (rectangle) and 2 (colour)
	bool InitBatch(const InstanceBatch<BarInstance>::Config& c) {
		return batch.Init(c, {{1, 4, false, offsetof(BarInstance, rect)}, {2, 4, false, offsetof(BarInstance, colour)}});   // DESIGN: shader locations 1 and 2, 4 floats each
	}

	// selected and hovered units go past the cap (Lua: no limit for them): the batch is set up again with room for this
	// frame, at least doubled; this frame's rectangles then go into it from slot 0
	void Grow(int want) {
		const int room = std::max(want, capacity * GROWTH);
		batch.Kill();
		used = 0;
		InstanceBatch<BarInstance>::Config c;
		c.name = "KT1UnitBars";
		c.idCapacity = room;
		capacity = InitBatch(c) ? room : 0;
		if (capacity == 0) {
			failed = true;
			live = false;
		}
	}

	static void DrawText(const CB::BarText& t) {
		font->SetTextColor(t.colour[0], t.colour[1], t.colour[2], t.colour[3]);
		font->glPrint(t.x, t.y, t.size, FONT_OPTIONS_PIXELS, t.cancelled ? std::string("Cancelled") : "Self-destruct " + std::to_string(t.seconds));
	}

	CB::BarConfig config;
	std::vector<DefFacts> defs;
	VisibleUnitOrder visibleUnits;
	IdBits selected;
	InstanceBatch<BarInstance> batch;
	Shader::IProgramObject* shader = nullptr;
	int capacity = 0;
	int used = 0;
	bool failed = false;
	const DrawView* frameView = nullptr;     // this frame's, from the Screen phase
	const FrameFacts* frameFacts = nullptr;
	unsigned frameStamp = 0, drewStamp = 0;   // globalRendering->drawFrame of the Screen phase and of the last hosted draw
	static inline UnitBarsDraw* self = nullptr;   // for hud_bars' Draw call
};

} // namespace

const CB::BarState& State() { return state; }
Core::UnitBars::BarOptions& Options() { return options; }
bool Draw(const std::vector<int>& selected) { return hostedDraw != nullptr && hostedDraw(selected); }

} // namespace KT1::UnitBars

namespace KT1 {
// ORDER: UNITDRAW.spec.json unitbars 7200
KT1_REGISTER_SYSTEM(UnitBars, 7200, UnitBars::UnitBarsDraw)
} // namespace KT1
