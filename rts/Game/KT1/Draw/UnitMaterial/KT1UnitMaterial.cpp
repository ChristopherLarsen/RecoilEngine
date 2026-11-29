/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: UnitMaterial (version 4). A unit with no draw mask stays out of the Lua material pass, so the unit
// shader gadget neither walks its units nor takes them into Lua draw; and the selected units' brightness redraw loops in
// the engine, at its widget's place in the frame. With its shading option also our unit shading in the engine's model
// pass (UnitArtShade.h).
//
// Replaces:   the SetUnitLuaDraw and DrawUnit work of LuaRules/Gadgets/gfx_unit_shader.lua. Stand-down (game side): the
//             gadget asks Spring.KT1.Enabled("UnitMaterial") every frame and keeps binding its material.
//             Also the unit loop of LuaUI/Widgets/gfx_select_bright.lua (owner 2026-11-28: as stock, effects in front of
//             a selected unit brightened too): the widget keeps its blend state and layer and calls DrawSelected() there;
//             no true answer (system off) means it loops itself.
// Switch:     mod option kt1_unitmaterial = 1 (default) / 0, family kt1_fam_unitdraw. Spring.KT1.SetEnabled switches it
//             inside a run. Unsynced: draw only; no check mode.
// Shading:    mod option kt1_unitmaterial_shading = 1 (default) / 0 (never with art_shader = 0). The gadget then binds no
//             material to a definition the engine says it shades; the engine asks plain shadows for those.
// Config:     none read: the shading takes the defaults of UnitMaterialValues.h.
// Writes:     KT1PlainShadow::hiddenFirst while on, false when switched off (the stock order)
// Draws:      the selected units again, each as gl.Unit(unit, true) does, in the caller's GL state; the material flag is
//             set at Genesis, before the world
// Lua:        Spring.KT1.UnitMaterial.DrawSelected() -> true when the engine did the redraw (unsynced, draw call-ins);
//             Shading(unitDefID) -> true while the engine shades that definition (unsynced)
// Timer:      KT1::UnitMaterial
// Doc:        game-build docs/engine/rules/unitmaterial.md

#include "System/TimeProfiler.h"   // before the drawers: Rendering/Common/ModelDrawer.h uses SCOPED_TIMER without it
#include "Game/Camera.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/UnitMaterial/SelectRedraw.h"
#include "Game/KT1/Draw/UnitMaterial/UnitArtShade.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/SelectedUnitsHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/LuaObjectDrawer.h"
#include "Rendering/Units/KT1PlainShadow.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Units/Unit.h"   // KT1 lint: allow draw-sim-include the stock unit draw takes the live unit; D06b moves the redraw into the model pass
#include "Sim/Units/UnitHandler.h"   // KT1 lint: allow draw-sim-include the stock unit draw takes the live unit; D06b moves the redraw into the model pass
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace UM = Core::UnitMaterial;

constexpr const char* NAME = "UnitMaterial";

// one unit, as LuaOpenGL's gl.Unit(unit, true): its Lua material's level of detail if it has one, else none; no material
// state; the DrawUnit call-in as gl.Unit leaves it
void DrawAgain(CUnit* unit) {
	LuaObjectMaterialData* lod = unit->GetLuaMaterialData();
	const bool material = lod->Enabled();
	if (material)
		lod->UpdateCurrentLOD(LUAOBJ_UNIT, camera->ProjectedDistance(unit->pos), LuaObjectDrawer::GetDrawPassOpaqueMat());
	else
		lod->PushLODCount(0);
	glPushAttrib(GL_ENABLE_BIT);
	unitDrawer->DrawUnitTrans(unit, 0, 0, true, false);
	glPopAttrib();
	if (!material)
		lod->PopLODCount();
}

