/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Rally: the driven factory exit (REQ FAC-002 v9 R8a to R8f, R13, R14; ECO-012 v11 R3c, R3e; pack G0-FACEXIT release 2).
//
// A finished land unit at a factory with no rally, or a rally set by script (R8e), and not assisting another factory, is driven out on
// the script move type: its pose each frame is Core::Rally::PoseAt of a plan made at the release, so no pathfinder and no
// crowd avoidance touch it and every build at a clear exit takes one track (R8d). It replaces, for that case, the move-off
// order and the default-rally order of GroundExit.
// A rally set by script keeps the default first leg and corner, then goes straight to the rally (R8e); one beside the factory or behind it
// is under normal movement from the corner on, which goes round the building (playtest bug 32). Left on today's
// behaviour: a rally set by the player (ECO-012 v11 R3d until OPEN-FAC2-1 is settled) and the assisting factory's units (R10).
// R14 / FAC-002-U: when another unit or a wall stands on the path just ahead, the drive ends and the unit is ordered
// under normal movement to the rest point, or the nearest spot round it no unit stands on; it goes round. Only where
// structures leave no way out of the factory does it stop inside them, its order ended (DS-000102). A wreck does not
// end the drive (features are not looked at). An order given to the unit while it is driven ends the drive and is carried out.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Rules/Common/FactoryDeck.h"
#include "Game/KT1/Core/Rally/WalledIn.h"
#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Map/Ground.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/ScriptMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1 {

namespace RA = Core::Rally;

