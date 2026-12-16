/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Only view-authorized bounds enter the copy. No sim pointers, camera or GPU state.
// Draw positions belong to this exact draw frame. Never replay them in a later one.
#ifndef KT1_DRAWHOST_VISIBILITYFRAME_H
#define KT1_DRAWHOST_VISIBILITYFRAME_H

#include <cstdint>
#include <vector>

namespace KT1 {

struct VisibilityFrame {
	struct Bounds {
		int id;
		float x, y, z, radius;
	};

	void Init(int capacity) {
		units.clear();
		if (capacity > 0) units.reserve(capacity);
	}

	void Begin(uint32_t frame, int tick) {
		drawFrame = frame;
		step = tick;
		units.clear();
	}

	void Add(int id, bool hidden, bool inLos, float x, float y, float z, float radius) {
		if (!hidden && inLos) units.push_back({id, x, y, z, radius});
	}

	template<typename InView, typename Output>
	bool Cull(uint32_t frame, int tick, InView inView, Output& visible) const {
		visible.Clear();
		if (drawFrame != frame || step != tick) return false;
		for (const auto& u: units) {
			if (inView(u)) visible.Set(u.id);
		}
		return true;
	}

	uint32_t drawFrame = 0;
	int step = 0;
	std::vector<Bounds> units;
};

} // namespace KT1
#endif
