/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Rally: the driven factory exit (REQ FAC-002 v8 R8a to R8d, R13; ECO-012 v11 R3c, R3e; pack G0-FACEXIT release 1).
//
// A finished land unit at a factory with no rally set by its player, and not assisting another factory, is driven out on
// the script move type: its pose each frame is Core::Rally::PoseAt of a plan made at the release, so no pathfinder and no
// crowd avoidance touch it and every build at a clear exit takes one track (R8d). It replaces, for that case, the move-off
// order and the default-rally order of GroundExit.
// Left on today's behaviour (open with the Review team): a rally set by the player (OPEN-FAC2-1), the assisting factory's
// units (R10), and a lane that is not clear: when another unit stands on the path ahead the drive ends and the unit is
// ordered to the rest point under normal movement (FAC-002-U: it goes round). An order given to the unit while it is
// driven ends the drive too and is carried out.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>

#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/ScriptMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace RA = Core::Rally;

namespace {

constexpr float TICKS_PER_S = 10;                         // PARITY G0-FACEXIT header: ticks of the simulation, ten per second
constexpr float FRAMES_PER_TICK = GAME_SPEED / TICKS_PER_S;
constexpr float DEFAULT_RALLY_AHEAD = 5.0f;               // PARITY G0-FACEXIT [default_rally].offset_ahead (m MR-44)
constexpr float CORNER_ALONG = 3.405f;                    // PARITY G0-FACEXIT [exit_leg].farthest_offset [3.33, 3.48] (m MR-44): the middle
constexpr int32_t FIRST_MOVE_TICKS = 5;                   // PARITY G0-FACEXIT [exit_leg].first_move_ticks [5, 6] (m MR-44): the first
constexpr int32_t PIVOT_START_TICKS = 2;                  // DESIGN: fitted so the reversed first move is first_move_ticks_reversed 22 (m MR-44) for the first-tier tank (180 degrees at 90 per second, 20 ticks)
constexpr float SLOW_SPEED = 0.5f;                        // PARITY G0-FACEXIT [corner].slow_speed_threshold (map units per second)
constexpr int32_t SLOW_TICKS_TANK = 5;                    // PARITY G0-FACEXIT [corner].slow_ticks_tank_t1_A, _t2_A (m MR-44); DESIGN for land units not measured
constexpr int32_t SLOW_TICKS_TANK_X = 10;                 // PARITY G0-FACEXIT [corner].slow_ticks_tank_t1_X (m MR-44)
constexpr int32_t SLOW_TICKS_ENGINEER = 0;                // PARITY G0-FACEXIT [corner].slow_ticks_engineer_t1_A (m MR-44: turns while moving)
// rest points, map units from the factory centre on the map axes (x east, z south) with the exit on the east side
constexpr float REST_SOUTH_X = 0.28f, REST_SOUTH_Z = 5.73f;   // PARITY G0-FACEXIT [second_leg].rest_offset_tank (m MR-44; yaw 0)
constexpr float REST_SOUTH_ENG_X = 0.24f, REST_SOUTH_ENG_Z = 5.74f;   // PARITY G0-FACEXIT [second_leg].rest_offset_engineer (m MR-44; yaw 0)
constexpr float REST_NORTH_X = 2.09f, REST_NORTH_Z = -5.71f;  // PARITY G0-FACEXIT [facing].yaw_180_rest (m MR-44; every unit kind: DESIGN)
constexpr float REST_SIDE = 5.78f;                        // PARITY G0-FACEXIT [facing].yaw_90_rest, yaw_270_rest (m MR-44)
constexpr float LOOK_AHEAD = 16;                          // DESIGN: elmos of the path ahead that must be clear (two map units)
constexpr int32_t LOOK_STEP = 3;                          // DESIGN: frames between samples of the path ahead
constexpr int32_t LOOK_MAX = 90;                          // DESIGN: frames looked ahead at most
constexpr float NEAR = 48;                                // DESIGN: elmos searched round a sample (the widest units' footprints)

float Half(const CUnit& u) { return static_cast<float>(std::max(u.xsize, u.zsize)) * SQUARE_SIZE * 0.5f; }
float HalfMin(const CUnit& u) { return static_cast<float>(std::min(u.xsize, u.zsize)) * SQUARE_SIZE * 0.5f; }

int32_t SlowTicks(const UnitDef& d) {
	if (d.IsBuilderUnit()) return SLOW_TICKS_ENGINEER;
	if (d.name.rfind("t1_land_tank_x", 0) == 0) return SLOW_TICKS_TANK_X;   // DESIGN: the def name of the X faction's first-tier tank
	return SLOW_TICKS_TANK;
}

int32_t Frames(int32_t ticks) { return static_cast<int32_t>(std::floor(static_cast<float>(ticks) * FRAMES_PER_TICK + 0.5f)); }

void Pose(CUnit& u, const RA::DrivePose& p) {
	const float3 old = u.pos;
	const float3 at(p.x, CGround::GetHeightReal(p.x, p.z), p.z);
	u.Move(at, false);
	if (p.useHeading) u.SetHeading(static_cast<short>(p.heading), !u.upright, false, 0.0f);
	else u.SetHeading(GetHeadingFromVector(p.dx, p.dz), !u.upright, false, 0.0f);
	u.SetVelocityAndSpeed(at - old);
}

} // namespace

