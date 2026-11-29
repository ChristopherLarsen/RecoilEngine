/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass core: the state the rule keeps between frames, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept, per unit id, for the unit that held the id at the rule's last frame: the cached moving flag (re-read only on the
// unit's slice frame), whether a pair is open with it as the light unit (cleared by the gadget's Closed), and the last frame
// it counted as moving; and the (light, heavy) pairs the gadget has not pulled yet.
// The rule's unit pointers are not saved: Save gets which ids still belong to the unit the state was made for, writes those,
// and the rule binds them to the loaded units. The state at any other id is reset before it is read again (another unit, or
// none, holds the id at the next frame), so a load that resets it gives the same frames.

#ifndef KT1_CORE_OWNPASS_OWNPASSSTATE_H
#define KT1_CORE_OWNPASS_OWNPASSSTATE_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::OwnPass {

constexpr uint32_t SAVE_VERSION = 1;        // DESIGN: bump when what State::Save writes changes
constexpr size_t MAX_EVENTS = 2 * 4096;     // DESIGN: pairs queued beyond this wait: the light stays unopened until a pull makes room

struct State {
	std::vector<char> moveRead, isOpen;     // per unit id
	std::vector<int32_t> movingAt;          // per unit id: the last frame the unit counted as moving, -1: none
	std::vector<int32_t> events;            // (light, heavy) pairs since the last pull

	size_t Size() const { return moveRead.size(); }
	// to n ids, the new ones reset; ids already there keep their state
	void Grow(size_t n) { moveRead.resize(n, 0); isOpen.resize(n, 0); movingAt.resize(n, -1); }
	void Reset(size_t id) { moveRead[id] = 0; isOpen[id] = 0; movingAt[id] = -1; }

	// held[id] != 0: the state at id belongs to the unit that holds the id now (held.size() == Size())
	void Save(Registry::Writer& out, const std::vector<char>& held) const;
	// the saved state, in a game whose unit limit is maxUnits; heldIds: the ids to bind to their units, ascending.
	// False (refused) on bad data; the state is then not to be used.
	bool Load(Registry::Reader& in, size_t maxUnits, std::vector<int32_t>& heldIds);
};

} // namespace KT1::Core::OwnPass

#endif
