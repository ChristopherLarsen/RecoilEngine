/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost (match option kt1hashonce): inside the ground movement step a ground mover's place, facing and heading are written
// without the sync checksum at each write; at the end of the step each unit so written is hashed once, in the step's own order. The
// checksum then does not depend on which thread wrote a unit, or when. Another checksum than without it: one choice for all clients.
// A difference inside the step shows at its end. Engine-free.

#ifndef KT1_CORE_MOVE_HASH_ONCE_H
#define KT1_CORE_MOVE_HASH_ONCE_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace KT1::Core::Move {

class HashOnce {
public:
	// ids: every id is below it. Between Begin and End only units given to Add are taken
	void Begin(size_t ids)
	{
		of.assign(ids, nullptr);
		written.assign(ids, 0);
		order.clear();
		on = true;
	}
	void Add(int id, const void* object)
	{
		of[id] = object;
		order.push_back(id);
	}
	// whether this write of the object goes without the checksum: then it is marked for End. Any thread, for its own unit.
	// The object is compared, for units and features have ids of their own
	bool Takes(int id, const void* object)
	{
		if (!on || id < 0 || size_t(id) >= of.size() || of[id] != object)
			return false;
		written[id] = 1;
		return true;
	}
	// the mark of an object given to Add, for a step that is worked out and taken back (StepAhead.h); null for any other
	uint8_t* MarkOf(int id, const void* object)
	{
		return (!on || id < 0 || size_t(id) >= of.size() || of[id] != object)? nullptr: &written[id];
	}
	// hash(object) for each unit written since Begin, in the order they were added
	template<class Hash> void End(const Hash& hash)
	{
		on = false;
		for (const int id: order) {
			if (written[id] != 0)
				hash(of[id]);
		}
	}
	bool On() const { return on; }

private:
	bool on = false;
	std::vector<const void*> of;
	std::vector<uint8_t> written;   // a byte each: threads write neighbours'
	std::vector<int> order;
};

inline HashOnce hashOnce;

enum HashOnceBits : int { HASH_ONCE = 1, HASH_HEADINGS = 2, HASH_CHECK = 4, HASH_STEPS = 8, HASH_LOOKS = 16 };

} // namespace KT1::Core::Move

#endif