// true: the unit is driven out; false: GroundExit gives the orders
bool Rally::Drive(CUnit& u, const CUnit& fac) {
	const UnitDef& d = *u.unitDef;
	if (d.canfly || d.IsImmobileUnit() || u.moveDef == nullptr || u.moveType == nullptr || u.UsingScriptMoveType()) return false;
	const float maxSpeed = u.moveType->GetMaxSpeed();
	if (maxSpeed <= 0 || d.maxAcc <= 0 || d.maxDec <= 0) return false;
	float f1 = 0, f2 = 1;
	RA::Forward(fac.buildFacing, f1, f2);
	// R8a: the default rally ahead; the exit side is the factory's map-axis side point nearest it, the first listed on a tie
	const float rx = f1 * DEFAULT_RALLY_AHEAD * SQUARE_SIZE, rz = f2 * DEFAULT_RALLY_AHEAD * SQUARE_SIZE;
	float side = 0;
	bool has = false;
	float best = 0;
	for (const RA::ExitPoint& pt : ExitPoints(fac)) {
		const float px = pt.side * SQUARE_SIZE, pz = pt.fwd * SQUARE_SIZE;
		const float dd = (px - rx) * (px - rx) + (pz - rz) * (pz - rz);
		if (!has || dd < best) { has = true; best = dd; side = pt.side; }
	}
	if (!has) side = rx < 0 ? -1.0f : 1.0f;   // DESIGN: a factory without exit points leaves by the side of its rally, east when ahead
	if (side == 0) return false;
	const float sx = side < 0 ? -1.0f : 1.0f;
	RA::DriveFacts f;
	f.fx = fac.pos.x; f.fz = fac.pos.z;
	f.ux = u.pos.x; f.uz = u.pos.z;
	f.heading = u.heading;
	f.sideX = sx; f.sideZ = 0;
	f.axisHeading = GetHeadingFromVector(sx, 0);
	f.corner = fac.buildFacing % 2 == 0;   // R8a (c): a factory facing east or west faces its exit side, no corner
	f.cornerAlong = CORNER_ALONG * SQUARE_SIZE;
	const bool eng = d.IsBuilderUnit();
	if (fac.buildFacing == 2) { f.restX = sx * REST_NORTH_X * SQUARE_SIZE; f.restZ = REST_NORTH_Z * SQUARE_SIZE; }
	else if (f.corner) { f.restX = sx * (eng ? REST_SOUTH_ENG_X : REST_SOUTH_X) * SQUARE_SIZE; f.restZ = (eng ? REST_SOUTH_ENG_Z : REST_SOUTH_Z) * SQUARE_SIZE; }
	else { f.restX = sx * REST_SIDE * SQUARE_SIZE; f.restZ = 0; }
	f.edge = static_cast<float>(fac.xsize) * SQUARE_SIZE * 0.5f;   // R8b: the footprint edge on the exit side (move_off_end_offset)
	f.firstMove = Frames(FIRST_MOVE_TICKS);
	f.pivotStart = Frames(PIVOT_START_TICKS);
	f.slowFrames = Frames(SlowTicks(d));
	f.slowSpeed = SLOW_SPEED * SQUARE_SIZE / GAME_SPEED;
	f.motion.maxSpeed = maxSpeed;
	f.motion.accel = d.maxAcc;
	f.motion.brake = d.maxDec;
	f.motion.turnRate = d.turnRate;
	RA::DrivePlan p = RA::MakePlan(f, gs->GetLuaSimFrame());
	if (p.corner) p.h2 = GetHeadingFromVector(p.rx - p.cx, p.rz - p.cz);
	if (!Clear(u, p, 0)) return false;   // the lane is not clear: today's orders
	Doors::Order(u, CMD_STOP, {});
	u.EnableScriptMoveType();
	if (CScriptMoveType* smt = dynamic_cast<CScriptMoveType*>(u.moveType)) {
		smt->extrapolate = false;
		smt->trackGround = false;
	}
	state.driven[u.id] = p;
	Pose(u, RA::PoseAt(p, 0));
	return true;
}

