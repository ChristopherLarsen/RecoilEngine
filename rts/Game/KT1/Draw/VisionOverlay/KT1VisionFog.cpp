/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: VisionFog (version 1), WORLDDRAW family (D09): the fog of war look.
//
// Replaces:   gfx_vision.lua (its engine fog path; its "contour" minimap style and its screen pass for engines without
//             SupComFogMask are not ported) and gfx_draw_zoom_gates.lua. Stand-down (game side): the widget's call-ins
//             return early while Spring.KT1.Enabled("VisionFog") is true.
// Switch:     mod option kt1_visionfog, family kt1_fam_worlddraw. Unsynced: draw only.
// Rules:      the whole map is drawn; outside every own or allied vision circle ground, decals and water are multiplied by
//             FOG (R1 C16, C18); circles follow the drawn units, horizontal distance only (R1 K3); models are never darkened
//             (R5 C2), but a remembered enemy structure is (R2M Q21, Q22); radar lights nothing; Global LOS or a spectator's
//             full view: no fog. Off the map is black (R1 C20) because the frame is cleared to it (WorldDrawer.cpp), never
//             painted over afterwards: that took every flame, trail, beam and smoke off the map with it.
// Draws:      Genesis: the mask the engine's ground, decal and water shaders sample (SupComFogMask, FarView). World: the
//             ghosts. MiniMap: the same circles; hosted by kt1_icons_bridge (DrawMinimap at its layer, under
//             the unit layer), else in the phase.
// Lua:        Spring.KT1.VisionFog: Engine, Level, SetEnabled, SetGhosts, SetDrawRadius, GhostCount (as WG.vision's),
//             GhostGone(unit) (int_coverage.lua), SetHosted(on), DrawMinimap()
// Doc:        game-build docs/engine/rules/visionfog.md

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

#include "FogGL.h"
#include "FogSources.h"

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Draw/VisionOverlay/VisionFogApi.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Draw/FarView/KT1FarView.h"
#include "Game/KT1/Draw/ViewSettings/ViewShared.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Map/InfoTexture/IInfoTextureHandler.h"
#include "Rendering/SupComFogMask.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "VisionFog";
using VisionFog::FOG;
constexpr float RADII_S = 1.0f / 6.0f;     // DESIGN: seconds between two reads of the units' radii
constexpr float MINIMAP_S = 0.1f;          // DESIGN: seconds between two reads of the minimap's circles
constexpr int MASK_EVERY = 1;              // vision follows the interpolated unit positions each drawn frame
constexpr float LOS_CHECK_S = 1.0f;        // DESIGN: the engine's own LOS overlay is closed this often
constexpr float GHOST_MARGIN = 24.0f;      // DESIGN: elmos inside a circle that count as covered (detection's cells, R2M N3)
constexpr float GHOST_RADIUS = 160.0f;     // DESIGN: the view test
constexpr int NEVER = -1000000;            // DESIGN: earlier than any step
constexpr VisionFog::Tint OUTSIDE = {0.70f, 0.70f, 0.67f};   // PARITY away batch 2026-11-14 R1: the minimap, outside over inside

const std::string LOS_MODE = "los";

float LandedShare() {
	constexpr float fallback = 0.5f; // MOV-015: half vision on landing
	float share = fallback;
	const Data::Node* values = HudData::Table("gamedata/hud_values");
	const Data::Node* landed = values == nullptr ? nullptr : values->Find("landed_vision");
	return landed != nullptr && Data::ReadNumber(landed->text, share) == Data::NumberError::Ok ? share : fallback;
}

std::string Option(const char* key) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(key);
	return it != options.end() ? it->second : std::string();
}

bool Due(int last, int step, float seconds) {
	constexpr float ROUND = 0.5f;   // DESIGN: to the nearest step
	return step < last || step - last >= std::max(1, static_cast<int>(seconds * Core::Rate::StepsPerSecond() + ROUND));
}

class VisionFogRule;
VisionFogRule* current = nullptr;
bool hosted = false;

class VisionFogRule: public Rule, public DrawSystem {
public:
	// the last two: on by default (no), honours the check-mode contract (yes: it draws only)
	VisionFogRule(): Rule({NAME, 1, false, "gfx_vision", false, true}) {}
	~VisionFogRule() override {
		current = nullptr;
		hosted = false;
	}

