/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <vector>

namespace KT1::Core::Lifecycle {

// 02-084. One registration may see several matching starts. The first unit
// reaching the requested share of health consumes it for the whole army.
struct BuildWatch {
	int team = -1;
	int def = -1;  // -1 includes all blueprints
	float fraction = 1.0f;
	struct Start { int unit, next; };
	std::vector<Start> starts;

	void Created(int id, int owner, int blueprint, int frame) {
		if (owner == team && (def == -1 || blueprint == def))
			starts.push_back({id, frame});
	}
	void Gone(int id) {
		std::erase_if(starts, [id](const Start& s) { return s.unit == id; });
	}
	template<class HealthFraction>
	int Ready(int frame, int period, HealthFraction health) {
		for (auto& start : starts) {
			if (frame < start.next) continue;
			if (health(start.unit, team) >= fraction) return start.unit;
			start.next = frame + period;
		}
		return -1;
	}
};

} // namespace KT1::Core::Lifecycle
