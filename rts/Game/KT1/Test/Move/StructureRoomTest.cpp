/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Playtest bug 32: a step near a building keeps the unit's half width from it (Core/Move/StructureRoom.h). Invented numbers.

#include <climits>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/Move/BoxContact.h"
#include "Game/KT1/Core/Move/StructureRoom.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Move;

namespace {
constexpr float SQ = 8, ROOM = 4.8f, LEAST = 3.9f;
const auto Round = [](float, float) { return ROOM; };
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
		StepWithRoom(x, z, dx, dz, 8, LEAST, SQ, Round, House);
		KT1_CHECK(std::sqrt(dx * dx + dz * dz) <= 0.501f);
		x += dx; z += dz;
		KT1_CHECK(Off(x, z) >= ROOM - 0.05f);
	}
	KT1_CHECK(n < 140);
}

KT1_CASE("ROOM-GAP", "a gap one square wide is passed in its middle; open ground leaves the step alone") {
	const auto walls = [](int x, int) { return x == -1 || x == 1; };   // free: 0..8
	float dx = 0, dz = 1;
	KT1_CHECK(StepWithRoom(3, 0, dx, dz, 8, LEAST, SQ, Round, walls));
	KT1_CHECK(dx > 0 && dz > 0);
	float x = 3, z = 0;
	for (int i = 0; i < 20; i++) {
		dx = 0; dz = 1;
		StepWithRoom(x, z, dx, dz, 8, LEAST, SQ, Round, walls);
		x += dx; z += dz;
	}
	KT1_CHECK(x >= 3.85f && x <= 4.15f && z > 18);
	dx = 0; dz = 1;
	KT1_CHECK(!StepWithRoom(100, 100, dx, dz, 8, LEAST, SQ, Round, House));
	KT1_CHECK(dx == 0 && dz == 1);
}

KT1_CASE("ROOM-HEAD-ON", "a step straight at a wall is left to the step rules, and one from inside a building too") {
	float dx = 1, dz = 0;
	KT1_CHECK(!StepWithRoom(-4.8f, 20, dx, dz, 8, LEAST, SQ, Round, House));
	KT1_CHECK(dx == 1 && dz == 0);
	KT1_CHECK(!StepWithRoom(20, 20, dx, dz, 8, LEAST, SQ, Round, House));
}

KT1_CASE("ROOM-GRAZE", "a line that passes right beside a corner is no wall ahead: the unit goes aside and on (L24031, t2_eng_y at -21.4:20.2)") {
	const auto room = [](float nx, float nz) { return BoxRoom(4, 5, 1, 0, nx, nz, 8); };
	float x = -12, z = 40.2f;   // the building's lower edge is z = 40
	int n = 0;
	for (; n < 120 && x < 45; n++) {
		float dx = 60 - x, dz = 40.2f - z;
		const float l = std::sqrt(dx * dx + dz * dz);
		dx *= 0.5f / l; dz *= 0.5f / l;
		StepWithRoom(x, z, dx, dz, 8, LEAST, SQ, room, House);
		x += dx; z += dz;
		if (x > -5 && x < 45) KT1_CHECK(z - 4 > 39.9f || x + 5 < 0.1f);   // its box clears the corner
	}
	KT1_CHECK(n < 120 + 1 && x > 40);
}

KT1_CASE("ROOM-LANE", "with the narrow room it takes a lane one square wide beside a wall, never over the lane's other side (PTH-008-E2, L24095)") {
	const auto wall = [](int x, int z) { return x == 0 && z >= 1 && z < 9; };   // the lane is z 0..8, a parked unit's side is z 0
	for (const float start : {4.0f, 4.8f, 7.5f}) {
		float x = -12, z = start;
		int n = 0;
		for (; n < 60 && x < 16; n++) {
			float dx = 40 - x, dz = 4 - z;
			const float l = std::sqrt(dx * dx + dz * dz);
			dx *= 0.9f / l; dz *= 0.9f / l;
			StepWithRoom(x, z, dx, dz, 8, LEAST, SQ, [](float, float) { return LEAST; }, wall);
			x += dx; z += dz;
			KT1_CHECK(z > 3.9f);
		}
		KT1_CHECK(n < 40);
	}
}

