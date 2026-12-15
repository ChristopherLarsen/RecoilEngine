/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_INPUT_CAMERA_POSITIONS_H
#define KT1_INPUT_CAMERA_POSITIONS_H

#include <cstddef>
#include <utility>
#include <vector>

namespace KT1::Core::Input {

// 19-025. Keep save-file order (oldest first). The player's cursor counts from
// the newest position. Adding a view doesn't move it. Both recall and a
// successful deletion advance it, but only recall wraps it to the front.
template<typename View>
struct CameraPositions {
	std::vector<View> saved;
	std::size_t cursor = 0;

	void Add(View view) { saved.push_back(std::move(view)); }

	const View* Next() {
		if (saved.empty()) {
			cursor = 0;
			return nullptr;
		}
		cursor = cursor >= saved.size() - 1 ? 0 : cursor + 1;
		return &saved[saved.size() - 1 - cursor];
	}

	void Remove() {
		if (cursor >= saved.size()) return;
		saved.erase(saved.end() - 1 - static_cast<std::ptrdiff_t>(cursor));
		++cursor;
	}
};

} // namespace KT1::Core::Input
#endif
