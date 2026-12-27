/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>

// Playtest bug 32 (owner 2026-12-26: "They should drive around the buildings and not directly through them"). A route is one square wide, so
// its line and a unit's turns may touch a building's corner with the unit's middle, half its body inside. A step near blocked squares is
// led out sideways until the middle keeps the unit's half width from them. All in elmos, square: the side of a map square.
namespace KT1::Core::Move {

struct RoomPlace {
	float x = 0.0f, z = 0.0f;
	bool clear = false;   // the room is kept there
};

// the place nearest (x, z) that keeps `room` from every square blocked(squareX, squareZ) is true for
template<typename Blocked>
RoomPlace KeepRoom(float x, float z, float room, float square, Blocked&& blocked)
{
	constexpr int TRIES = 6;          // DESIGN: a wall, a corner and what stands opposite, twice
	constexpr float EPS = 0.01f;
	for (int t = 0; t < TRIES; t++) {
		float least = room - EPS, nx = 0.0f, nz = 0.0f;
		bool found = false;
		const int x0 = int(std::floor((x - room) / square)), x1 = int(std::floor((x + room) / square));
		const int z0 = int(std::floor((z - room) / square)), z1 = int(std::floor((z + room) / square));
		for (int sz = z0; sz <= z1; sz++) {
			for (int sx = x0; sx <= x1; sx++) {
				const float dx = x - std::clamp(x, sx * square, (sx + 1) * square);
				const float dz = z - std::clamp(z, sz * square, (sz + 1) * square);
				const float d = std::sqrt(dx * dx + dz * dz);
				if (d >= least || !blocked(sx, sz))
					continue;
				least = d; nx = dx; nz = dz;
				found = true;
			}
		}
		if (!found)
			return {x, z, true};
		if (least < 1e-3f)
			return {x, z, false};   // the middle is on a blocked square: no way out is known from here
		x += nx / least * (room - least);
		z += nz / least * (room - least);
	}
	return {x, z, false};
}

// The step (dx, dz) from (x, z) led round blocked squares: `room` if there is that much, else `least` (what a gap one square wide leaves).
// No longer than asked. False: the step stays as it was (nothing near, no room, or it leads straight at the wall, which the step rules settle)
template<typename Blocked>
bool StepWithRoom(float x, float z, float& dx, float& dz, float room, float least, float square, Blocked&& blocked)
{
	const float len = std::sqrt(dx * dx + dz * dz);
	if (len <= 0.0f || room <= 0.0f)
		return false;
	RoomPlace to = KeepRoom(x + dx, z + dz, room, square, blocked);
	if (!to.clear && least < room)
		to = KeepRoom(x + dx, z + dz, least, square, blocked);
	if (!to.clear)
		return false;
	float sx = to.x - x, sz = to.z - z;
	if (std::fabs(sx - dx) + std::fabs(sz - dz) < 1e-4f)
		return false;
	const float got = std::sqrt(sx * sx + sz * sz);
	if (got > len) { sx *= len / got; sz *= len / got; }
	constexpr float LEAST_WAY = 0.02f;   // DESIGN: of the step asked for
	if (sx * dx + sz * dz < LEAST_WAY * len * len)
		return false;
	dx = sx; dz = sz;
	return true;
}

}
