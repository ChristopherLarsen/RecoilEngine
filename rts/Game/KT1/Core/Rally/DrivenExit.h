/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core: the driven factory exit (REQ FAC-002 v8 R8a to R8d, ECO-012 v11 R3c, R3e; pack G0-FACEXIT release 1).
//
// A finished land unit at a factory with no player rally is driven along a fixed path, not ordered: on a clear lane no
// pathfinder and no crowd avoidance touch it, so five builds give one track (R8d). The path, in elmos and frames:
//   wait   the first displacement comes `firstMove` frames after the release; a unit built facing away from the exit side
//          pivots on the spot first (R8a (d)), from `pivotStart`, at its turn rate;
//   leg 1  from the build point along the exit axis to the corner, accelerating and braking (trapezoid), drifting onto
//          the factory's centre line by the footprint edge (R8b);
//   corner a dwell so the unit spends the measured ticks slow (R8c, per unit and factory; no order ends there);
//   leg 2  straight to the rest point (R8c).
// A facing whose exit side lies straight ahead has no corner: leg 1 ends at the rest point (R8a (c)).
// The pose is a pure function of the plan and the frame since the release, so a save keeps only the plan. No engine include.

#ifndef KT1_CORE_RALLY_DRIVEN_EXIT_H
#define KT1_CORE_RALLY_DRIVEN_EXIT_H

#include <cstdint>

namespace KT1::Core::Rally {

// the unit's own motion, elmos and frames (its unit def)
struct DriveMotion {
	float maxSpeed = 0;    // elmos per frame
	float accel = 0;       // elmos per frame per frame
	float brake = 0;
	float turnRate = 0;    // heading units (65536 a turn) per frame
	template<class A> void Walk(A& a) { a(maxSpeed, accel, brake, turnRate); }
};

// what the rule knows at the release; elmos, frames, heading units
struct DriveFacts {
	float fx = 0, fz = 0;          // factory centre
	float ux = 0, uz = 0;          // the unit at the release (the build point)
	int32_t heading = 0;           // the unit's heading at the release
	int32_t axisHeading = 0;       // the heading along the exit side (the rule reads it from the engine)
	float sideX = 1, sideZ = 0;    // the exit side, a unit vector on a map axis
	bool corner = true;            // R8a (c): false when the factory faces the exit side
	float cornerAlong = 0;         // corner distance from the factory centre along the exit side
	float restX = 0, restZ = 0;    // rest point, offset from the factory centre
	float edge = 0;                // footprint edge distance from the centre along the exit side (lateral drift ends there)
	int32_t firstMove = 0;         // frames, release to first displacement for a unit that faces the exit side
	int32_t pivotStart = 0;        // frames, release to the start of an on-the-spot pivot
	int32_t slowFrames = 0;        // frames slow at the corner (measured, under `slowSpeed`)
	float slowSpeed = 0;           // elmos per frame
	DriveMotion motion;
};

struct DrivePlan {
	int32_t start = 0;             // the release frame
	float x0 = 0, z0 = 0;          // start
	int32_t h0 = 0, h1 = 0;        // heading at the release, heading of leg 1
	int32_t wait = 0;              // frames before leg 1
	int32_t pivotStart = 0;        // frames, release to the start of the pivot
	int32_t h2 = 0;                // heading of leg 2 (the rule sets it from the engine)
	float ax = 1, az = 0;          // leg 1 axis
	float latD = 0;                // the start offset across the axis from the leg 1 line
	float edgeAlong = 0;           // leg 1 distance at which the drift is done
	float len1 = 0;                // leg 1 length along the axis
	float cx = 0, cz = 0;          // corner (leg 1 end)
	bool corner = true;
	int32_t dwell = 0;             // frames at the corner
	float rx = 0, rz = 0;          // rest point, world
	float len2 = 0;
	DriveMotion motion;
	template<class A> void Walk(A& a) { a(start, x0, z0, h0, h1, wait, pivotStart, h2, ax, az, latD, edgeAlong, len1, cx, cz, corner, dwell, rx, rz, len2, motion); }
};

struct DrivePose {
	float x = 0, z = 0;            // world
	float dx = 0, dz = 1;          // facing direction (not normalised)
	int32_t heading = 0;
	bool useHeading = false;       // true: `heading` holds (wait and pivot); false: face along dx, dz
	bool moving = false;
	bool done = false;             // at rest at the rest point
};

DrivePlan MakePlan(const DriveFacts& f, int32_t startFrame);
// frames from the release until the unit rests
int32_t PlanFrames(const DrivePlan& p);
// the pose `n` frames after the release (n >= 0)
DrivePose PoseAt(const DrivePlan& p, int32_t n);

// playtest bug 32: how far out of the exit's edge the corner lies so that the leg from there to the rest point keeps `clear` off the building.
// Elmos from its centre, along the exit's axis and across it: the rest point (along, across), the building's half sides, the nearest and the
// farthest corner. Negative: no such corner, the rest point lies beside the building or behind it
float CornerPast(float restAlong, float restAcross, float halfAlong, float halfAcross, float clear, float least, float most);

// a rest point (rx, rz) that a standing unit at (sx, sz) covers, their places meeting within `touch` on both axes: the last leg, from
// (cx, cz), then ends where the unit is `gap` from it on one axis. True: (rx, rz) moved back along the leg; false: free, or no room on the leg
bool StopShort(float cx, float cz, float sx, float sz, float touch, float gap, float& rx, float& rz);

// the straight way from (ux, uz) to (gx, gz) leads over a unit standing at (sx, sz): its line passes within `over` of the unit's middle.
// (wx, wz): the point beside it, `clear` from its middle, on the side the line passes (dead on: the left), moved on round the unit toward the goal by the angle
// of that cosine and sine (given, not worked out here: std::cos differs between platforms, and the point is synced). False: the way is free
bool SidePoint(float ux, float uz, float gx, float gz, float sx, float sz, float over, float clear, float turnCos, float turnSin, float& wx, float& wz);

// a 1-D move from rest to rest over `len` (trapezoid, or triangle when short): distance after `t` frames, and the frames it takes
float TrapezoidAt(float len, float vmax, float accel, float brake, float t);
float TrapezoidFrames(float len, float vmax, float accel, float brake);

} // namespace KT1::Core::Rally

#endif
