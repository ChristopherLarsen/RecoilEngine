/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass core: the state the rule keeps between calls, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept, per unit id: the cached moving flag (re-read only on the unit's slice frame), whether a pair is open with it as the
// light unit (cleared by the gadget's Closed), the last frame it counted as moving, and its place in the order the units
// appeared (0: not listed); the list of ground movers in the Lua list's order (walk; walkAt, each id's index in it + 1, is
// rebuilt from it on load); the units listed so far; the (light, heavy) pairs the gadget has not pulled yet; whether the
// gadget drives the pass (Drive/Run: its saved Lua does not call Drive again after a load, so the list Drive reset is not
// reset again) and the last frame stepped.
// The rule's unit pointers are not saved: Save gets, per id, whether the rule's pointer was the unit holding the id at the
// save ("held"), and the rule binds exactly those ids to the loaded units; every other id gets no pointer, which compares
// unequal to every live unit as the stale pointer did.
// Only the ids whose state differs from a never-used id are written, in ascending order, so the bytes are deterministic.

#ifndef KT1_CORE_OWNPASS_OWNPASSSTATE_H
#define KT1_CORE_OWNPASS_OWNPASSSTATE_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::OwnPass {

constexpr uint32_t SAVE_VERSION = 2;        // DESIGN: bump when what State::Save writes changes (2: the list, Drive)
constexpr size_t MAX_EVENTS = 2 * 65536;    // DESIGN: room for a pair of every unit; beyond it the light stays unopened

struct State {
	std::vector<char> moveRead, isOpen;     // per unit id
	std::vector<int32_t> movingAt;          // per unit id: the last frame the unit counted as moving, -1: none
	std::vector<int32_t> listed;            // per unit id: its place in the order the units appeared, 0: not listed
	std::vector<int32_t> walkAt;            // per unit id: its index in walk + 1, 0: not in it (not saved: rebuilt from walk)
	std::vector<int32_t> walk;              // the listed unit ids, in the Lua list's order
	int32_t appeared = 0;                   // units listed so far
	std::vector<int32_t> events;            // (light, heavy) pairs since the last pull
	bool luaDriven = false;                 // the gadget calls Run()
	int32_t stepped = -1;                   // the last frame stepped, -1: none

	size_t Size() const { return moveRead.size(); }
	// to n ids, the new ones as never used; ids already there keep their state
	void Grow(size_t n) { moveRead.resize(n, 0); isOpen.resize(n, 0); movingAt.resize(n, -1); listed.resize(n, 0); walkAt.resize(n, 0); }

	// held[id] != 0: the rule's pointer at id is the unit that holds the id now (an id past held.size() is not held)
	void Save(Registry::Writer& out, const std::vector<char>& held) const;
	// the saved state, in a game whose unit limit is maxUnits; heldIds: the ids to bind to their units, ascending.
	// False (refused) on bad data; the state is then not to be used.
	bool Load(Registry::Reader& in, size_t maxUnits, std::vector<int32_t>& heldIds);
};

} // namespace KT1::Core::OwnPass

#endif
