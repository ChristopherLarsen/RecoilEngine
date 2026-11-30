/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy core: what a saved game keeps of veterancy (LUA-FREE H06 part 2). No engine include.
//
// Kept (VetState): the unit limit, then every unit in the dense index in slot order (Load makes the same slots) with
// xp, hasXp, level, baseMax, cost, regen, captureNow, its kill credit as a victim (dealt by ascending attacker,
// dealtSum, dead attackers' damage included) and as an attacker (victims, ascending), its cargo shares (cargoDue,
// cargoStep) and cargoPaid; then regenerating.
// Kept by the rule (VetRuleSave): whether it runs (Start: the mod option veterancy and the host's listeners), and what
// the Lua handed once and does not hand again after a load: Drive(), the Hooks() registry refs with the Lua that made
// them, and the fixture in use (Debug.UseFixture, by name).
// Not kept: the defs and the config (Start, from the game files).
// Load needs a state made by Init with the same unit limit.

#ifndef KT1_CORE_VET_SAVE_H
#define KT1_CORE_VET_SAVE_H

#include <cstdint>
#include <string>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/Veterancy/VetState.h"

namespace KT1::Core::Veterancy {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what VetSave writes changes

struct VetRuleSave {
	bool running = false;
	bool driven = false;
	uint8_t handle = 0;                  // the Lua that made the refs: 0 none, 1 LuaRules, 2 LuaGaia
	int32_t carrier = -2;                // registry refs; -2 (LUA_NOREF): none
	int32_t stored = -2;
	bool hasFixture = false;
	std::string fixture;                 // its name; the last config fixture of that name, as UseFixture picks
};

void SaveRule(const VetRuleSave& rule, Registry::Writer& out);
bool LoadRule(VetRuleSave& rule, Registry::Reader& in);

void Save(const VetState& state, Registry::Writer& out);
// false (refused) on another unit limit, a bad or repeated id, lists out of order, or a cut chunk. Whatever was in
// `state` before is gone either way.
bool Load(VetState& state, Registry::Reader& in);

} // namespace KT1::Core::Veterancy

#endif
