/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost: a serial pass over the movers that asks the memory for the next few units' data while it works on this one
// (match option kt1crowdfast 512). Other threads wrote those units a moment ago, so each first read waits for memory. The requests
// are hints: they change no value. Engine-free.

#ifndef KT1_CORE_MOVE_FETCH_AHEAD_H
#define KT1_CORE_MOVE_FETCH_AHEAD_H

#include <cstddef>
#include <vector>

namespace KT1::Core::Move {

inline void Fetch(const void* p)
{
#if defined(__GNUC__) || defined(__clang__)
	__builtin_prefetch(p);
#else
	(void)p;
#endif
}

// the units of a pass, in its order. Each unit is asked for in STAGES steps, one a unit, because a later one follows a pointer
// that an earlier one fetched
class AheadList {
public:
	static constexpr int STAGES = 3;

	void Begin(bool isOn) { ids.clear(); at = 0; on = isOn; }
	bool On() const { return on; }
	void Add(int id) { ids.push_back(id); }

	// the pass has come to this unit: ask(stage, id) for the units after it. A unit that was not added asks for nothing
	template<class Ask> void At(int id, const Ask& ask)
	{
		if (!on || at >= ids.size() || ids[at] != id)
			return;
		for (int stage = 0; stage < STAGES; ++stage) {
			const size_t next = at + size_t(STAGES - stage);
			if (next < ids.size())
				ask(stage, ids[next]);
		}
		++at;
	}

private:
	std::vector<int> ids;
	size_t at = 0;
	bool on = false;
};

} // namespace KT1::Core::Move

#endif
