/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: two axes across a direction, square to it and to each other, as long as it is. No engine include.
//
// CSimpleParticleSystem spreads its particles round emitvector by up x (up.y, up.z, -up.x). That is square for (0, 1, 0), but
// shorter for a slanting direction, and nothing at all along (-1, 1, -1): there every particle flies in one line. A layer with
// evencone = true takes these axes instead; for (0, 1, 0) both give the same.

#ifndef KT1_EVEN_CONE_H
#define KT1_EVEN_CONE_H

#include <cmath>

namespace KT1::Core {

// V: a vector with x, y, z made from three floats. A direction without length gives none either.
template<class V> void EvenCone(const V& up, V& right, V& forward) {
	const float l = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
	if (!(l > 1e-6f)) {   // DESIGN
		right = forward = V{0.0f, 0.0f, 0.0f};
		return;
	}
	// up x (1, 0, 0), or up x (0, 0, 1) where up lies near the x axis
	const bool nearX = std::fabs(up.x) > 0.9f * l;   // DESIGN
	right = nearX ? V{up.y, -up.x, 0.0f} : V{0.0f, up.z, -up.y};
	const float r = l / std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
	right = V{right.x * r, right.y * r, right.z * r};
	forward = V{(up.y * right.z - up.z * right.y) / l, (up.z * right.x - up.x * right.z) / l, (up.x * right.y - up.y * right.x) / l};
}

} // namespace KT1::Core

#endif