	void Start() override {
		current = this;
		if (Option("frontend") == "1") return;
		sources.Init(LandedShare());
		const int rate = std::atoi(Option("vis_engrate").c_str());
		every = rate > 0 ? rate : MASK_EVERY;
		DrawPhases::Add(this);
		using DrawFeed::Kind;
		const auto kinds = DrawFeed::Bit(Kind::UnitEnteredLos) | DrawFeed::Bit(Kind::UnitLeftLos) | DrawFeed::Bit(Kind::UnitDestroyed)
			| DrawFeed::Bit(Kind::UnitCreated) | DrawFeed::Bit(Kind::UnitRemoved)
			| DrawFeed::Bit(Kind::UnitGiven) | DrawFeed::Bit(Kind::UnitTaken) | DrawFeed::Bit(Kind::PlayerChanged);
		DrawFeed::Listen(kinds, [](const DrawFeed::Event& e) {
			if (current == nullptr || current->view == nullptr || !current->Active()) return;
			current->ghosts.Apply(*current->view, e);
			if (e.kind == Kind::PlayerChanged) current->Resumed();
			else if (e.kind != Kind::UnitEnteredLos && e.kind != Kind::UnitLeftLos) {
				const auto* view = current->view;
				const int me = view->Viewer().team;
				const auto friendly = [view, me](int t) {
					return VisionFog::SharesSight(t == me, view->TeamsAllied(me, t), view->TeamsAllied(t, me));
				};
				// A removed emitter's uniform slot can be reused by an enemy.
				if (friendly(e.team) || (e.oldTeam >= 0 && friendly(e.oldTeam))) current->InvalidateCircles();
			}
		});
	}

	const char* Name() const override { return NAME; }
	unsigned Phases() const override {
		return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::World) | PhaseBit(DrawPhase::MiniMap);
	}
	int Order() const override { return 7320; }   // DESIGN: WORLDDRAW
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	void InvalidateCircles() {
		builtStep = circleStep = NEVER;
		painted = false;
	}
	void Resumed() override {
		InvalidateCircles();
		losStep = NEVER;
		rescan = true;
		miniBuilt = false;
	}

	void Draw(const DrawContext& ctx) override {
		view = &ctx.view;
		if (failed) return;
		if (!gl.Ready()) {
			failed = !gl.Init(float3::maxxpos + 1.0f, float3::maxzpos + 1.0f, ctx.view.UnitCapacity());
			if (failed) return;
			LOG("[VISION] native fog on: %.3f multiply on ground, decals and water, exact circles", FOG);
		}
		SyncFocus();
		if (ctx.phase == DrawPhase::Genesis) {
			Genesis(ctx);
		} else if (ctx.phase == DrawPhase::World) {
			World(ctx);
		} else {
			miniW = ctx.miniMapW;
			miniH = ctx.miniMapH;
			if (!hosted) Minimap();
		}
	}
	void Kill() override {
		NoFog();
		ViewSet::Shared().engineFog = false;
		gl.Kill();
		sources.Reset();
		ghosts.Clear();
		view = nullptr;
		failed = painted = false;
	}
	void PushLua(lua_State* L) override;

	void Minimap() {
		if (!Active() || view == nullptr || !gl.Ready() || miniW <= 0 || miniH <= 0) return;
		SyncFocus();
		if (!focus.FogOn(enabled)) return;
		if (!miniBuilt || Due(circleStep, view->Step(), MINIMAP_S)) ReadCircles();
		if (!MinimapSame()) {
			const float mapX = float3::maxxpos + 1.0f, mapZ = float3::maxzpos + 1.0f;
			gl.PaintMinimap(sources.Circles(), std::max(mapX / miniW, mapZ / miniH));   // a hard edge, one pixel (R5)
		}
		gl.DrawMinimap(static_cast<float>(miniW), static_cast<float>(miniH), OUTSIDE);
	}

	float Level(float x, float z) {
		if (view == nullptr) return 1.0f;
		SyncFocus();
		if (!focus.FogOn(enabled)) return 1.0f;
		ReadCircles();
		return VisionFog::GroundLevel(sources.Inside(x, z));
	}
	void SyncFocus() {
		if (view == nullptr) return;
		const ViewerView who = view->Viewer();
		const VisionFog::Focus next{who.team, who.allyTeam, who.fullView, who.globalLos};
		if (focus == next) return;
		if (focus.team >= 0) sources.Reset();
		focus = next;
		Resumed();
		ghosts.Clear();
		lit.clear();
	}
	bool EngineFog() const { return gl.Ready(); }

	VisionFog::Sources sources;
	VisionFog::Ghosts ghosts;
	bool enabled = true, ghostsOn = true;

