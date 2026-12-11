/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Port 10-013, 10-014: where the pieces of a ring go around a structure. Offsets are from the structure's centre, elmos;
// a half size is half a footprint's width (x) or depth (z).
#pragma once
#include <utility>
#include <vector>

namespace KT1::Core::Input {

enum class Ring {
	Sides,       // one piece against the middle of each side
	Second,      // eight pieces round the Sides ones: one at each corner, one beyond each side's piece
	Perimeter,   // pieces edge to edge along all four sides
};

struct Half { float x = 0, z = 0; };

inline std::vector<std::pair<float, float>> RingSpots(Ring ring, Half target, Half piece) {
	const float x = target.x + piece.x, z = target.z + piece.z;
	if (ring == Ring::Sides) return {{0, -z}, {x, 0}, {0, z}, {-x, 0}};
	if (ring == Ring::Second) {
		const float fx = x + 2 * piece.x, fz = z + 2 * piece.z;
		return {{-x, -z}, {0, -fz}, {x, -z}, {fx, 0}, {x, z}, {0, fz}, {-x, z}, {-fx, 0}};
	}
	std::vector<std::pair<float, float>> spots;
	if (piece.x <= 0 || piece.z <= 0) return spots;
	// clockwise from the north west, so the builder walks round once
	for (float at = piece.x - target.x; at - piece.x < target.x; at += 2 * piece.x) spots.emplace_back(at, -z);
	for (float at = piece.z - target.z; at - piece.z < target.z; at += 2 * piece.z) spots.emplace_back(x, at);
	for (float at = target.x - piece.x; at + piece.x > -target.x; at -= 2 * piece.x) spots.emplace_back(at, z);
	for (float at = target.z - piece.z; at + piece.z > -target.z; at -= 2 * piece.z) spots.emplace_back(-x, at);
	return spots;
}

} // namespace KT1::Core::Input
