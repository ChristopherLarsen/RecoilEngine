/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Retain the first quad encounter of each visible unit. The bit set is for membership only.

#ifndef KT1_DRAWHOST_VISIBLE_UNIT_ORDER_H
#define KT1_DRAWHOST_VISIBLE_UNIT_ORDER_H

#include <vector>

#include "IdBits.h"

namespace KT1 {

class VisibleUnitOrder {
public:
	void Begin(int capacity) {
		if (visited.Capacity() != capacity) visited.Init(capacity);
		else visited.Clear();
		ids.clear();
	}

	template<typename Visible>
	void Visit(int id, Visible visible) {
		if (visited.Set(id) && visible()) ids.push_back(id);
	}

	const std::vector<int>& Ids() const { return ids; }

private:
	IdBits visited;
	std::vector<int> ids;
};

} // namespace KT1

#endif
