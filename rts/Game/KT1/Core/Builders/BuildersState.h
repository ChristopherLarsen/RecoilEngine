/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders core: the state the rule keeps between calls, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept: which unit defs count as factories, as game_eco pushed them once (SetFactoryDefs, from its Initialize). The gadget
// does not push them again in a loaded game it has already set up, so they are saved. Everything else Busy() uses is read
// from the sim at the call.

#ifndef KT1_CORE_BUILDERS_BUILDERSSTATE_H
#define KT1_CORE_BUILDERS_BUILDERSSTATE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Builders {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what State::Save writes changes

struct State {
	std::vector<char> factoryDef;      // per unit def id (0 .. number of defs): the gadget's isFactoryDef

	// defs + 1 entries (def ids start at 1), none a factory: before the gadget pushes its list
	void Reset(size_t defs) { factoryDef.assign(defs + 1, 0); }
	// the gadget's list replaces the last one; ids outside the defs are ignored
	void SetFactories(const std::vector<int>& ids) {
		std::fill(factoryDef.begin(), factoryDef.end(), 0);
		for (const int d : ids)
			if (d >= 0 && d < static_cast<int>(factoryDef.size())) factoryDef[d] = 1;
	}
	bool IsFactory(int d) const { return d >= 0 && d < static_cast<int>(factoryDef.size()) && factoryDef[d] != 0; }

	void Save(Registry::Writer& out) const;
	// the saved list, into a state Reset to the same number of defs; false (refused) on another def count or bad data
	bool Load(Registry::Reader& in);
};

} // namespace KT1::Core::Builders

#endif