namespace {

constexpr float TICKS_PER_S = 10;                         // PARITY G0-FACEXIT header: ticks of the simulation, ten per second
constexpr float FRAMES_PER_TICK = GAME_SPEED / TICKS_PER_S;
constexpr float DEFAULT_RALLY_AHEAD = 5.0f;               // PARITY G0-FACEXIT [default_rally].offset_ahead (m MR-44)
constexpr float CORNER_ALONG = 3.405f;                    // PARITY G0-FACEXIT [exit_leg].farthest_offset [3.33, 3.48] (m MR-44): the middle
constexpr float CORNER_FARTHEST = 8.0f;                   // DESIGN: the farthest corner tried for a leg clear of the building (playtest bug 32)
constexpr float BESIDE = 0.5f;                            // DESIGN: elmos between a unit's side and the building it leaves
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
constexpr float LOOK_AHEAD = 4;                           // DESIGN: elmos of the path ahead that must be clear (half a map unit: FAC-002-U leaves the clear track only near a standing unit)
constexpr float REACH = 0.75f;                            // DESIGN: share of the two footprints' half sides that counts as touching
constexpr float STAND_OFF = 2.0f * SQUARE_SIZE;            // PARITY G0-FACEXIT [script_rally] first_rest, second_rest (m CB1207-FE): the second unit of a rally rests 2 map units from the first on one axis or both
constexpr float ROUND_CLEAR = 3.0f;                       // DESIGN: elmos beyond touching at which a unit is sent round one that stands on its way
constexpr float ROUND_COS = 0.98480775f;                  // DESIGN: 10 degrees, the step the point beside is moved on round the standing unit while a structure is in the way;
constexpr float ROUND_SIN = 0.17364818f;                  // its cosine and sine written out: std::cos and std::sin differ between platforms (sync)
constexpr int32_t ROUND_TURNS = 6;                        // DESIGN: at most 60 degrees
constexpr int32_t FREE_RINGS = 12;                        // DESIGN: rings of spots searched round a taken rest point
constexpr float LOOK_STEP_S = 0.1f;                       // DESIGN: seconds between samples of the path ahead
constexpr float LOOK_MAX_S = 3.0f;                        // DESIGN: seconds looked ahead at most
constexpr float NEAR = 48;                                // DESIGN: elmos searched round a sample (the widest units' footprints)
constexpr float NEAR_REST = 128;                          // DESIGN: elmos searched round a resting spot: reaches the centre of the widest factory from its corner

float Half(const CUnit& u) { return static_cast<float>(std::max(u.xsize, u.zsize)) * SQUARE_SIZE * 0.5f; }
float HalfMin(const CUnit& u) { return static_cast<float>(std::min(u.xsize, u.zsize)) * SQUARE_SIZE * 0.5f; }

// half the longer side of the unit's own box, elmos: the squares it takes are up to twice as wide (a T1 tank: 5.6 by 8.8 on 16 by 16)
float HalfBox(const CUnit& u) {
	const auto* ground = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
	const float side = ground != nullptr ? std::max(ground->GetFootprintX(), ground->GetFootprintZ()) : 0.0f;
	return side > 0.0f ? side * 0.5f : HalfMin(u);
}

// half its shorter side
float HalfWidth(const CUnit& u) {
	const auto* ground = dynamic_cast<const CSupComGroundMoveType*>(u.UsingScriptMoveType() ? u.prevMoveType : u.moveType);
	const float side = ground != nullptr ? std::min(ground->GetFootprintX(), ground->GetFootprintZ()) : 0.0f;
	return side > 0.0f ? side * 0.5f : HalfMin(u);
}

// the factory the driven unit was built in (R13)
bool OwnFactory(const CUnit& o, const RA::DrivePlan& p) {
	return o.unitDef->IsFactoryUnit() && std::abs(o.pos.x - p.x0) < Half(o) && std::abs(o.pos.z - p.z0) < Half(o);
}

// R14: structures close the factory in, so the unit has no way out
bool NoWayOut(const CUnit& u, const RA::DrivePlan& p) {
	std::vector<RA::Slab> slabs;
	for (const int32_t id : Doors::InCylinder(p.x0, p.z0, NEAR_REST * 2.0f)) {
		const CUnit* o = Doors::Unit(id);
		if (o == nullptr || id == u.id || o->beingBuilt || !o->unitDef->IsImmobileUnit() || OwnFactory(*o, p)) continue;
		slabs.push_back({o->pos.x, o->pos.z, o->xsize * SQUARE_SIZE * 0.5f, o->zsize * SQUARE_SIZE * 0.5f});
	}
	return RA::WalledIn(p.x0, p.z0, HalfMin(u), NEAR_REST, slabs);
}

int32_t SlowTicks(const UnitDef& d) {
	if (d.IsBuilderUnit()) return SLOW_TICKS_ENGINEER;
	const auto& is = d.ident;
	if (is.race == Core::Ident::Race::Arachnid && is.tier == 1 && is.Is(Core::Ident::Domain::Land, Core::Ident::Role::Tank)) return SLOW_TICKS_TANK_X;
	return SLOW_TICKS_TANK;
}

int32_t Frames(int32_t ticks) { return static_cast<int32_t>(std::floor(static_cast<float>(ticks) * FRAMES_PER_TICK + 0.5f)); }

void Pose(CUnit& u, const RA::DrivePose& p) {
	const float3 old = u.pos;
	const float3 at(p.x, CGround::GetHeightReal(p.x, p.z), p.z);
	u.Move(at, false);
	if (p.useHeading) u.SetHeading(static_cast<short>(p.heading), !u.upright, false, 0.0f);
	else u.SetHeading(GetHeadingFromVector(p.dx, p.dz), !u.upright, false, 0.0f);
	// The source id survives a save/load. Never select a neighbouring factory
	// while the unit is driven, or lift a unit after its factory was destroyed.
	if (auto* ground = dynamic_cast<CSupComGroundMoveType*>(u.prevMoveType)) {
		const CUnit* fac = Doors::Living(u.exitFactoryId);
		const bool onDeck = fac != nullptr && fac->unitDef->IsFactoryUnit() && !FactoryDeck(fac, &u).quads.empty();
		ground->SnapToFactoryDeck(onDeck ? fac : nullptr);
	}
	u.SetVelocityAndSpeed(u.pos - old);
	quadField.MovedUnit(&u);   // the unit lookup follows the pose now, as a load rebuilds it from positions (save/load exact)
}

} // namespace

