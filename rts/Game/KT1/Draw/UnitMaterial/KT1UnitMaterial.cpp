/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: UnitMaterial (version 2). A unit with no draw mask stays out of the Lua material pass, so the unit
// shader gadget neither walks its units nor takes them into Lua draw.
//
// Replaces:   the SetUnitLuaDraw and DrawUnit work of LuaRules/Gadgets/gfx_unit_shader.lua. Stand-down (game side): the
//             gadget asks Spring.KT1.Enabled("UnitMaterial") every frame and keeps binding its material. The selected
//             units' brightness stays LuaUI/Widgets/gfx_select_bright.lua's redraw (owner 2026-11-28: as stock, effects
//             in front of a selected unit brightened too).
// Switch:     mod option kt1_unitmaterial = 0 (default) / 1, family kt1_fam_unitdraw. Spring.KT1.SetEnabled switches it
//             inside a run. Unsynced: draw only; no check mode.
// Config:     none read. UnitMaterialValues.h (H01) holds the keys the engine's own unit shading will read (D06b).
// Writes:     KT1PlainShadow::hiddenFirst while on, false when switched off (the stock order)
// Draws:      nothing; the flag is set at Genesis, before the world
// Timer:      KT1::UnitMaterial
// Doc:        game-build docs/engine/rules/unitmaterial.md

#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/Units/KT1PlainShadow.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "UnitMaterial";

class UnitMaterialRule : public Rule, public DrawSystem {
public:
	// DESIGN: version 2 (1 also wrote the selection tint). The last two: on by default (no), check mode (no: captures)
	UnitMaterialRule() : Rule({NAME, 2, false, "gfx_unit_shader.lua's masked draw", false, false}) {}

	// Rule
	void Start() override {
		KT1PlainShadow::hiddenFirst = false;   // the flag outlives a game
		DrawPhases::Add(this);
	}

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Genesis); }
	int Order() const override { return 0; }
	// still active for one frame after a switch-off, to give the stock order back
	bool Active() const override { return Enabled() || KT1PlainShadow::hiddenFirst; }
	void Draw(const DrawContext&) override { KT1PlainShadow::hiddenFirst = Enabled(); }
	void Kill() override { KT1PlainShadow::hiddenFirst = false; }
};

} // namespace

KT1_REGISTER_SYSTEM(UnitMaterial, 6430, UnitMaterialRule)

} // namespace KT1
