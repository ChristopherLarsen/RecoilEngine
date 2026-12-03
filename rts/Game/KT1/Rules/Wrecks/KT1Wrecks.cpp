/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Wrecks (version 1). Whether a dying unit leaves a wreck, its mass, energy and health, the delay before it
// appears, cargo wrecks held for a transport's contact, the pose a death left it in, and damage shrinking its value
// (REQ ECO-009, ORD-014).
//
// Replaces:   eco_wrecks (the gadget stays as the stub that forwards its call-ins, hands in what only Lua knows and drives
//             Step: the cargo's fate, the marks of other gadgets, the death poses and the wreck physics stay Lua)
// Switch:     mod option kt1_wrecks = 0 / 1 / check; unset: the family's kt1_fam_econ. On needs kt1_economy on
//             (families/ECON.md section 3)
// Config:     data/kt1/wrecks.json (Core/Wrecks/WrecksConfig.h has the keys, defaults and labels). Read from it: the pose
//             times, and explosion_damage_scale until the gadget hands it in. The other values are the Lua's, handed in at
//             each death
// Phase:      none of its own: Spring.KT1.Wrecks.*, at eco_wrecks' place in the gadget chain
// State:      per unit and feature, one DueWheel (Core/Wrecks/Book.h)
// Saved game: Persist::Saved (LUA-FREE H06), Core/Wrecks/WrecksSave.h: the book between two passes (values, rate fix and
//             damage scale as the Lua handed them in, last hits, held and waiting wrecks, marks, what each death made, posed
//             wrecks). Rebuilt, not saved: the def facts, the pose times, the step rate, the due wheel. A load in check
//             mode is refused
// Columns:    Core/Wrecks/WrecksColumns.h and Core/Wrecks/WrecksReport.h (check and trace)
// Check:      the same calls beside the Lua; the shadow decides from the same inputs and reports what it would give the
//             engine. It writes nothing. It cannot compare feature ids (the engine gives them to Lua's wrecks)
// Lua:        Spring.KT1.Wrecks (WrecksBridge.h). The engine never calls Lua: Step hands Lua's part back
// Doc:        game-build docs/engine/rules/wrecks.md

#include <cstdlib>
#include <memory>
#include <string_view>

#include "Game/KT1/Core/Wrecks/WrecksConfig.h"
#include "Game/KT1/Core/Wrecks/WrecksSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "System/Log/ILog.h"
#include "WrecksBridge.h"
#include "WrecksSystem.h"

namespace KT1 {
namespace {

class WrecksRule : public Rule {
public:
	// synced; off by default; honours the check-mode contract; saves its state in a saved game (LUA-FREE H06)
	WrecksRule() : Rule({Wrecks::NAME, 1, true, "eco_wrecks", false, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		if (SwitchMode() == Rule::Mode::On) {
			const Rule* economy = Registry::Get().Find("Economy");
			if (economy == nullptr || economy->SwitchMode() != Rule::Mode::On) {
				LOG_L(L_FATAL, "[KT1] kt1_wrecks needs kt1_economy on (families/ECON.md section 3)");
				std::abort();
			}
		}
		system = std::make_unique<Wrecks::System>(config);
	}

	void PushLua(lua_State* L) override { Wrecks::PushWrecksBridge(L); }

	uint32_t SaveVersion() const override { return Core::Wrecks::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { if (system) system->Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return system && version == Core::Wrecks::SAVE_VERSION && SwitchMode() == Rule::Mode::On && system->Load(in);
	}

	Wrecks::System* State() { return system.get(); }

private:
	KT1::Core::Wrecks::WrecksConfig config;
	std::unique_ptr<Wrecks::System> system;
};

} // namespace

namespace Wrecks {

System* Running() {
	Rule* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || rule->SwitchMode() == Rule::Mode::Off) return nullptr;
	return static_cast<WrecksRule*>(rule)->State();
}

System* Live() {
	System* system = Running();
	return (system != nullptr && !system->Checking()) ? system : nullptr;
}

} // namespace Wrecks

KT1_REGISTER_SYSTEM(Wrecks, 4630, WrecksRule)

} // namespace KT1