// the number drawn, in the order Spring.GetSelectedUnits lists them
int RedrawSelected(const UM::SelectRedrawReader& reader) {
	int drawn = 0;
	for (const int id : selectedUnitsHandler.selectedUnits) {
		CUnit* unit = unitHandler.GetUnit(id);
		if (unit == nullptr)
			continue;
		UM::SelectRedrawUnit facts;
		facts.asIcon = unit->GetIsIcon();
		facts.inLos = reader.allyTeam >= 0 && (unit->losStatus[reader.allyTeam] & LOS_INLOS) != 0;
		facts.inView = camera->InView(unit->midPos, UM::SELECT_VIEW_RADIUS);
		facts.drawMask = unit->engineDrawMask;
		if (!UM::Redraws(facts, reader))
			continue;
		DrawAgain(unit);
		drawn++;
	}
	return drawn;
}

bool ModOptionIs(const char* key, const char* value) {
	const auto& options = CGameSetup::GetModOptions();
	const auto at = options.find(key);
	return at != options.end() && at->second == value;
}

class UnitMaterialRule;
UnitMaterialRule* current = nullptr;
int LDrawSelected(lua_State* L);
int LShading(lua_State* L);

class UnitMaterialRule : public Rule, public DrawSystem {
public:
	// DESIGN: version 4 (1 also wrote the selection tint, 2 only masked, 3 added the redraw). The last two: on by default (yes, since 2026-11-29), check mode (no: captures)
	UnitMaterialRule() : Rule({NAME, 4, false, "gfx_unit_shader.lua's masked draw, gfx_select_bright.lua's loop", true, false}) {}

	// Rule
	void Start() override {
		KT1PlainShadow::hiddenFirst = false;   // the flag outlives a game
		DrawPhases::Add(this);
		UnitArtShade::Reset();
		shadingWanted = !ModOptionIs("kt1_unitmaterial_shading", "0") && !ModOptionIs("art_shader", "0");
		current = this;
		logged = false;
	}
	void PushLua(lua_State* L) override {
		if (CLuaHandle::GetHandleSynced(L))
			return;
		LuaPushRawNamedCFunc(L, "DrawSelected", LDrawSelected);
		LuaPushRawNamedCFunc(L, "Shading", LShading);
	}
	bool Shades() const { return Enabled() && shadingWanted; }
	// once per switch-on, the line a capture proof reads: the engine did the redraw
	void Drew(int units) {
		if (logged || units == 0)
			return;
		logged = true;
		LOG("[KT1] UnitMaterial selected redraw in the engine: %d unit(s)", units);
	}

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Genesis); }
	int Order() const override { return 0; }
	// still active for one frame after a switch-off, to give the stock order back
	bool Active() const override { return Enabled() || KT1PlainShadow::hiddenFirst; }   // shading ends with hiddenFirst
	void Draw(const DrawContext&) override {
		KT1PlainShadow::hiddenFirst = Enabled();
		UnitArtShade::SetOn(Shades());
		if (!Enabled())
			logged = false;
	}
	void Kill() override {
		KT1PlainShadow::hiddenFirst = false;
		UnitArtShade::Reset();
		current = nullptr;
	}

private:
	bool logged = false;
	bool shadingWanted = false;
};

int LDrawSelected(lua_State* L) {
	if (current == nullptr || !current->Enabled() || !LuaOpenGL::IsDrawingEnabled(L))
		return 0;
	SCOPED_TIMER("KT1::UnitMaterial");
	current->Drew(RedrawSelected({CLuaHandle::GetHandleReadAllyTeam(L), CLuaHandle::GetHandleFullRead(L)}));
	lua_pushboolean(L, true);
	return 1;
}

int LShading(lua_State* L) {
	lua_pushboolean(L, current != nullptr && current->Shades() && UnitArtShade::Shades(luaL_checkint(L, 1)));
	return 1;
}

} // namespace

KT1_REGISTER_SYSTEM(UnitMaterial, 6430, UnitMaterialRule)

} // namespace KT1
