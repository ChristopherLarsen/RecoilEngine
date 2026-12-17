/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// A single completed draw's viewer-filtered unit answers. The caller owns any
// synchronization. No interpolation, retention of old records or enumeration.
#ifndef KT1_DRAWHOST_STATUSFRAME_H
#define KT1_DRAWHOST_STATUSFRAME_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace KT1 {

struct StatusKey {
	uint32_t draw;
	int step;
	int team;
	int allyTeam;
	bool spectator;
	bool fullView;
	bool fullSelect;
	bool globalLos;

	bool operator==(const StatusKey&) const = default;
};

template<typename Value>
class StatusFrame {
public:
	void Init(int capacity) {
		values.clear();
		indices.assign(std::max(0, capacity), -1);
		values.reserve(indices.size());
	}

	void Begin(StatusKey key) {
		stamp = key;
		values.clear();
	}

	// Reject a malformed publication instead of exposing a partial table.
	bool Add(const Value& value) {
		const int id = value.id;
		if (id < 0 || id >= static_cast<int>(indices.size()) || Find(id)) return false;
		indices[id] = Count();
		values.push_back(value);
		return true;
	}

	int Count() const { return static_cast<int>(values.size()); }
	bool Matches(StatusKey key) const { return stamp == key; }

	// A miss leaves the caller's output untouched, as DrawView::Status does.
	bool Read(StatusKey key, int id, Value& out) const {
		if (!Matches(key)) return false;
		const Value* value = Find(id);
		if (value == nullptr) return false;
		out = *value;
		return true;
	}

private:
	const Value* Find(int id) const {
		if (id < 0 || id >= static_cast<int>(indices.size())) return nullptr;
		const int i = indices[id];
		// A previous publication can leave a stale index. Both bounds and
		// identity have to match the current dense array, even after ID reuse.
		return (i >= 0 && i < Count() && values[i].id == id) ? &values[i] : nullptr;
	}

	StatusKey stamp{};
	std::vector<int> indices;
	std::vector<Value> values;
};

} // namespace KT1
#endif
