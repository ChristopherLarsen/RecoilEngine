/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelMemory: what another native system reads of an army's remembered structures.

#ifndef KT1_RULES_INTEL_MEMORY_API_H
#define KT1_RULES_INTEL_MEMORY_API_H

#include <map>

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"

namespace KT1::IntelMemoryApi {

// nullptr: the rule is off or the army has no record yet
const std::map<int, Core::IntelMemory::Record>* Records(int allyTeam);
// the memory itself and its unit reads, for the rule that drives it (IntelCoverage); nullptr: the rule is not on
Core::IntelMemory::Memory* Get();
const Core::IntelMemory::Units* UnitReads();

} // namespace KT1::IntelMemoryApi

#endif
