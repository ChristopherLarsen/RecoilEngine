/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComQueryStamp.h.

#include "SupComQueryStamp.h"

namespace SupComQueryStamp {
	std::array<std::vector<int>, ThreadPool::MAX_THREADS> rows;

	void Init() {
		// assign, not resize: a new game in this process starts every stamp at 0 again
		for (auto& row: rows)
			row.assign(MAX_UNITS + MAX_FEATURES, 0);
	}
}
