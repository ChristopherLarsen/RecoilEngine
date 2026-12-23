/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core: what a saved game keeps (LUA-FREE H06 pattern). No engine include.
//
// Saved: the missiles in flight (with a flare's redirect and delayed kill, a defence's redirect and return), each defender's guns with the step they are
// ready at and the missile each holds, the periods shared with the silo missile defence, the flares with their redirected counts, the charges
// with their deflected counts, and the interceptors in flight.
// Not saved: the weapon tables (rebuilt at Start). Refused: ids out of order, a gun of a def that does not defend, a flare
// of a def that does not flare, a charge of a def that does not charge, an interceptor of a def that launches none, a cut chunk.

#ifndef KT1_CORE_DEFENCE_DEFENCESAVE_H
#define KT1_CORE_DEFENCE_DEFENCESAVE_H

#include "Game/KT1/Core/Defence/DefenceState.h"
#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Defence {

constexpr uint32_t SAVE_VERSION = 7;   // DESIGN: bump when what SaveDefence writes changes (2: flares, missile redirects; 3: charges; 4: interceptors, lures; 5: a missile's return; 6: a missile's cap, a gun's target; 7: no ready step shared by a unit's guns)
constexpr uint32_t MIN_SAVE_VERSION = 5;   // DESIGN: the oldest read: its guns choose again, its missiles get the cap of the health they have left

void SaveDefence(const DefenceState& state, Registry::Writer& w);
bool LoadDefence(DefenceState& state, Registry::Reader& r, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::Defence

#endif