private:
	void ReadCircles() {
		sources.ReadCircles(*view);
		circleStep = view->Step();
	}
	static void NoFog() {
		SupComFogMask::Clear();
		FarView::SetFogTexture(0, 1.0f);
	}

	// Compare complete circles. A diagonal move can leave a weighted sum unchanged.
	bool MinimapSame() {
		if (miniBuilt && miniW == miniSigW && miniH == miniSigH && miniCircles == sources.Circles()) return true;
		miniBuilt = true;
		miniSigW = miniW;
		miniSigH = miniH;
		miniCircles = sources.Circles();
		return false;
	}

	void Genesis(const DrawContext& ctx) {
		if (rescan) {
			rescan = false;
			ghosts.Scan(ctx.view);
		}
		const int step = ctx.view.Step();
		if (infoTextureHandler != nullptr && Due(losStep, step, LOS_CHECK_S)) {
			losStep = step;
			if (infoTextureHandler->GetMode() == LOS_MODE) infoTextureHandler->ToggleMode(LOS_MODE);
		}
		ViewSet::Shared().engineFog = true;
		if (!focus.FogOn(enabled)) return NoFog();
		if (Due(builtStep, step, RADII_S)) {
			builtStep = step;
			const bool wasEmpty = lit.empty();
			sources.ReadLit(ctx.view, lit);
			if (wasEmpty != lit.empty()) painted = false;
			gl.Upload(lit);
		}
		// Zero emitters still require a cleared (fully fogged) mask.
		if (!painted || (!lit.empty() && globalRendering->drawFrame % every == 0)) {
			painted = true;
			gl.PaintMask(static_cast<int>(lit.size()));
		}
		SupComFogMask::Set(gl.Mask(), float3::maxxpos + 1.0f, float3::maxzpos + 1.0f, FOG);
		FarView::SetFogTexture(gl.Mask(), FOG);
	}

	// a place our vision covers while the structure is not in sight: it is gone
	bool Covered(const VisionFog::Ghost& g) {
		if (!sources.Inside(g.pos.x, g.pos.z, GHOST_MARGIN)) return false;
		if (circleStep == view->Step()) return true;
		ReadCircles();   // a circle that has since moved away must not drop it
		return sources.Inside(g.pos.x, g.pos.z, GHOST_MARGIN);
	}

	void World(const DrawContext& ctx) {
		if (!focus.FogOn(true)) return;
		if (!ghostsOn || ghosts.All().empty()) return;
		if (Due(circleStep, ctx.view.Step(), RADII_S)) ReadCircles();
		draw.clear();
		for (auto it = ghosts.All().begin(); it != ghosts.All().end();) {
			const VisionFog::Ghost& g = it->second;
			if (!g.live && Covered(g)) {
				it = ghosts.All().erase(it);
				continue;
			}
			if (!g.live && camera->InView(g.pos, GHOST_RADIUS)) draw.push_back(&g);
			++it;
		}
		if (draw.empty()) return;
		dims.clear();
		for (const VisionFog::Ghost* g: draw) dims.push_back(VisionFog::GhostDim(sources.Inside(g->pos.x, g->pos.z), enabled));
		gl.DrawGhosts(ctx.view, draw, dims);
	}

	VisionFog::Renderer gl;
	const DrawView* view = nullptr;
	std::vector<VisionFog::Lit> lit;
	std::vector<const VisionFog::Ghost*> draw;
	std::vector<float> dims;
	int builtStep = NEVER, circleStep = NEVER, losStep = NEVER;
	unsigned every = MASK_EVERY;
	VisionFog::Focus focus;
	bool painted = false, rescan = true, failed = false, miniBuilt = false;
	int miniW = 0, miniH = 0, miniSigW = 0, miniSigH = 0;
	std::vector<VisionFog::Source> miniCircles;
};

