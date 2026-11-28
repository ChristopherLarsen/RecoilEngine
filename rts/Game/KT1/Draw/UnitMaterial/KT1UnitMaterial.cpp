/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: UnitMaterial (version 1). The selected units' brightness, written into the engine's per-object
// uniforms when it changes, and masked units kept out of the Lua material pass, so no script draws or walks units.
//
// Replaces:   LuaUI/Widgets/gfx_select_bright.lua for units the engine's model shader draws, and the SetUnitLuaDraw and
//             DrawUnit work of LuaRules/Gadgets/gfx_unit_shader.lua. Stand-down (game side): both ask
//             Spring.KT1.Enabled("UnitMaterial") every frame. The widget keeps the units whose Lua material ignores the
//             tint and the units the HUD adds to the selection; the gadget keeps binding its material.
// Switch:     mod option kt1_unitmaterial = 0 (default) / 1, family kt1_fam_unitdraw. Spring.KT1.SetEnabled switches it
//             inside a run. Unsynced: draw only; no check mode.
// Config:     data/kt1/unitmaterial.json (UnitMaterialValues.h has the keys, defaults and labels)
// Reads:      FrameFacts (the selection and its counter), ZoomGates::Level
// Writes:     per-unit user uniforms 12..15 (DrawWrite::SetUnitUniforms), tinted in the main view only;
//             KT1PlainShadow::hiddenFirst while on, false when switched off (the stock order)
// Draws:      nothing; its pass runs at Genesis, with the frame's facts and before the world
// Timer:      KT1::UnitMaterial
// Doc:        game-build docs/engine/rules/unitmaterial.md

#include <string_view>

#include "UnitMaterialPass.h"

#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawWrites.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/Units/KT1PlainShadow.h"

namespace KT1 {
namespace {

namespace UM = UnitMaterial;

constexpr const char* NAME = "UnitMaterial";

class UnitMaterialRule : public Rule, public DrawSystem {
public:
	// the last two: on by default (no), honours the check-mode contract (no: a draw system is proved by captures)
	UnitMaterialRule()
		: Rule({NAME, 1, false, "LuaUI/Widgets/gfx_select_bright.lua, gfx_unit_shader.lua's masked draw", false, false}) {}
	~UnitMaterialRule() override { UM::Running(nullptr); }

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}
	void ConfigReloaded() override { UM::Dirty(state); }
	void Start() override {
		KT1PlainShadow::hiddenFirst = false;   // the flag outlives a game
		DrawPhases::Add(this);
	}

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Genesis); }
	int Order() const override { return 0; }
	// still active for one frame after a switch-off, to give the blocks and the mask order back
	bool Active() const override { return Enabled() || applied; }

	void Draw(const DrawContext& ctx) override {
		if (!Enabled()) {
			Restore();
			return;
		}
		if (state.units.Capacity() != ctx.view.UnitCapacity()) {
			state.Init(ctx.view.UnitCapacity());
			UM::Running(&state);
		}
		applied = true;
		KT1PlainShadow::hiddenFirst = true;
		UM::Pass(state, config, ctx.facts.Selected(), ctx.facts.SelectionChanges(), ZoomGates::Level(ctx.facts));
		Write();
	}

	// the game ends: the units may be gone already, so nothing is written to them
	void Kill() override {
		KT1PlainShadow::hiddenFirst = false;
		applied = false;
		UM::Running(nullptr);
		state.Init(0);
	}

private:
	// KT1 hot
	void Write() {
		for (const UM::UnitMaterialWrite& w : state.writes) {
			const float block[4] = {w.values.tint[0], w.values.tint[1], w.values.tint[2], w.values.tintOn};
			DrawWrite::SetUnitUniforms(w.id, UM::TINT_SLOT, block);
		}
		state.writes.clear();
	}

	void Restore() {
		if (!applied) return;
		UM::Forget(state);
		Write();
		KT1PlainShadow::hiddenFirst = false;
		applied = false;
	}

	UM::UnitMaterialConfig config;
	UM::UnitMaterialState state;
	bool applied = false;
};

} // namespace

KT1_REGISTER_SYSTEM(UnitMaterial, 6430, UnitMaterialRule)

} // namespace KT1
