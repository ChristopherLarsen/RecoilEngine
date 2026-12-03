/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: what a saved game keeps of system Targeting (LUA-FREE H06 pattern). No engine include.
//
// Saved between steps (the engine saves between frames):
//   TargetState  every unit's record in slot order (so a loaded index gives every unit its old slot): its guns' targets
//                and scan steps, its focus, the damage flying at it, its last Allow answer and its command gunner; the
//                command gunner list; the shots in flight in ascending projectile id.
//   RuleSave     what the gadgets handed over at their Initialize, which a loaded game's Lua does not hand again (its
//                synced code is not run on a load): whether cmb_targeting asks the order check at its place (AtPlace) and
//                whether unit_cmd_gun steps the command guns (CallsStepGuns), and the five values a
//                fixture's SetRules may have changed.
// Not saved: the defs, ranks and params (rebuilt by LoadConfig and Start from the config and the unit defs); the check
// mode's pre-game call list (empty once the game runs; a save before step 0 is refused by Save writing a flag Load refuses).

#ifndef KT1_CORE_TARGETING_TARGETSAVE_H
#define KT1_CORE_TARGETING_TARGETSAVE_H

#include <cstdint>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/Targeting/TargetState.h"

namespace KT1::Core::Targeting {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when what SaveTargeting writes changes

struct RuleSave {
	bool atPlace = false;
	bool luaStepsGuns = false;
	bool preGamePending = false;   // check mode's pre-game calls not yet replayed: such a save is refused at load
	float engageInsetMu = 0, retargetSkipS = 0, overkillFactor = 0;   // the config's values as SetRules left them
	int32_t scanExtraTicks = 0;
	bool lineFriends = false;
};

void SaveTargeting(const TargetState& state, const RuleSave& rule, Registry::Writer& out);
// Needs a state just made by Init with the same unit limit; refuses another, a pending pre-game list, ids or slots out of
// range, refusal codes out of range, shots out of order and a cut or overlong chunk. On false the state is not to be used.
bool LoadTargeting(TargetState& state, RuleSave& rule, Registry::Reader& in);

} // namespace KT1::Core::Targeting

#endif
