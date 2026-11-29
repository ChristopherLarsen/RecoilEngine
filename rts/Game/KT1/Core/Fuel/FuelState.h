/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel core: the state the rule keeps between frames, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept, per unit id, for the fuel-using unit the rule tracks at that id (from its first frame or its first Get, Set or Dock):
// the fuel, the gauge value last sent, the dock multiplier (-1: not docked) and whether it is empty; the (kind, unit, value)
// events the gadget has not pulled yet; and the low-fuel default the gadget pushed (SetLowDefault).
// The rule's unit pointers are not saved: Save gets which ids still belong to the unit the state was made for, writes those,
// and the rule binds them to the loaded units. The state at any other id is not read again before Begin resets it (another
// unit, or none, holds the id), so a load that resets it gives the same frames.

#ifndef KT1_CORE_FUEL_FUELSTATE_H
#define KT1_CORE_FUEL_FUELSTATE_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Fuel {

constexpr uint32_t SAVE_VERSION = 1;        // DESIGN: bump when what State::Save writes changes
constexpr size_t MAX_EVENTS = 3 * 16384;    // DESIGN: events held between pulls (the gadget pulls every frame)
constexpr int EVENT_KINDS = 4;              // DESIGN: event codes 1 empty, 2 fuel again, 3 low, 4 gauge (the Lua pull protocol)

struct State {
	std::vector<float> fuel, sent, mult;    // per unit id: seconds left, gauge last sent (-1: none), dock multiplier (-1: not docked)
	std::vector<char> empty;                // per unit id
	std::vector<float> events;              // (kind, unit, value) triples since the last pull
	float lowDefault = 0.19f;               // DESIGN: fallback of gamedata/kt1/fuel.lua low_fraction; the rule sets it from its config

	size_t Size() const { return fuel.size(); }
	// to n ids, the new ones reset; ids already there keep their state
	void Grow(size_t n) { fuel.resize(n, 0.0f); sent.resize(n, -1.0f); mult.resize(n, -1.0f); empty.resize(n, 0); }
	// the unit at id is seen first: a full tank, nothing sent, not docked, not empty (as the gadget's UnitCreated)
	void Begin(size_t id, float capacity) { fuel[id] = capacity; sent[id] = -1.0f; mult[id] = -1.0f; empty[id] = 0; }
	// one event; dropped when the queue is full
	void Push(int kind, int32_t id, float v) {
		if (events.size() + 3 > MAX_EVENTS) return;   // DESIGN: one event is 3 numbers
		events.push_back(static_cast<float>(kind));
		events.push_back(static_cast<float>(id));
		events.push_back(v);
	}

	// held[id] != 0: the state at id belongs to the unit that holds the id now (held.size() == Size())
	void Save(Registry::Writer& out, const std::vector<char>& held) const;
	// the saved state, in a game whose unit limit is maxUnits; heldIds: the ids to bind to their units, ascending.
	// False (refused) on bad data; the state is then not to be used.
	bool Load(Registry::Reader& in, size_t maxUnits, std::vector<int32_t>& heldIds);
};

} // namespace KT1::Core::Fuel

#endif
