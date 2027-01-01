/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: MinimapUnits (version 1). The minimap's unit layer uses world icons at the player's
// icon scale. Radar contacts use the viewer's reported position.
//
// Replaces:   the drawing of LuaUI/Widgets/icon_minimap.lua (WG.iconMinimap.SetEnabled and Enabled become
//             Spring.KT1.MinimapUnits.SetShown and Shown). Stand-down (game side): KT1.StandDown.
// Switch:     mod option kt1_minimapunits = 0 (default) / 1 / check, family kt1_fam_unitdraw. Unsynced: draw only.
//             It draws from the icon set: with the system Icons off, it draws nothing and the engine's icons stay.
// Config:     the icon set's, data/kt1/icons.json (shared sizes and minimap.refresh_hz)
// Reads:      DrawView; the icon set's creation order, classes and HUD options (Draw/StrategicIcons/IconSet.h)
// Writes:     this session's SupComMiniMapUnitIcons (0 while it draws) and MiniMapRefreshRate (refresh_hz, or mod
//             option mm_rate; 0: the engine's choice); both given back when the game ends
// Draws:      MiniMap, made anew each time the engine redraws the minimap: before the Lua DrawInMiniMap, or, while a
//             widget hosts it (SetHosted), at that widget's own call of Draw(), so that Lua drawing under the unit layer
//             stays under it (a gadget's contact markers, the fog widgets)
// Lua:        Spring.KT1.MinimapUnits.SetShown(on), Shown(), Count(), SetHosted(on), Draw() (in DrawInMiniMap),
//             Instances() (a dev dump: this draw frame's instances in draw order, or nothing if it painted none)
// Check:      the GPU buffer is read back each draw and the differing instances counted
// Timer:      KT1::MinimapUnits
// Doc:        game-build docs/engine/rules/iconlexicon.md

#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

#include "MinimapLayer.h"
#include "MinimapPainter.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/UI/MiniMap.h"
#include "Game/UI/SupComMiniMapZoom.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "Rendering/GlobalRendering.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"
#include "System/float3.h"

namespace KT1 {
namespace {

namespace IL = Core::IconLexicon;

constexpr const char* NAME = "MinimapUnits";
constexpr const char* ENGINE_ICONS = "SupComMiniMapUnitIcons";
constexpr const char* REFRESH = "MiniMapRefreshRate";

class MinimapUnitsRule;
MinimapUnitsRule* current = nullptr;
bool shownByLua = true;
bool hostedByLua = false;

class MinimapUnitsRule : public Rule, public DrawSystem {
public:
	// the last two: on by default (no), honours the check-mode contract (yes)
	MinimapUnitsRule() : Rule({NAME, 1, false, "LuaUI/Widgets/icon_minimap.lua", false, true}) {}
	~MinimapUnitsRule() override {
		current = nullptr;
		shownByLua = true;
		hostedByLua = false;
	}

	// Rule
	void Start() override {
		current = this;
		DrawPhases::Add(this);
	}
	void PushLua(lua_State* L) override;

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::MiniMap); }
	int Order() const override { return 0; }
	bool Active() const override { return Enabled(); }

	void Draw(const DrawContext& ctx) override {
		waiting = nullptr;
		SetRefresh();   // from the first draw, shown or not (icon_minimap sets it when it loads)
		const IL::HudOptions& options = Icons::Options();
		const bool wanted = Icons::Running() && shownByLua && !options.hidden && !options.minimapHidden;
		if (!wanted || ctx.miniMapW <= 0 || ctx.miniMapH <= 0 || !InitGL()) {
			EngineIcons(true);
			return;
		}
		view.w = static_cast<float>(ctx.miniMapW);
		view.h = static_cast<float>(ctx.miniMapH);
		float cx = 0.5f, cy = 0.5f;
		SupComMiniMapZoom::Unzoom(cx, cy);
		view.SetMap(float3::maxxpos + 1.0f, float3::maxzpos + 1.0f, minimap->GetRotationOption(),
		            SupComMiniMapZoom::Zoom(), cx, cy);
		waiting = &ctx.view;
		if (!hostedByLua) Paint();
		EngineIcons(false);
	}

	// the layer of this minimap redraw, once: from the phase, or from the hosting widget's call-in after it
	void Paint() {
		if (waiting == nullptr || !Enabled()) return;
		Build(*waiting, DrawPhases::Facts());
		waiting = nullptr;
		painter.Draw(state, view, SwitchMode() == Mode::Check);
		paintedFrame = globalRendering->drawFrame;
	}

	bool PaintedThisFrame() const { return Enabled() && paintedFrame == globalRendering->drawFrame; }

	void Kill() override {
		if (SwitchMode() == Mode::Check && painter.Stats().draws > 0)
			LOG("[KT1] %s: %i draws, %i GPU differences", NAME, painter.Stats().draws, painter.Stats().differences);
		EngineIcons(true);
		if (rateSet) configHandler->Set(REFRESH, rateWas, true);
		rateSet = false;
		painter.Kill();
		failed = false;
		waiting = nullptr;
	}

	const IL::MinimapState& State() const { return state; }
	const IL::MinimapView& View() const { return view; }

private:
	// built at the first draw; a failure is logged once
	bool InitGL() {
		if (painter.Valid()) return true;
		if (failed) return false;
		const IL::IconConfig& config = Icons::Config();
		failed = !painter.Init(config);
		if (failed) {
			LOG_L(L_WARNING, "[KT1] %s off: %s", NAME, painter.Why().c_str());
			return false;
		}
		const int units = config.view.max_instances;
		state.Init(units);
		facts.reserve(units);
		return true;
	}