KT1_CASE("ROOM-WAIT", "a unit that gets nowhere for a second drops the room, and keeps it again three squares on (L24133)") {
	RoomWait w;
	KT1_CHECK(w.Keeps(100, 100, 5000, 30, SQ));        // the first step after standing: no old count
	KT1_CHECK(w.Keeps(103, 100, 5029, 30, SQ));
	KT1_CHECK(!w.Keeps(97, 100, 5030, 30, SQ));        // to and fro inside one square
	KT1_CHECK(!w.Keeps(100, 120, 5050, 30, SQ));
	KT1_CHECK(w.Keeps(100, 124, 5055, 30, SQ));
	KT1_CHECK(w.Keeps(100, 125, 5084, 30, SQ));
	KT1_CHECK(w.Keeps(100, 125, 5200, 30, SQ));        // it stood in between
	RoomWait slow;                                     // a slow one that gets on keeps it
	for (int f = 0; f < 300; f++) KT1_CHECK(slow.Keeps(f * 0.4f, 0, f, 30, SQ));
}

KT1_CASE("ROOM-PUSH", "a push takes a unit no nearer to a building than its room, along the wall it goes on; one away is whole") {
	const auto four = [](float, float) { return 4.0f; };
	float fx = 1, fz = 1;
	PushWithRoom(-4.5f, 20, fx, fz, 8, SQ, four, House);
	KT1_CHECK(std::fabs(fx - 0.5f) < 0.02f && fz == 1);
	fx = 1; fz = 1;
	PushWithRoom(-2, 20, fx, fz, 8, SQ, four, House);   // too near already: no nearer
	KT1_CHECK(std::fabs(fx) < 0.02f && fz == 1);
	fx = -1; fz = 0;
	PushWithRoom(-2, 20, fx, fz, 8, SQ, four, House);
	KT1_CHECK(fx == -1 && fz == 0);
	fx = 1; fz = 0.5f;
	PushWithRoom(20, 20, fx, fz, 8, SQ, four, House);   // inside: whole, or it never comes off (FAC-002-X, L24091)
	KT1_CHECK(fx == 1 && fz == 0.5f);
}

KT1_CASE("ROOM-WORKS-OUT", "one that stands too near a wall it drives along comes away from it as it goes on, a little each step") {
	float x = -1, z = 5, before = 1;
	for (int i = 0; i < 25; i++) {
		float dx = 0, dz = 1;
		KT1_CHECK(StepWithRoom(x, z, dx, dz, 8, LEAST, SQ, Round, House) == (before < ROOM - 0.01f));
		KT1_CHECK(dz > 0.8f && std::sqrt(dx * dx + dz * dz) <= 1.001f);
		x += dx; z += dz;
		KT1_CHECK(-x >= before - 1e-3f);
		before = -x;
	}
	KT1_CHECK(before > ROOM - 0.05f);
}

KT1_CASE("ROOM-MOUTH", "one that comes straight at the middle of a gap narrower than its room goes in, from either side of the middle too") {
	const auto walls = [](int x, int z) { return x != 0 && x > -6 && x < 6 && z >= 0 && z < 5; };   // free: 0..8 across, 40 long
	for (const float start : {1.0f, 4.0f, 7.5f}) {
		float x = start, z = -20;
		int n = 0;
		for (; n < 200 && z < 45; n++) {
			float dx = 4 - x, dz = 50 - z;   // to a point beyond, in line with the gap
			const float l = std::sqrt(dx * dx + dz * dz);
			dx /= l; dz /= l;
			StepWithRoom(x, z, dx, dz, 8, LEAST, SQ, [](float nx, float nz) { return BoxRoom(5, 7, 0, 1, nx, nz, 8); }, walls);
			x += dx; z += dz;
		}
		KT1_CHECK(n < 90);
	}
}

KT1_CASE("ROOM-BOX", "a box needs its half width beside a wall, its half length before one, and more than either at a corner it turns past") {
	const auto Near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
	KT1_CHECK(Near(BoxRoom(3, 5, 0, 1, 1, 0, 8), 3) && Near(BoxRoom(3, 5, 0, 1, 0, -1, 8), 5));
	KT1_CHECK(Near(BoxRoom(3, 5, 0, 1, 0.70710678f, 0.70710678f, 8), 5.656854f));
	KT1_CHECK(BoxRoom(9, 9, 0, 1, 1, 0, 8) == 8);
}

