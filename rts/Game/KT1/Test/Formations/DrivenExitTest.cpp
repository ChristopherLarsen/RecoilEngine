/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core cases: the driven factory exit (DrivenExit.h; REQ FAC-002 v8 R8a to R8d, ECO-012 v11 R3c). Invented
// factory and unit; elmos and frames, 30 frames a second.

#include <cmath>

#include "Game/KT1/Core/Rally/DrivenExit.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Rally;

namespace {

DriveFacts South() {
	DriveFacts f;
	f.fx = 1000; f.fz = 1000;
	f.ux = 1000; f.uz = 1002.88f;   // build point 0.36 map units ahead
	f.heading = 16384;              // facing east, the exit side
	f.axisHeading = 16384;
	f.corner = true;
	f.cornerAlong = 27.24f;
	f.restX = 2.24f; f.restZ = 45.84f;
	f.edge = 20;
	f.firstMove = 15; f.pivotStart = 6; f.slowFrames = 15; f.slowSpeed = 4.0f / 30;
	f.motion = {27.2f / 30, 27.2f / 900, 27.2f / 900, 16384.0f / 30};
	return f;
}

} // namespace

KT1_CASE("RALLY-DRIVE-1", "trapezoid: 3.4 map units at accel 3.4 and top speed 3.4 is a triangle of 2 s; half way at 1 s") {
	const float v = 27.2f / 30, a = 27.2f / 900;
	KT1_CHECK(std::fabs(TrapezoidFrames(27.2f, v, a, a) - 60) < 0.01f);
	KT1_CHECK(std::fabs(TrapezoidAt(27.2f, v, a, a, 30) - 13.6f) < 0.01f);
	KT1_CHECK(TrapezoidAt(27.2f, v, a, a, 61) == 27.2f);
}

KT1_CASE("RALLY-DRIVE-2", "FAC-002 v8 R8b: no displacement before first_move; on the centre line by the footprint edge; corner then rest point") {
	const DrivePlan p = MakePlan(South(), 100);
	KT1_CHECK_EQ(p.wait, 15);
	const DrivePose w = PoseAt(p, 14);
	KT1_CHECK(w.x == 1000 && w.z == 1002.88f);
	bool edgeSeen = false;
	for (int32_t n = 15; n < 200; ++n) {
		const DrivePose o = PoseAt(p, n);
		if (!edgeSeen && o.x - 1000 >= 20) {
			edgeSeen = true;
			KT1_CHECK(std::fabs(o.z - 1000) < 0.01f);   // drifted onto the centre line
		}
	}
	KT1_CHECK(edgeSeen);
	const DrivePose end = PoseAt(p, PlanFrames(p));
	KT1_CHECK(end.done);
	KT1_CHECK(std::fabs(end.x - 1002.24f) < 0.01f && std::fabs(end.z - 1045.84f) < 0.01f);
	KT1_CHECK(std::abs(PlanFrames(p) - 165) <= 6);   // G0-FACEXIT stop_ticks_tank_t1_A 55 ticks, within two ticks
}

KT1_CASE("RALLY-DRIVE-3", "FAC-002 v8 R8d: the pose is a function of the plan and the frame (a saved plan gives the same track)") {
	const DrivePlan a = MakePlan(South(), 0), b = MakePlan(South(), 500);
	for (int32_t n = 0; n < 200; n += 7) {
		const DrivePose x = PoseAt(a, n), y = PoseAt(b, n);
		KT1_CHECK(x.x == y.x && x.z == y.z && x.done == y.done);
	}
}

KT1_CASE("RALLY-DRIVE-CORNER", "playtest bug 32: the last leg clears the building, so the corner lies farther out; beside or behind the building there is none") {
	constexpr float HALF = 20, ROOM = 3.3f, LEAST = 27.24f, MOST = 64;
	const float out = CornerPast(2.24f, 45.84f, HALF, HALF, ROOM, LEAST, MOST);
	KT1_CHECK(out > LEAST && out < 48);
	KT1_CHECK_EQ(CornerPast(2.24f, -45.84f, HALF, HALF, ROOM, LEAST, MOST), out);
	for (float t = 0; t <= 1; t += 0.01f) {   // every point of the leg keeps the room
		const float x = out + (2.24f - out) * t, z = 45.84f * t;
		const float dx = std::fmax(0.0f, x - HALF), dz = std::fmax(0.0f, z - HALF);
		KT1_CHECK(std::sqrt(dx * dx + dz * dz) >= ROOM - 0.01f);
	}
	KT1_CHECK_EQ(CornerPast(100, 5, HALF, HALF, ROOM, LEAST, MOST), LEAST);   // straight on from the exit: the measured corner
	KT1_CHECK(CornerPast(-48, 16, HALF, HALF, ROOM, LEAST, MOST) < 0);        // across the building
	KT1_CHECK(CornerPast(-300, 40, HALF, HALF, ROOM, LEAST, MOST) < 0);
}

