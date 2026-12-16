/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the settle state a saved game keeps (LUA-FREE H06 part 2). No engine include.
//
// Between settles only (a save never falls inside one: Save asserts it). Kept: the ledger (every unit's standing state,
// the producer and upkeep lists), each army's window, spend and totals, the requests asked since the last settle, the
// last settle's grants and field writes, the values (SetValues), and the settlement's armies, rotation counters and
// accounting unit. Not kept: what a settle builds and clears (its request copy, standing list, parts, cursor).
// Load needs a step made by Init with the same unit and team counts, and refuses another.

#ifndef KT1_CORE_ECONOMY_ECONOMYSAVE_H
#define KT1_CORE_ECONOMY_ECONOMYSAVE_H

#include "Game/KT1/Core/Economy/EconomyStep.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Economy {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: 2 added infinite generators, 3 adds natural producers to the converter flag byte

struct SaveAccess {
	static void Save(const EconomyStep& step, Registry::Writer& out);
	static bool Load(EconomyStep& step, Registry::Reader& in);
};

} // namespace KT1::Core::Economy

#endif