// true: the unit is driven out; false: GroundExit gives the orders
bool Rally::Drive(CUnit& u, const CUnit& fac, const std::vector<Kept>* rally) {
	const UnitDef& d = *u.unitDef;
	if (d.canfly || d.IsImmobileUnit() || u.moveDef == nullptr || u.moveType == nullptr || u.UsingScriptMoveType()) return false;
	if (u.moveDef->speedModClass == MoveDef::Ship) return false;   // FAC-002 R8 is the land factories: ships keep their dock exit (FAC-002 C, D)
	// an AI builder is not driven: FAC-002 R8 was measured on players' script-made factories only, and the drive held the AI's tasking of a
	// new unit until it ended (AI-009 A/B/D: expansion late on 8c6eb2f117, L16052 against L16056); the AI's own orders take it from creation
	// DESIGN: the original drives them too; to do the same, first show AI-009 no later with it (a drive ends at the unit's first order)
	// only the AI's builders: its army units are driven like a player's, or they hold the exit and the factory's mix shifts to air (AI-020-C, L16302)
	if (Core::Rally::SkipsDrive(skirmishAIHandler.HasSkirmishAIsInTeam(u.team), d.builder)) return false;
	const float maxSpeed = u.moveType->GetMaxSpeed();
	if (maxSpeed <= 0 || d.maxAcc <= 0 || d.maxDec <= 0) return false;
	float f1 = 0, f2 = 1;
	RA::Forward(fac.buildFacing, f1, f2);
	// R8a: the default rally ahead; the unit leaves by the exit point nearest it (Core/Rally NearestExit). The points turn with the
	// building, as its ramps do (playtest bug 32)
	const float ahead = DEFAULT_RALLY_AHEAD * SQUARE_SIZE;
	std::vector<RA::WayOut> ways;
	RA::WaysOut(ExitPoints(fac, u), fac.buildFacing, fac.xsize * SQUARE_SIZE * 0.5f, fac.zsize * SQUARE_SIZE * 0.5f, f1 * ahead, f2 * ahead, ways);
	if (ways.empty()) return false;   // DESIGN: a factory without exit points (the synthetic fixtures of ECO-012 SF-ECO-12) keeps today's orders
	const RA::WayOut& way = ways.front();
	RA::DriveFacts f;
	f.fx = fac.pos.x; f.fz = fac.pos.z;
	f.ux = u.pos.x; f.uz = u.pos.z;
	f.heading = u.heading;
	f.sideX = way.dirX; f.sideZ = way.dirZ;
	f.axisHeading = GetHeadingFromVector(way.dirX, way.dirZ);
	f.corner = way.dirX * f1 + way.dirZ * f2 == 0;   // R8a (c): a factory that faces its exit side has no corner
	if (f.corner) f.heading = f.axisHeading;   // R8a (d): built turned towards the exit side (Spin)
	const Kept* to = nullptr;   // R8e: a rally set by script: its first point after the default corner
	if (rally != nullptr) {
		if (rally->empty() || !rally->front().point || !f.corner) return false;   // DESIGN: a target order or an exit straight ahead: today's orders
		to = &rally->front();
	}
	f.cornerAlong = CORNER_ALONG * SQUARE_SIZE;
	const bool eng = d.IsBuilderUnit();
	float along = REST_SIDE, front = 0;   // map units over the exit's edge and out of the factory's front
	if (f.corner && fac.buildFacing == 2) { along = REST_NORTH_X; front = -REST_NORTH_Z; }
	else if (f.corner) { along = eng ? REST_SOUTH_ENG_X : REST_SOUTH_X; front = eng ? REST_SOUTH_ENG_Z : REST_SOUTH_Z; }
	f.restX = (way.dirX * along + f1 * front) * SQUARE_SIZE;
	f.restZ = (way.dirZ * along + f2 * front) * SQUARE_SIZE;
	if (to != nullptr) { f.restX = to->x - fac.pos.x; f.restZ = to->z - fac.pos.z; }
	f.edge = static_cast<float>(way.dirX != 0 ? fac.xsize : fac.zsize) * SQUARE_SIZE * 0.5f;   // R8b: the footprint edge on the exit side (move_off_end_offset)
	// DESIGN: owner 2026-12-26, playtest bug 32, over the measured corner: "They should drive around the buildings and not directly through them"
	if (f.corner) {
		const float past = RA::CornerPast(f.restX * way.dirX + f.restZ * way.dirZ, f.restX * way.dirZ + f.restZ * way.dirX, f.edge,
			static_cast<float>(way.dirX != 0 ? fac.zsize : fac.xsize) * SQUARE_SIZE * 0.5f, HalfWidth(u) + BESIDE, f.cornerAlong, CORNER_FARTHEST * SQUARE_SIZE);
		if (past > 0) f.cornerAlong = past;
		else if (to != nullptr) {   // no leg goes there: the drive ends past the edge, the whole rally after it (RallyAfter)
			f.corner = false;
			f.restX = way.dirX * f.cornerAlong;
			f.restZ = way.dirZ * f.cornerAlong;
		}
	}
	if (f.corner && (to == nullptr || rally->size() == 1)) ShortRest(u, f);
	f.firstMove = Frames(FIRST_MOVE_TICKS);
	f.pivotStart = Frames(PIVOT_START_TICKS);
	f.slowFrames = Frames(SlowTicks(d));
	f.slowSpeed = SLOW_SPEED * SQUARE_SIZE / GAME_SPEED;
	f.motion.maxSpeed = maxSpeed;
	f.motion.accel = d.maxAcc;
	f.motion.brake = d.maxDec;
	f.motion.turnRate = d.turnRate;
	// PARITY: FactoryUnit.lua FinishBuildThread: a land unit stays on an air factory's pad until the FinishBuildLand clip has ended
	CUnit* pad = Doors::Unit(fac.id);
	const int32_t held = pad != nullptr ? UnitScripts::LetOut(*pad, u) : 0;
	RA::DrivePlan p = RA::MakePlan(f, gs->GetLuaSimFrame() + held);
	if (p.corner) p.h2 = GetHeadingFromVector(p.rx - p.cx, p.rz - p.cz);
	bool fixed = false;
	if (!Clear(u, p, 0, &fixed)) {   // the lane is not clear: today's orders, which go round; walled in: it stays (R14)
		if (!fixed || !NoWayOut(u, p)) return false;
		Doors::Order(u, CMD_STOP, {});
		return true;
	}
	Doors::Order(u, CMD_STOP, {});
	// the ground move type keeps no path while driven: a load clears a disconnected move type's path ids, so a live run must too
	u.moveType->StopMoving(false, true, true);
	u.EnableScriptMoveType();
	if (CScriptMoveType* smt = dynamic_cast<CScriptMoveType*>(u.moveType)) {
		smt->extrapolate = false;
		smt->trackGround = false;
	}
	state.driven[u.id] = p;
	if (to != nullptr) state.drivenRally[u.id] = fac.id;
	Pose(u, RA::PoseAt(p, 0));
	return true;
}

