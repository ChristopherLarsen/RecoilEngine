/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: BuildSteps (version 1). The construction economy's walk: start health, factory holds and roll-off, set-up
// latency, build and repair, feature and unit reclaim, capture, the Allow call-ins' judgement and what each unfinished
// target has been paid (REQ ECO-004 to ECO-008, ECO-010, ECO-012, ORD-006 R2, BLD-001 R7).
//
// Replaces:   the walk of LuaRules/Gadgets/game_eco.lua; the gadget stays as the stub that forwards its call-ins, hands in
//             what only Lua knows and drives Step (shield top-up, veterancy carry-over, wreck facts stay Lua)
// Switch:     mod option kt1_buildsteps = 0 / 1; unset: the family's kt1_fam_econ. Needs kt1_economy on. No check mode
// Config:     data/kt1/buildsteps.json (Core/BuildSteps/BuildStepsConfig.h has the keys, defaults and labels); the
//             active values are the Lua's, handed in
// Phase:      none of its own: Spring.KT1.BuildSteps.Step(), at game_eco's place in the frame (families/ECON.md section 3)
// State:      per unit, army and feature (Core/BuildSteps/Walk.h)
// Saved game: Persist::Saved (LUA-FREE H06), Core/BuildSteps/BuildStepsSave.h: the walk between two steps (units, armies,
//             lists, set-up clocks, factory holds, what was paid, captures, reclaim and wreck orders, values, points, jobs,
//             events), and its economy consumer id, which the load registers again and must get back. Rebuilt, not saved:
//             the def facts, the command ids, the eco codes, and what a step builds and clears. A load in check mode is
//             refused. A run traced after a load has no rows of what came before it and cannot be replayed
// Columns:    Core/BuildSteps/BuildStepsColumns.h; recorded for replay (Core/BuildSteps/Replay.h)
// Lua:        Spring.KT1.BuildSteps (BuildStepsBridge.h). The engine never calls Lua: Step hands Lua's part back
// Doc:        game-build docs/engine/rules/buildsteps.md

#include <cstdlib>
#include <memory>
#include <string_view>

#include "BuildStepsBridge.h"
#include "BuildStepsSystem.h"
#include "Game/KT1/Core/BuildSteps/BuildStepsSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

class BuildStepsRule : public Rule {
public:
	// synced, off by default, honours no check mode (it feeds its own inputs: families/ECON.md); saves its state in
	// a saved game (LUA-FREE H06)
	BuildStepsRule() : Rule({BuildSteps::NAME, 1, true, "game_eco (build, repair, reclaim, capture)", false, false, false,
		Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		const Rule* economy = Registry::Get().Find("Economy");
		if (economy == nullptr || economy->SwitchMode() != Rule::Mode::On) {
			LOG_L(L_FATAL, "[KT1] kt1_buildsteps needs kt1_economy on: BuildSteps spends through Economy");
			std::abort();
		}
		system = std::make_unique<BuildSteps::System>(config);
		system->Start();
	}

	void PushLua(lua_State* L) override { BuildSteps::PushBuildStepsBridge(L); }

	uint32_t SaveVersion() const override { return Core::BuildSteps::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::BuildSteps::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { if (system) system->Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return system && version >= MinLoadVersion() && version <= SaveVersion() && SwitchMode() == Rule::Mode::On && system->Load(in, version);
	}

	BuildSteps::System* State() { return system.get(); }

private:
	KT1::Core::BuildSteps::BuildStepsConfig config;
	std::unique_ptr<BuildSteps::System> system;
};

} // namespace

namespace BuildSteps {

System* Running() {
	Rule* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || rule->SwitchMode() == Rule::Mode::Off) return nullptr;
	return static_cast<BuildStepsRule*>(rule)->State();
}

System* Live() {
	System* system = Running();
	return (system != nullptr && !system->Checking()) ? system : nullptr;
}

} // namespace BuildSteps

KT1_REGISTER_SYSTEM(BuildSteps, 4610, BuildStepsRule)

} // namespace KT1
