/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Move: what units ask for inside a threaded pass and the serial step after it does, in the same order on every PC.

#pragma once

#include <algorithm>
#include <mutex>
#include <vector>

namespace KT1::Core::Move {

class StepAsks {
public:
	void Add(int id) {   // any thread
		const std::lock_guard<std::mutex> lock(mutex);
		ids.push_back(id);
	}
	// serial: each asking unit once, ascending, whichever thread came first; the list is empty afterwards
	std::vector<int> Take() {
		std::vector<int> out;
		out.swap(ids);
		std::sort(out.begin(), out.end());
		out.erase(std::unique(out.begin(), out.end()), out.end());
		return out;
	}

private:
	std::mutex mutex;
	std::vector<int> ids;
};

} // namespace KT1::Core::Move