// nothing but the unit itself, its factory and units being built stands on the next LOOK_AHEAD elmos of its path
bool Rally::Clear(const CUnit& u, const RA::DrivePlan& p, int32_t n, bool* fixed) const {
	const RA::DrivePose here = RA::PoseAt(p, n);
	const float mine = HalfMin(u);
	const int32_t lookStep = Core::Rate::Every(LOOK_STEP_S), lookMax = Core::Rate::Steps(LOOK_MAX_S);
	for (int32_t k = lookStep; k <= lookMax; k += lookStep) {
		const RA::DrivePose s = RA::PoseAt(p, n + k);
		const float gone = std::sqrt((s.x - here.x) * (s.x - here.x) + (s.z - here.z) * (s.z - here.z));
		for (const int32_t id : Doors::InCylinder(s.x, s.z, NEAR)) {
			if (id == u.id) continue;
			const CUnit* o = Doors::Unit(id);
			if (o == nullptr || o->beingBuilt || o->unitDef->canfly) continue;
			if (OwnFactory(*o, p)) continue;
			const float reach = REACH * (mine + HalfMin(*o));
			const float dx = o->pos.x - s.x, dz = o->pos.z - s.z;
			if (dx * dx + dz * dz < reach * reach) {
				if (fixed != nullptr) *fixed = o->unitDef->IsImmobileUnit();
				return false;
			}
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
	int32_t rallyFac = -1;
	if (const auto r = state.drivenRally.find(u.id); r != state.drivenRally.end()) { rallyFac = r->second; state.drivenRally.erase(r); }
	std::vector<Command> keep;
	const CCommandQueue& q = Doors::Queue(u);
	for (size_t i = 0; i < q.size(); ++i) keep.push_back(q.at(i));
	u.DisableScriptMoveType();
	u.moveType->StopMoving(false, true, true);
	u.SetVelocityAndSpeed(ZeroVector);
	// Wait is a toggle. Reissuing it here would unpause the unit and
	// submit every order behind it a second time.
	if (!keep.empty() && keep.front().GetID() == CMD_WAIT) return;
	if (!keep.empty()) {   // an order given while driven: carried out now on the ground move type
		for (size_t i = 0; i < keep.size(); ++i) {
			std::vector<float> params;
			for (size_t j = 0; j < keep[i].GetNumParams(); ++j) params.push_back(keep[i].GetParam(j));
			const int32_t options = keep[i].GetOpts() & ~SHIFT_KEY;
			Doors::Order(u, keep[i].GetID(), params, i == 0 ? options : options | SHIFT_KEY);
		}
		// an order the unit gave itself (an engagement on its way: internal) does not end the factory's rally: the rally's own
		// first point, which the drive went to, and the rest follow it, as they would from the queue of an undriven unit (ORD-010-I).
		// A player's order replaces them, as it replaces a queue
		bool own = true;
		for (const Command& c : keep) own = own && c.IsInternalOrder();
		if (rallyFac >= 0 && own) {
			const auto it = state.rally.find(rallyFac);
			if (it != state.rally.end())
				for (size_t i = 0; i < it->second.size(); ++i) Order(u, it->second[i], SHIFT_KEY);
		}
		return;
	}
	if (toRest) {
		float x = p.rx, z = p.rz;
		// straight out of the front the rest point lies on the way of the units after it: none of them stops short on that way
		const float lx = p.corner ? 0.0f : x - p.x0, lz = p.corner ? 0.0f : z - p.z0, way = std::sqrt(lx * lx + lz * lz);
		FreeSpot(u, x, z, way > 0 ? lx / way : 0.0f, way > 0 ? lz / way : 0.0f);
		float wx = 0, wz = 0;
		const bool round = RoundStander(u, x, z, wx, wz);
		// internal: a plain move with another behind it counts as done 32 elmos short of its point (CMobileCAI::ExecuteMove, cancelDistance), and
		// this point is nearer than that: the unit dropped it at once and drove straight on (L22472)
		if (round) Doors::Order(u, CMD_MOVE, {wx, CGround::GetHeightReal(wx, wz), wz}, INTERNAL_ORDER);
		Doors::Order(u, CMD_MOVE, {x, CGround::GetHeightReal(x, z), z}, round ? SHIFT_KEY : 0);
	}
	if (rallyFac >= 0) RallyAfter(u, rallyFac, p.corner ? 1 : 0, toRest);   // without a corner the drive ended past the edge, short of the rally
}

// R8e: the orders of the factory's rally from `first` on: the drive went to the first point, or only out of the factory
void Rally::RallyAfter(CUnit& u, int32_t fac, size_t first, bool queued) {
	const auto it = state.rally.find(fac);
	if (it == state.rally.end()) return;
	for (size_t i = first; i < it->second.size(); ++i) Order(u, it->second[i], (queued || i > first) ? SHIFT_KEY : 0);
}

// FAC-002-U, R8e: a unit stands on the rest point: the last leg ends short of it. Another in that place too: the rest point is kept, and
// the drive ends at the first of them (Clear, FreeSpot)
void Rally::ShortRest(const CUnit& u, RA::DriveFacts& f) const {
	const float mine = HalfMin(u);
	const float x = f.fx + f.restX, z = f.fz + f.restZ;
	const float cx = f.corner ? f.fx + f.sideX * f.cornerAlong : f.ux, cz = f.corner ? f.fz + f.sideZ * f.cornerAlong : f.uz;
	const auto near = Doors::InCylinder(x, z, NEAR_REST);
	const auto stands = [&](int32_t id) -> const CUnit* {
		const CUnit* o = id != u.id ? Doors::Unit(id) : nullptr;
		return o != nullptr && !o->beingBuilt && !o->unitDef->canfly && !o->unitDef->IsImmobileUnit() ? o : nullptr;
	};
	for (const int32_t id : near) {
		const CUnit* o = stands(id);
		if (o == nullptr) continue;
		const float touch = mine + HalfMin(*o);
		float rx = x, rz = z;
		if (!RA::StopShort(cx, cz, o->pos.x, o->pos.z, touch, std::max(STAND_OFF, touch), rx, rz)) continue;
		for (const int32_t other : near) {
			const CUnit* b = other != id ? stands(other) : nullptr;
			if (b != nullptr && std::max(std::abs(b->pos.x - rx), std::abs(b->pos.z - rz)) < mine + HalfMin(*b)) return;
		}
		f.restX = rx - f.fx;
		f.restZ = rz - f.fz;
		return;
	}
}

// FAC-002-U, R8e: the spot nearest (x, z) on a square grid of rings that is clear of every other unit, of two as near the one nearer to the
// unit; false: none, (x, z) kept. The point itself is taken only by a unit that would touch this one there (FAC-002-X: a tank on the first leg
// leaves the rest point free). (laneX, laneZ): the unit vector of the way to it that is kept free, 0: none
bool Rally::FreeSpot(const CUnit& u, float& x, float& z, float laneX, float laneZ) const {
	const float mine = HalfMin(u);
	const float step = std::max(static_cast<float>(SQUARE_SIZE), 2.0f * mine);
	const auto near = Doors::InCylinder(x, z, NEAR_REST + FREE_RINGS * step * 1.5f);   // DESIGN: past the corners of the last ring
	const auto freeAt = [&](float cx, float cz, float standOff) {
		for (const int32_t id : near) {
			if (id == u.id) continue;
			const CUnit* o = Doors::Unit(id);
			if (o == nullptr || o->beingBuilt || o->unitDef->canfly) continue;
			const float dx = o->pos.x - cx, dz = o->pos.z - cz;
			if (o->unitDef->IsImmobileUnit()) {   // a structure is a rectangle: a circle left its corners free, and a tank came to rest in its own factory's corner
				if (std::abs(dx) < o->xsize * SQUARE_SIZE * 0.5f + mine && std::abs(dz) < o->zsize * SQUARE_SIZE * 0.5f + mine) return false;
				continue;
			}
			if (std::max(std::abs(dx), std::abs(dz)) < std::max(standOff, mine + HalfMin(*o))) return false;
		}
		return true;
	};
	if (freeAt(x, z, 0.0f)) return true;
	const auto inLane = [&](float dx, float dz) {
		return dx * laneX + dz * laneZ < 0 && std::abs(dx * laneZ - dz * laneX) < STAND_OFF;
	};
	for (int32_t ring = 1; ring <= FREE_RINGS; ++ring) {
		bool found = false;
		float bx = x, bz = z, best = 0, bestWay = 0;
		for (int32_t i = -ring; i <= ring; ++i) {
			for (int32_t j = -ring; j <= ring; ++j) {
				if (std::max(std::abs(i), std::abs(j)) != ring) continue;
				const float cx = x + i * step, cz = z + j * step;
				const float d = static_cast<float>(i * i + j * j), way = u.pos.SqDistance2D(float3(cx, 0.0f, cz));
				if ((found && (d > best || (d == best && way >= bestWay))) || inLane(cx - x, cz - z) || !freeAt(cx, cz, STAND_OFF)) continue;
				found = true; best = d; bestWay = way; bx = cx; bz = cz;
			}
		}
		if (found) { x = bx; z = bz; return true; }
	}
	return false;
}

// FAC-002-U: near its goal a unit under normal movement pushes past a standing one instead of going round it, and the fourth tank out drove
// over the second (OURS-FAC-OVERLAP, L22444: 37% for 15 frames). Its way to (x, z) then leads by a point beside the first such unit
bool Rally::RoundStander(const CUnit& u, float x, float z, float& wx, float& wz) const {
	const float mine = HalfBox(u);
	const auto near = Doors::InCylinder(u.pos.x, u.pos.z, NEAR_REST);
	const auto beside = [&](const CUnit& o, float turnCos, float turnSin, float& px, float& pz) {
		const float touch = mine + HalfBox(o);
		return RA::SidePoint(u.pos.x, u.pos.z, x, z, o.pos.x, o.pos.z, touch * 0.5f, touch + ROUND_CLEAR, turnCos, turnSin, px, pz);
	};
	const CUnit* stander = nullptr;
	float best = 0;
	for (const int32_t id : near) {
		const CUnit* o = id != u.id ? Doors::Unit(id) : nullptr;
		if (o == nullptr || o->beingBuilt || o->unitDef->canfly || o->unitDef->IsImmobileUnit()) continue;
		const float way = u.pos.SqDistance2D(o->pos);
		float px = 0, pz = 0;
		if ((stander == nullptr || way < best) && beside(*o, 1, 0, px, pz)) { stander = o; best = way; }
	}
	if (stander == nullptr) return false;
	const auto freeAt = [&](float px, float pz) {
		for (const int32_t id : near) {
			const CUnit* o = id != u.id ? Doors::Unit(id) : nullptr;
			if (o == nullptr || o->beingBuilt || o->unitDef->canfly) continue;
			const float dx = std::abs(o->pos.x - px), dz = std::abs(o->pos.z - pz);
			if (o->unitDef->IsImmobileUnit()) {   // with all its squares, as a resting spot (FreeSpot): the factory itself is the nearest
				if (dx < o->xsize * SQUARE_SIZE * 0.5f + HalfMin(u) && dz < o->zsize * SQUARE_SIZE * 0.5f + HalfMin(u)) return false;
			} else if (dx * dx + dz * dz < (mine + HalfBox(*o)) * (mine + HalfBox(*o))) {
				return false;
			}
		}
		return true;
	};
	float turnCos = 1, turnSin = 0;
	for (int32_t k = 0; k <= ROUND_TURNS; ++k) {
		if (beside(*stander, turnCos, turnSin, wx, wz) && freeAt(wx, wz)) return true;
		const float c = turnCos * ROUND_COS - turnSin * ROUND_SIN;
		turnSin = turnSin * ROUND_COS + turnCos * ROUND_SIN;
		turnCos = c;
	}
	return false;   // no room beside it: the straight way, as before
}

void Rally::DriveFrame(int32_t f) {
	const SendingOff own;
	std::vector<int32_t> ids;
	for (const auto& [id, p] : state.driven) ids.push_back(id);
	for (const int32_t id : ids) {
		CUnit* u = Doors::Living(id);
		if (u == nullptr) { state.StopExit(id); continue; }
		const auto plan = state.driven.find(id);
		if (plan == state.driven.end()) continue; // stopped during another unit's callback
		const RA::DrivePlan p = plan->second;
		const int32_t n = f - p.start;
		if (n >= 0 && !Doors::Queue(*u).empty()) { EndDrive(*u, false); continue; }   // ordered while driven; on the pad the order waits
		if (!u->UsingScriptMoveType()) u->EnableScriptMoveType();         // after a load
		if (CScriptMoveType* smt = dynamic_cast<CScriptMoveType*>(u->moveType)) { smt->extrapolate = false; smt->trackGround = false; }
		if (n < 0) continue;   // the factory's clip still clears the way
		bool fixed = false;
		// FAC-002-U, R14: round a unit or a wall standing on the path; walled in: the unit stops there and its order ends
		if (!Clear(*u, p, n, &fixed)) { EndDrive(*u, !(fixed && NoWayOut(*u, p))); continue; }
		const RA::DrivePose pose = RA::PoseAt(p, n);
		Pose(*u, pose);
		if (pose.done) EndDrive(*u, false);
	}
}

} // namespace KT1
