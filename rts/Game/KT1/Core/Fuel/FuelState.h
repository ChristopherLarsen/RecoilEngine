/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel core: the state the rule keeps between calls, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept, per unit id, for the fuel-using unit the rule tracks at that id: the fuel, the gauge value last sent, the dock
// multiplier (-1: not docked), whether it is empty, the frame of its last step and the frame its state began (NO_FRAME:
// none), and whether the id has fuel state; the walk order (ids in order, one id may stand twice until it is renewed); the
// (kind, unit, value) events the gadget has not pulled yet; the low-fuel default the gadget pushed (SetLowDefault); whether
// the gadget drives the pass (Drive/Run: its saved Lua does not call Drive again after a load) and the last frame stepped.
// The rule's unit pointers are not saved: Save gets, per id, whether the rule's pointer was the unit holding the id at the
// save ("held"), and the rule binds exactly those ids to the loaded units; every other id gets no pointer, which compares
// unequal to every live unit as the stale pointer did.
// Only the ids whose state differs from a never-used id are written, in ascending order, so the bytes are deterministic.

#ifndef KT1_CORE_FUEL_FUELSTATE_H
#define KT1_CORE_FUEL_FUELSTATE_H

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Fuel {

constexpr uint32_t SAVE_VERSION = 2;        // DESIGN: bump when what State::Save writes changes (2: the walk order, frames, Drive)
constexpr size_t MAX_EVENTS = 3 * 131072;   // DESIGN: events held between pulls (the gadget pulls every frame): 3 an aircraft at the unit limit
constexpr int EVENT_KINDS = 5;              // DESIGN: event codes 1 empty, 2 fuel again, 3 low, 4 gauge, 5 gone (the Lua pull protocol)
constexpr int32_t NO_FRAME = std::numeric_limits<int32_t>::min();   // at / begun: no frame

// SPC-012 R3-R5: the pad rate starts at attachment. Only undocked time can accumulate between fuel passes.
float Advance(float level, float capacity, int32_t frames, int32_t fps, float undockedRate, float padRate);
// MOV-015: parked aircraft on water use the surface as their ground.
bool AboveSurface(float height, float terrain, float clearance);
// PARITY: faf-re CUnitMotion.cpp:658-661, 4715-4793. The fuel rate away from a pad, seconds of flight a second: on the ground, or
// hovering in place as a transport with cargo does, the ground rate; in flight 1 is burnt.
constexpr float UndockedRate(bool aboveSurface, bool hoversInPlace, float groundRate) { return aboveSurface && !hoversInPlace ? -1.0f : groundRate; }
// An explicit fuel write supersedes the pending batch, without moving a new unit's clock before its birth.
int32_t SetFrame(int32_t at, int32_t stepped);

struct State {
	std::vector<float> fuel, sent, mult;    // per unit id: seconds left, gauge last sent (-1: none), dock multiplier (-1: not docked)
	std::vector<char> empty;                // per unit id
	std::vector<int32_t> at, begun;         // per unit id: the frame of the last step, the frame the state began (NO_FRAME: none)
	std::vector<char> tracked;              // per unit id: has fuel state
	std::vector<int32_t> ord;               // the walk order
	std::vector<float> events;              // (kind, unit, value) triples since the last pull
	float lowDefault = 0.19f;               // DESIGN: fallback of gamedata/kt1/fuel.lua low_fraction; the rule sets it from its config
	bool luaDriven = false;                 // the gadget calls Run()
	int32_t stepped = -1;                   // the last frame stepped, -1: none

	size_t Size() const { return fuel.size(); }
	// to n ids, the new ones as never used; ids already there keep their state
	void Grow(size_t n) {
		fuel.resize(n, 0.0f); sent.resize(n, -1.0f); mult.resize(n, -1.0f); empty.resize(n, 0);
		at.resize(n, NO_FRAME); begun.resize(n, NO_FRAME); tracked.resize(n, 0);
	}
	// one event; dropped when the queue is full
	void Push(int kind, int32_t id, float v) {
		if (events.size() + 3 > MAX_EVENTS) return;   // DESIGN: one event is 3 numbers
		events.push_back(static_cast<float>(kind));
		events.push_back(static_cast<float>(id));
		events.push_back(v);
	}

	// held[id] != 0: the rule's pointer at id is the unit that holds the id now (an id past held.size() is not held)
	void Save(Registry::Writer& out, const std::vector<char>& held) const;
	// the saved state, in a game whose unit limit is maxUnits; heldIds: the ids to bind to their units, ascending.
	// False (refused) on bad data; the state is then not to be used.
	bool Load(Registry::Reader& in, size_t maxUnits, std::vector<int32_t>& heldIds);
};

} // namespace KT1::Core::Fuel

#endif