	// KT1 hot
	void Build(const DrawView& from, const FrameFacts& frame) {
		const ViewerView who = from.Viewer();
		paints.resize(from.TeamCount());
		for (int team = 0; team < static_cast<int>(paints.size()); ++team)
			paints[team] = Icons::TeamPaint(from, who, team, true);
		facts.clear();
		IL::IconUnitFacts unit;
		for (const int id : from.UnitIds()) {
			if (!Icons::ReadUnit(from, who, id, unit)) continue;
			unit.selected = frame.IsSelected(id);
			facts.push_back(unit);
		}
		Icons::ReadGone(from, who, facts);
		IL::BuildMinimap(state, Icons::Config(), Icons::Set(), facts, Icons::Classes(), paints, Icons::Options().iconScale);
	}

	// the engine's own minimap icons: transparent quads while this layer draws, so their pass is skipped
	void EngineIcons(bool on) {
		if (on == engineIcons) return;
		engineIcons = on;
		configHandler->Set(ENGINE_ICONS, on ? 1 : 0, true);   // true: this session only, never saved
	}

	// the minimap's redraw rate, once: the owner accepts a few frames a second (2026-11-21, presentation only)
	void SetRefresh() {
		if (rateRead) return;
		rateRead = true;
		int rate = Icons::Config().minimap.refresh_hz;
		const auto& options = CGameSetup::GetModOptions();
		const auto it = options.find("mm_rate");
		if (it != options.end()) {
			const char* text = it->second.c_str();
			char* end = nullptr;
			const double value = std::strtod(text, &end);
			if (end != text && *end == '\0') rate = static_cast<int>(value);   // not a number: the config's (icon_minimap)
		}
		if (rate <= 0) return;
		rateWas = configHandler->GetIntSafe(REFRESH, 0);
		configHandler->Set(REFRESH, rate, true);
		rateSet = true;
	}

	IL::MinimapState state;
	IL::MinimapView view{};
	const DrawView* waiting = nullptr;   // the redraw's facts, until the layer is painted
	unsigned paintedFrame = 0;           // the draw frame of the last paint (Instances)
	std::vector<IL::IconUnitFacts> facts;
	std::vector<IL::Paint> paints;
	MinimapUnits::MinimapPainter painter;
	bool failed = false;
	bool engineIcons = true;
	bool rateRead = false, rateSet = false;
	int rateWas = 0;
};

int LSetShown(lua_State* L) {
	MinimapUnits::SetShown(lua_toboolean(L, 1));
	return 0;
}

int LShown(lua_State* L) {
	lua_pushboolean(L, MinimapUnits::Shown());
	return 1;
}

int LCount(lua_State* L) {
	lua_pushnumber(L, static_cast<int>(MinimapUnits::State().instances.size()));
	return 1;
}

int LSetHosted(lua_State* L) {
	hostedByLua = lua_toboolean(L, 1);
	return 0;
}

int LDraw(lua_State* L) {
	if (current == nullptr || !hostedByLua || !LuaOpenGL::IsDrawingEnabled(L)) return 0;
	SCOPED_TIMER("KT1::MinimapUnits");
	current->Paint();
	return 0;
}

// One instance a row. Preserve the contact point and colour columns. The old cell now holds the world
// shader's shape, bars, flags and scale. After mode (0: full, 3: contact), report width, angle, height and lift.
int LInstances(lua_State* L) {
	if (current == nullptr || !current->PaintedThisFrame()) return 0;
	const IL::MinimapState& state = current->State();
	lua_createtable(L, static_cast<int>(state.instances.size()), 0);
	for (size_t place = 0; place < state.instances.size(); ++place) {
		const IL::IconInstance& in = state.instances[place];
		const bool contact = in.world[3] != 0.0f;
		float x = 0.0f, y = 0.0f;
		if (contact) current->View().Point(in.world, x, y);
		const float row[] = {static_cast<float>(state.order[place]), in.unitSlot, x, y, in.world[3], in.shape, in.bars,
		                     in.flags, in.scale, in.colour[0], in.colour[1], in.colour[2], in.colour[3],
		                     contact ? 3.0f : 0.0f, in.width, in.angle, in.height, in.lift};
		lua_createtable(L, static_cast<int>(std::size(row)), 0);
		for (int i = 0; i < static_cast<int>(std::size(row)); ++i) {
			lua_pushnumber(L, row[i]);
			lua_rawseti(L, -2, i + 1);
		}
		lua_rawseti(L, -2, static_cast<int>(place) + 1);
	}
	return 1;
}

void MinimapUnitsRule::PushLua(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;
	LuaPushRawNamedCFunc(L, "SetShown", LSetShown);
	LuaPushRawNamedCFunc(L, "Shown", LShown);
	LuaPushRawNamedCFunc(L, "Count", LCount);
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "Draw", LDraw);
	LuaPushRawNamedCFunc(L, "Instances", LInstances);
}

} // namespace

namespace MinimapUnits {

const IL::MinimapState& State() {
	static const IL::MinimapState none;
	return current != nullptr ? current->State() : none;
}

void SetShown(bool shown) { shownByLua = shown; }
bool Shown() { return current != nullptr && shownByLua; }

} // namespace MinimapUnits

KT1_REGISTER_SYSTEM(MinimapUnits, 6500, MinimapUnitsRule)

} // namespace KT1
