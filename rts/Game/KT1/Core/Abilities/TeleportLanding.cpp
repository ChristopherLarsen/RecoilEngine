/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core: teleport landing search (port 13-064).

#include "Game/KT1/Core/Abilities/TeleportLanding.h"

#include <cmath>

namespace KT1::Core::Abilities {

Landing FindLanding(float x, float z, const std::function<bool(float, float)>& free, int probes, float step) {
	if (!std::isfinite(x) || !std::isfinite(z)) return {};
	int tried = 0;
	const auto at = [&](int i, int j, Landing& out) {
		if (tried >= probes) return false;
		++tried;
		const float px = x + static_cast<float>(i) * step, pz = z + static_cast<float>(j) * step;
		if (!free(px, pz)) return false;
		out = {true, px, pz};
		return true;
	};
	Landing out;
	if (at(0, 0, out)) return out;
	for (int r = 1; tried < probes; ++r) {
		for (int i = -r; i <= r; ++i) if (at(i, -r, out)) return out;          // top edge
		for (int j = -r + 1; j <= r; ++j) if (at(r, j, out)) return out;       // right edge
		for (int i = r - 1; i >= -r; --i) if (at(i, r, out)) return out;       // bottom edge
		for (int j = r - 1; j > -r; --j) if (at(-r, j, out)) return out;       // left edge
	}
	return out;
}

}