// nothing but the unit itself, its factory and units being built stands on the next LOOK_AHEAD elmos of its path
bool Rally::Clear(const CUnit& u, const RA::DrivePlan& p, int32_t n) const {
	const RA::DrivePose here = RA::PoseAt(p, n);
	const float mine = HalfMin(u);
	for (int32_t k = LOOK_STEP; k <= LOOK_MAX; k += LOOK_STEP) {
		const RA::DrivePose s = RA::PoseAt(p, n + k);
		const float gone = std::sqrt((s.x - here.x) * (s.x - here.x) + (s.z - here.z) * (s.z - here.z));
		for (const int32_t id : Doors::InCylinder(s.x, s.z, NEAR)) {
			if (id == u.id) continue;
			const CUnit* o = Doors::Unit(id);
			if (o == nullptr || o->beingBuilt || o->unitDef->canfly) continue;
			if (o->unitDef->IsFactoryUnit() && std::abs(o->pos.x - p.x0) < Half(*o) && std::abs(o->pos.z - p.z0) < Half(*o)) continue;   // its own factory (R13)
			const float reach = mine + HalfMin(*o);
			const float dx = o->pos.x - s.x, dz = o->pos.z - s.z;
			if (dx * dx + dz * dz < reach * reach) return false;
		}
		if (gone >= LOOK_AHEAD || s.done) break;
	}
	return true;
}

void Rally::EndDrive(CUnit& u, bool toRest) {
	const auto it = state.driven.find(u.id);
	if (it == state.driven.end()) return;
	const RA::DrivePlan p = it->second;
	state.driven.erase(it);
	std::vector<Command> keep;
	const CCommandQueue& q = Doors::Queue(u);
	for (size_t i = 0; i < q.size(); ++i) keep.push_back(q.at(i));
	u.DisableScriptMoveType();
	u.SetVelocityAndSpeed(ZeroVector);
	if (!keep.empty()) {   // an order given while driven: carried out now on the ground move type
		for (size_t i = 0; i < keep.size(); ++i) {
			std::vector<float> params;
			for (size_t j = 0; j < keep[i].GetNumParams(); ++j) params.push_back(keep[i].GetParam(j));
			Doors::Order(u, keep[i].GetID(), params, i == 0 ? 0 : SHIFT_KEY);
		}
		return;
	}
	if (toRest) Doors::Order(u, CMD_MOVE, {p.rx, CGround::GetHeightReal(p.rx, p.rz), p.rz});
}

void Rally::DriveFrame(int32_t f) {
	std::vector<int32_t> ids;
	for (const auto& [id, p] : state.driven) ids.push_back(id);
	for (const int32_t id : ids) {
		CUnit* u = Doors::Living(id);
		if (u == nullptr) { state.driven.erase(id); continue; }
		const RA::DrivePlan p = state.driven[id];
		if (!Doors::Queue(*u).empty()) { EndDrive(*u, false); continue; }   // ordered while driven
		if (!u->UsingScriptMoveType()) u->EnableScriptMoveType();         // after a load
		if (CScriptMoveType* smt = dynamic_cast<CScriptMoveType*>(u->moveType)) { smt->extrapolate = false; smt->trackGround = false; }
		const int32_t n = f - p.start;
		if (!Clear(*u, p, n)) { EndDrive(*u, true); continue; }          // FAC-002-U: round the units standing on the path
		const RA::DrivePose pose = RA::PoseAt(p, n);
		Pose(*u, pose);
		if (pose.done) EndDrive(*u, false);
	}
}

} // namespace KT1
