/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Plants core: the state the rule keeps between frames, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept: one event queue per probe (1 trees: mov_trees; 2 plants: map_plants), the (unit, feature) contacts its gadget has not
// pulled yet. A pull takes the whole queue and clears it, so there is no reader position. Everything else the rule uses is
// read again from the sim each frame or made at Start from the defs.

#ifndef KT1_CORE_PLANTS_PLANTSSTATE_H
#define KT1_CORE_PLANTS_PLANTSSTATE_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Plants {

constexpr uint32_t SAVE_VERSION = 1;        // DESIGN: bump when what State::Save writes changes
constexpr int PROBES = 2;                   // DESIGN: event kind codes 1 tree, 2 plant
constexpr size_t MAX_EVENTS = 2 * 8192;     // DESIGN: contacts held between pulls per probe; more wait for the unit's next check

struct State {
	std::vector<int32_t> events[PROBES];    // per probe (kind - 1): (unit, feature) pairs since the last pull

	// one contact for probe kind (1 or 2); false when its queue is full
	bool Push(int kind, int32_t unit, int32_t feature) {
		std::vector<int32_t>& ev = events[kind - 1];
		if (ev.size() + 2 > MAX_EVENTS) return false;   // DESIGN: one event is 2 numbers
		ev.push_back(unit);
		ev.push_back(feature);
		return true;
	}

	void Save(Registry::Writer& out) const;
	// the saved queues, in a game whose unit and feature limits are maxUnits and maxFeatures; false (refused) on bad data
	bool Load(Registry::Reader& in, size_t maxUnits, size_t maxFeatures);
};

} // namespace KT1::Core::Plants

#endif