KT1_CASE("ROOM-REAR-REUSE", "a re-created pad cannot claim the old builder, even on the same frame") {
	// DESIGN: synthetic unit IDs are intentionally out of order.
	const int pad = 91, builder = 7;
	const std::vector<int> noScan;
	KT1_CHECK(EarlierPad(0, -1, 0, noScan, pad, builder));
	KT1_CHECK(EarlierPad(900, 12, 300, noScan, pad, builder));
	KT1_CHECK(!EarlierPad(900, 700, 300, noScan, pad, builder));
	KT1_CHECK(EarlierPad(INT_MIN, INT_MAX, INT_MIN, noScan, pad, builder));
	KT1_CHECK(!EarlierPad(INT_MIN, INT_MIN, INT_MAX, noScan, pad, builder));
	std::vector<int> active{65, pad, 2, builder, 17};
	KT1_CHECK(EarlierPad(-1, -1, -1, active, pad, builder));
	KT1_CHECK(EarlierPad(301, 300, 300, active, pad, builder));
	active.erase(active.begin() + 2);
	const auto restored = active;
	KT1_CHECK(EarlierPad(301, 300, 300, restored, pad, builder));
	active.erase(active.begin() + 1);
	active.push_back(pad);
	KT1_CHECK(!EarlierPad(301, 300, 300, active, pad, builder));
	const auto afterReuse = active;
	KT1_CHECK(!EarlierPad(301, 300, 300, afterReuse, pad, builder));
	active.push_back(1);
	KT1_CHECK(EarlierPad(301, 300, 300, active, pad, 1));
	KT1_CHECK(!EarlierPad(301, 300, 300, active, pad, pad));
}

KT1_CASE("ROOM-REAR-PAD", "reserve a turn only beside the pad crossed by this rear order") {
	KT1_CHECK(AcrossPad(0, 36, 0, -94, 20, 20));
	KT1_CHECK(AcrossPad(-36, 0, 102, 0, 20, 20));
	KT1_CHECK(!AcrossPad(0, 36, 0, 94, 20, 20));
	KT1_CHECK(!AcrossPad(0, 36, 94, 0, 20, 20));
	KT1_CHECK(!AcrossPad(0, 36, 0, -18, 20, 20));
	KT1_CHECK(!AcrossPad(0, 36, 24, -94, 20, 20));
	const auto side = ReturningAlong(24.19f, -8.14f, 0, -102, 20, 20, SQ);
	KT1_CHECK(side.Faces(1, 0) && !side.Faces(-1, 0) && !side.Faces(0.8f, 0.6f));
	KT1_CHECK(ReturningAlong(6, -24, 94, 0, 20, 20, SQ).Faces(0, -1));
	KT1_CHECK(!ReturningAlong(24, -17, 0, -94, 20, 20, SQ).Faces(1, 0));
	KT1_CHECK(!ReturningAlong(24, -6, 94, 0, 20, 20, SQ).Faces(1, 0));
	KT1_CHECK(!ReturningAlong(19, -6, 0, -94, 20, 20, SQ).Faces(1, 0));
	KT1_CHECK(!ReturningAlong(28, -6, 0, -94, 20, 20, SQ).Faces(1, 0));
	// L24518. A straight wall ends at x=40. A model cell reaches x=41.
	// Step through the measured approach until the ordinary rule clips.
	for (float heading: {-0.24937f, -0.26862f}) {
		const float fz = -std::sqrt(1.0f - heading * heading);
		for (bool departure: {false, true}) {
			float x = 45.15f, z = 16.0f;
			for (int step = 0; step < 9; ++step) {
				float dx = heading * 0.5f, dz = fz * 0.5f;
				const auto s = ReturningAlong(x + dx - 20, z + dz - 20, 0, -94, 20, 20, SQ);
				const auto room = [&](float nx, float nz) {
					if (departure && s.Faces(nx, nz)) return TurnRoom(3.4f, 3.6f, SQ);
					return BoxRoom(3.4f, 3.6f, heading, fz, nx, nz, SQ);
				};
				StepWithRoom(x, z, dx, dz, SQ, 3.4f, SQ, room, House, false);
				KT1_CHECK(dx * dx + dz * dz <= 0.2501f);
				x += dx; z += dz;
			}
			KT1_CHECK(z < 12);
			const float insideSample = x - 2.9f * std::fabs(fz) - 3.1f * std::fabs(heading);
			KT1_CHECK((insideSample >= 41.0f) == departure);
		}
	}
}

