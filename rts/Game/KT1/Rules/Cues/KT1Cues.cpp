/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Cues (version 1). Sound cues from simulation events (LUA-FREE D10, FRAME §4.5).
//
// Replaces:   in LuaRules/Gadgets/snd_events.lua: the cue limit, shots, impacts, movement start and stop, the build loops
//             and the delivery to the sound manager. The gadget stays for the facts only Lua holds (abilities, capture,
//             fuel, layers, shields) and raises them through GG.SoundEvent, which calls this rule.
// Switch:     mod option kt1_cues, else kt1_fam_frame; 0 / 1 (default) / check
// Config:     data/kt1/cues.json (Core/Cues/CueRow.h has the keys, defaults and labels)
// Phases:     FrameStart  numbers the step; its movement and build loops are due
//             AfterUnits  reads movement and looks at the build loops, unless the gadget asked first
//                          (Spring.KT1.Cues.Moves)
//             FrameEnd    the next step's budget, for a gadget that does not call Spring.KT1.Cues.Refill
// Call-ins:   shots, impacts, units created and destroyed, directly after LuaRules (CueSim.cpp)
// Writes:     none to the sim. The audio side hands each cue to LuaUI at once (Audio/Cues/CueAudio.cpp).
// State:      outputs only; nothing in the sync checksum. Saved (LUA-FREE H06 part 2): the unit set and every value the
//             rules keep between calls (Core/Cues/CueSave.h); a load in check mode is refused (Host/Check is not saved)
// Check:      each cue is given to Host/Check under its name (unit id and place; x), with /y, /team, /def, /weapon and
//             /variant (its length); loop changes under "loop"
// Lua:        Spring.KT1.Cues (Audio/Cues/CueBridge.h)
// Timer:      KT1::Cues
// Doc:        game-build docs/engine/rules/cues.md

#include "CueSim.h"

#include "Game/KT1/Audio/Cues/CueAudio.h"    // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Cues/CueBridge.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Cues/CueSave.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Weapons/WeaponDefHandler.h"

namespace KT1 {
namespace Cues {
namespace {

using Core::SimHost::Phase;

class CuesRule : public Rule {
public:
	// synced, default on (proof complete 2026-11-29), check-safe, intel's fakes (no), saved (H06)
	CuesRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/snd_events.lua", true, true, false, Core::Registry::Persist::Saved}) {}
	~CuesRule() override {
		CueAudio::SetLoops({});
		sim.Unlisten();
		SetActiveSim(nullptr);
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	// game setup, before LuaRules and any unit; the config is read by then (the rule has only the .json file)
	void Start() override {
		sim.Init(config, MAX_UNITS, weaponDefHandler->NumWeaponDefs());
		Phases::Add(NAME, Phase::FrameStart, 0, 0, [this](const SimContext& c) { sim.Step(c); });
		Phases::Add(NAME, Phase::AfterUnits, 0, 0, [this](const SimContext&) { sim.FlushMoves(); });
		Phases::Add(NAME, Phase::FrameEnd, 0, 0, [this](const SimContext&) { sim.EndStep(); });
		sim.Listen();
		SetActiveSim(&sim);
		CueAudio::Install();
		CueAudio::SetLoops([this](CueAudio::Manager& manager) { sim.ResumeLoops(manager); });   // DS-000184
	}

	void PushLua(lua_State* L) override { PushCuesBridge(L); }

	// LUA-FREE H06 part 2: what is kept and why, Core/Cues/CueSave.h. Check mode: its comparison (Host/Check) is not saved
	uint32_t SaveVersion() const override { return Core::Cues::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { sim.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version == Core::Cues::SAVE_VERSION && !sim.Checking() && sim.Load(in);
	}

private:
	Core::Cues::CueConfig config;
	CueSim sim;
};

} // namespace
} // namespace Cues

// ORDER: after movement; reads state only
using CuesRuleType = Cues::CuesRule;
KT1_REGISTER_SYSTEM(Cues, 4500, CuesRuleType)

} // namespace KT1
