/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core: what a saved game keeps (LUA-FREE H06 pattern). No engine include.
//
// Saved: the missiles in flight, each defender's guns with the step they are ready at, and the periods shared with the silo
// missile defence. Not saved: the weapon table (rebuilt at Start). Refused: ids out of order, a gun of a def that does not
// defend, a cut chunk.

#ifndef KT1_CORE_DEFENCE_DEFENCESAVE_H
#define KT1_CORE_DEFENCE_DEFENCESAVE_H

#include "Game/KT1/Core/Defence/DefenceState.h"
#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Defence {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what SaveDefence writes changes

void SaveDefence(const DefenceState& state, Registry::Writer& w);
bool LoadDefence(DefenceState& state, Registry::Reader& r);

} // namespace KT1::Core::Defence

#endif