KT1_CASE("RALLY-DRIVE-SHORT", "FAC-002 U: the second unit stops 2 map units short of the one on its rest point, on the same way") {
	// PARITY G0-FACEXIT [script_rally] first_rest (-0.01, 15.81), second_rest (-0.02, 13.76): a rally 15 ahead, the corner 3.405 east
	float x = -0.01f * 8, z = 15.81f * 8;
	const float cx = 3.405f * 8;
	KT1_CHECK(StopShort(cx, 0, -0.01f * 8, 15.81f * 8, 8, 16, x, z));
	KT1_CHECK(std::fabs(z - 13.76f * 8) < 1);
	KT1_CHECK(std::fabs((x + 0.08f) / (z - 15.81f * 8) - (cx + 0.08f) / (-15.81f * 8)) < 0.001f);   // still on the line from the corner
	// 50 ahead: 49.81, then 47.77
	x = 0; z = 49.81f * 8;
	KT1_CHECK(StopShort(cx, 0, 0, 49.81f * 8, 8, 16, x, z) && std::fabs(z - 47.77f * 8) < 1);
	// a unit beside the point leaves it free; a corner nearer than that leaves no room
	x = 0; z = 100;
	KT1_CHECK(!StopShort(cx, 0, 8, 100, 8, 16, x, z) && x == 0 && z == 100);
	KT1_CHECK(!StopShort(4, 90, 0, 100, 8, 16, x, z) && x == 0 && z == 100);
}

KT1_CASE("RALLY-DRIVE-ROUND", "OURS-FAC-OVERLAP: a tank whose straight way leads over a standing one goes by a point beside it") {
	// the fourth tank out and the second at rest, elmos from the factory (L22444)
	float x = 0, z = 0;
	KT1_CHECK(SidePoint(15.6f, 21.2f, -10.5f, 46.6f, 11.0f, 29.8f, 4, 9, 1, 0, x, z));
	KT1_CHECK(std::fabs(x - 4.7f) < 0.2f && std::fabs(z - 23.4f) < 0.2f);   // on the side its line passed
	KT1_CHECK(!SidePoint(15.6f, 21.2f, -2.2f, 30.9f, 11.0f, 29.8f, 4, 9, 1, 0, x, z));   // the fifth passes by
	KT1_CHECK(!SidePoint(0, 0, 0, 50, 0, 60, 4, 9, 1, 0, x, z));    // beyond the goal
	KT1_CHECK(!SidePoint(0, 0, 0, 50, 0, -5, 4, 9, 1, 0, x, z));    // behind
	KT1_CHECK(!SidePoint(0, 0, 0, 0, 0, 0, 4, 9, 1, 0, x, z));      // no way to go
	KT1_CHECK(SidePoint(0, 0, 50, 0, 25, 0, 4, 9, 1, 0, x, z) && x == 25 && z == -9);   // dead on
	// moved on round it toward the goal, as far from it as before: out of the factory's squares (28 from its middle), where the fifth drives too
	KT1_CHECK(SidePoint(15.6f, 21.2f, -10.5f, 46.6f, 11.0f, 29.8f, 4.4f, 11.8f, 1, 0, x, z) && z < 28);
	KT1_CHECK(SidePoint(15.6f, 21.2f, -10.5f, 46.6f, 11.0f, 29.8f, 4.4f, 11.8f, 0.76604444f, 0.64278761f, x, z) && z > 28 && z < 30);
	KT1_CHECK(std::fabs(std::hypot(x - 11.0f, z - 29.8f) - 11.8f) < 0.01f);
}

KT1_CASE("RALLY-DRIVE-4", "FAC-002 v8 R8a (c), (d): facing the exit side, no corner; built facing away, it pivots before it moves") {
	DriveFacts f = South();
	f.corner = false;
	f.ux = 1002.88f; f.uz = 1000;
	f.restX = 46.24f; f.restZ = 0;
	const DrivePlan p = MakePlan(f, 0);
	KT1_CHECK(!p.corner);
	const DrivePose end = PoseAt(p, PlanFrames(p));
	KT1_CHECK(end.done && std::fabs(end.x - 1046.24f) < 0.01f && end.z == 1000);
	DriveFacts r = South();
	r.heading = -16384;   // facing west: 180 degrees at 90 per second, 60 frames, from frame 6
	const DrivePlan q = MakePlan(r, 0);
	KT1_CHECK_EQ(q.wait, 66);   // G0-FACEXIT first_move_ticks_reversed 22
	KT1_CHECK(PoseAt(q, 65).x == 1000);
}
