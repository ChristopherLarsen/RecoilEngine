/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Playtest bug 32: a step near a building keeps the unit's half width from it (Core/Move/StructureRoom.h). Invented numbers.

#include <cmath>

#include "Game/KT1/Core/Move/StructureRoom.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Move;

namespace {
constexpr float SQ = 8, ROOM = 4.8f, LEAST = 3.9f;
bool House(int x, int z) { return x >= 0 && x < 5 && z >= 0 && z < 5; }   // 0..40 both ways
float Off(float x, float z) {
	const float dx = std::fmax(std::fmax(-x, x - 40), 0.0f), dz = std::fmax(std::fmax(-z, z - 40), 0.0f);
	return std::sqrt(dx * dx + dz * dz);
}
}

KT1_CASE("ROOM-CORNER", "a way that touches a building's corner is led round it with the unit's half width, and comes past") {
	float x = -20, z = 20;                // the line to (20, -20) passes the corner (0, 0)
	int n = 0;
	for (; n < 200 && (x < 19 || z > -19); n++) {
		float dx = 20 - x, dz = -20 - z;
		const float l = std::sqrt(dx * dx + dz * dz);
		dx *= 0.5f / l; dz *= 0.5f / l;
		StepWithRoom(x, z, dx, dz, ROOM, LEAST, SQ, House);
		KT1_CHECK(std::sqrt(dx * dx + dz * dz) <= 0.501f);
		x += dx; z += dz;
		KT1_CHECK(Off(x, z) >= ROOM - 0.05f);
	}
	KT1_CHECK(n < 140);
}

KT1_CASE("ROOM-GAP", "a gap one square wide is passed in its middle; open ground leaves the step alone") {
	const auto walls = [](int x, int) { return x == -1 || x == 1; };   // free: 0..8
	float dx = 0, dz = 1;
	KT1_CHECK(StepWithRoom(3, 0, dx, dz, ROOM, LEAST, SQ, walls));
	KT1_CHECK(dx > 0 && dz > 0);
	float x = 3, z = 0;
	for (int i = 0; i < 20; i++) {
		dx = 0; dz = 1;
		StepWithRoom(x, z, dx, dz, ROOM, LEAST, SQ, walls);
		x += dx; z += dz;
	}
	KT1_CHECK(x >= 3.85f && x <= 4.15f && z > 18);
	dx = 0; dz = 1;
	KT1_CHECK(!StepWithRoom(100, 100, dx, dz, ROOM, LEAST, SQ, House));
	KT1_CHECK(dx == 0 && dz == 1);
}

KT1_CASE("ROOM-HEAD-ON", "a step straight at a wall is left to the step rules, and one from inside a building too") {
	float dx = 1, dz = 0;
	KT1_CHECK(!StepWithRoom(-4.8f, 20, dx, dz, ROOM, LEAST, SQ, House));
	KT1_CHECK(dx == 1 && dz == 0);
	KT1_CHECK(!StepWithRoom(20, 20, dx, dz, ROOM, LEAST, SQ, House));
}