KT1_CASE("ROOM-TURN", "a compact unit coming back beside its factory leaves room to swing its corners past the wall") {
	const float radius = TurnRoom(3.4f, 3.6f, SQ);
	KT1_CHECK(radius > 4.95f && radius < 4.96f);
	KT1_CHECK(TurnRoom(3.4f, 7.5f, SQ) == 0.0f);
	const auto room = [radius](float, float) { return radius; };
	float x = 45.0f, z = 20.0f;
	for (int i = 0; i < 24; ++i) {
		float dx = -0.13f, dz = -0.48f;
		StepWithRoom(x, z, dx, dz, SQ, 3.4f, SQ, room, House);
		x += dx; z += dz;
		KT1_CHECK(x >= 40.0f + radius - 0.01f);
	}
	KT1_CHECK(z < 9.0f);
}

KT1_CASE("ROOM-GLANCE", "a long unit steered hard into a wall can pass its end without dropping to one lane") {
	const auto wall = [](int x, int z) { return x == 0 && z == 0; };
	for (const float side : {-1.0f, 1.0f}) {
		const float fx = side * 0.26f, fz = std::sqrt(1.0f - fx * fx);
		const auto room = [=](float nx, float nz) { return BoxRoom(4.12f, 6.26f, fx, fz, nx, nz, SQ); };
		const float start = 4.0f - 2.0f * side;
		float x = start, z = -room(0, -1);
		for (int i = 0; i < 7; ++i) {
			float dx = 0.55f * fx, dz = 0.55f * fz;
			StepWithRoom(x, z, dx, dz, SQ, LEAST, SQ, room, wall);
			KT1_CHECK(dx * dx + dz * dz <= 0.303f);
			x += dx; z += dz;
			KT1_CHECK(z <= -room(0, -1) + 0.01f);
		}
		KT1_CHECK((x - start) * side > 3.8f);
	}
}

KT1_CASE("WALL-ASIDE", "a long chassis beside the line of a gap it fits comes to the line and through; refused whole it stood there (arty-stands-in-base)") {
	// two buildings of 16, a lane of 8 between them: free from x 16 to 24
	const auto deepens = [](float x, float z, float dx, float dz) {
		const ContactBox root{x, 0.0f, z, 0.0f, 1.0f, 3.5f, 0.0f, 7.5f};
		const auto len = [](float squared) { return std::sqrt(squared); };
		return DeepensFixedContact(len, root, dx, dz, 8, 8, 8, 8) || DeepensFixedContact(len, root, dx, dz, 32, 8, 8, 8);
	};
	for (const float start: {17.5f, 20.0f, 22.5f}) {
		for (const bool aside: {false, true}) {
			float x = start, z = -12;
			for (int i = 0; i < 100; i++) {
				float dx = 0, dz = 0.6f;
				if (deepens(x, z, dx, dz) && !(aside && TurnOffWall(dx, dz, [&](float sx, float sz) { return !deepens(x, z, sx, sz); })))
					continue;
				KT1_CHECK(std::fabs(std::sqrt(dx * dx + dz * dz) - 0.6f) < 1e-3f);
				x += dx; z += dz;
			}
			KT1_CHECK((z > 24) == (aside || start == 20.0f));
		}
	}
	float dx = 0, dz = 1;
	KT1_CHECK(!TurnOffWall(dx, dz, [](float, float) { return false; }) && dx == 0 && dz == 1);
	KT1_CHECK(TurnOffWall(dx, dz, [](float, float z) { return z < 0.1f; }) && dx == -1 && dz == 0);   // the same side first
}