int LSetHosted(lua_State* L) {
	hosted = lua_toboolean(L, 1);
	return 0;
}
int LDrawMinimap(lua_State* L) {
	if (current == nullptr || !hosted || !LuaOpenGL::IsDrawingEnabled(L)) return 0;
	SCOPED_TIMER("KT1::VisionFog");
	current->Minimap();
	return 0;
}
int LEngine(lua_State* L) {
	lua_pushboolean(L, current != nullptr && current->EngineFog());
	return 1;
}
int LReconAt(lua_State* L) {
	lua_pushinteger(L, DrawSight::ReconAt(luaL_checkfloat(L, 1), luaL_checkfloat(L, 2)));
	return 1;
}
int LLevel(lua_State* L) {
	if (current == nullptr) return 0;
	lua_pushnumber(L, current->Level(luaL_checkfloat(L, 1), luaL_checkfloat(L, 2)));
	return 1;
}
int LSetEnabled(lua_State* L) {
	if (current != nullptr) current->enabled = lua_toboolean(L, 1);
	return 0;
}
int LSetGhosts(lua_State* L) {
	if (current != nullptr) current->ghostsOn = lua_toboolean(L, 1);
	return 0;
}
int LSetDrawRadius(lua_State* L) {
	if (current != nullptr) {
		current->sources.SetRadius(luaL_checkint(L, 1), luaL_optfloat(L, 2, -1.0f));
		current->InvalidateCircles();
	}
	return 0;
}
int LGhostGone(lua_State* L) {
	if (current != nullptr) current->ghosts.Drop(luaL_checkint(L, 1));
	return 0;
}
// dev checks: the circles of the last read, flat { x1, z1, r1, x2, ... } in elmos, then the count of numbers and the stride (3)
int LSources(lua_State* L) {
	if (current != nullptr) current->SyncFocus();
	const int n = (current != nullptr) ? static_cast<int>(current->sources.Circles().size()) * 3 : 0;
	lua_createtable(L, n, 0);
	if (current != nullptr) {
		int i = 0;
		for (const VisionFog::Source& c: current->sources.Circles()) {
			lua_pushnumber(L, c.x); lua_rawseti(L, -2, ++i);
			lua_pushnumber(L, c.z); lua_rawseti(L, -2, ++i);
			lua_pushnumber(L, c.radius); lua_rawseti(L, -2, ++i);
		}
	}
	lua_pushinteger(L, n);
	lua_pushinteger(L, 3);
	return 3;
}
// The unsynced renderer's last observed structures, for vision checks. Read
// only the frozen entries that draw ghosts, never the hidden live unit.
int LGhosts(lua_State* L) {
	lua_newtable(L);
	if (current == nullptr) return 1;
	current->SyncFocus();
	for (const auto& [id, ghost]: current->ghosts.All()) {
		if (ghost.live) continue;
		lua_createtable(L, 5, 0);
		lua_pushinteger(L, ghost.defId); lua_rawseti(L, -2, 1);
		lua_pushinteger(L, ghost.team); lua_rawseti(L, -2, 2);
		lua_pushnumber(L, ghost.pos.x); lua_rawseti(L, -2, 3);
		lua_pushnumber(L, ghost.pos.y); lua_rawseti(L, -2, 4);
		lua_pushnumber(L, ghost.pos.z); lua_rawseti(L, -2, 5);
		lua_rawseti(L, -2, id);
	}
	return 1;
}

int LGhostCount(lua_State* L) {
	if (current != nullptr) current->SyncFocus();
	lua_pushinteger(L, current != nullptr ? static_cast<int>(current->ghosts.All().size()) : 0);
	return 1;
}

void VisionFogRule::PushLua(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "DrawMinimap", LDrawMinimap);
	LuaPushRawNamedCFunc(L, "Engine", LEngine);
	LuaPushRawNamedCFunc(L, "Level", LLevel);
	LuaPushRawNamedCFunc(L, "ReconAt", LReconAt);
	LuaPushRawNamedCFunc(L, "SetEnabled", LSetEnabled);
	LuaPushRawNamedCFunc(L, "SetGhosts", LSetGhosts);
	LuaPushRawNamedCFunc(L, "SetDrawRadius", LSetDrawRadius);
	LuaPushRawNamedCFunc(L, "GhostGone", LGhostGone);
	LuaPushRawNamedCFunc(L, "GhostCount", LGhostCount);
	LuaPushRawNamedCFunc(L, "Ghosts", LGhosts);
	LuaPushRawNamedCFunc(L, "Sources", LSources);
}

} // namespace

void VisionFogApi::GhostGone(int allyTeam, int unit) {
	if (current != nullptr && allyTeam == gu->myAllyTeam) current->ghosts.Drop(unit);
}

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(VisionFog, 7320, VisionFogRule)

} // namespace KT1
