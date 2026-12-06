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
