/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the patrol, guard, assist and reach decisions behind GuardRules.h, as ord_orders.lua has them
// (float, in the Lua's order of evaluation). No engine include.

#include "GuardRules.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

#include "OrdersConfig.h"
#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Orders {

namespace {

constexpr float PI = 3.14159265358979323846f;   // DESIGN: the Lua's math.pi

float Square(float x) { return x * x; }

float Gap2(float ax, float az, float bx, float bz) { return Square(ax - bx) + Square(az - bz); }

} // namespace

void Nearest::OfferByLowestId(UnitId unit, float d) {
	if (id == NO_UNIT || d < distance || (d == distance && unit < id)) {
		id = unit;
		distance = d;
	}
}

void Nearest::OfferFirst(UnitId unit, float d) {
	if (id == NO_UNIT || d < distance) {
		id = unit;
		distance = d;
	}
}

void BestEnemy::Offer(UnitId unit, int32_t l, float d, bool lowestIdTie) {
	if (l < 0) return;
	const bool better = id == NO_UNIT || l < lane || (l == lane && (d < distance || (lowestIdTie && d == distance && unit < id)));
	if (!better) return;
	id = unit;
	lane = l;
	distance = d;
}

bool NeedsRepair(float health, float maxHealth, float threshold) {
	return health < threshold * maxHealth;
}

GuardParams MakeGuardParams(const OrdersConfig& config) {
	const float sps = static_cast<float>(Rate::StepsPerSecond());
	const float mu = config.elmos_per_mu;
	GuardParams p;
	p.check = Rate::Every(config.guard.check_s);
	p.half = config.guard.half_radius_mu * mu;
	p.leadSteps = config.guard.follow_lead_s * sps;
	p.behind = config.guard.follow_behind_mu * mu;
	p.movingSpeed = config.guard.moving_speed_elmo_s / sps;
	p.stillSpeed = Rate::Speed30(p.stillSpeed);
	p.ringSettle = config.guard.ring_settle_mu * mu;
	p.cell = mu;
	p.ferryNear = config.ferry.guard_standoff_min_mu * mu;
	p.ferryFar = config.ferry.guard_standoff_max_mu * mu;
	return p;
}

namespace {

// 17-216: reserve room for the usual settling tolerance. When the unit
// cannot fit beneath the bubble, never ask the two bodies to overlap.
float CoverDistance(const FollowFacts& f, const GuardParams& p) {
	const float ground = std::sqrt(std::max(0.0f, Square(f.coverRadius) - Square(f.coverDeltaY)));
	return std::max(f.separation, ground - p.ringSettle);
}

// PARITY:faf-re CUnitGuardTask.cpp:1019-1115, 1853: a guard walks to its slot itself and stays there; beside a unit that can move it aims anew
// whenever the slot is in another cell, beside one that cannot, once its walk is over. No lead: the slot moves with the unit.
// DESIGN: a slot inside the guarded unit's body stands for the place beside it on the slot's side; a lone guard's, on the unit itself, for
// the place on the guard's own side
FollowPlan FollowRing(const FollowFacts& f, const GuardParams& p) {
	FollowPlan plan;
	float dx = f.ringDx, dz = f.ringDz;
	const float r = DetMath::Dist2(dx, dz);
	const float away = DetMath::Dist2(f.ux - f.gx, f.uz - f.gz);
	const bool ownSide = r < f.separation && r < p.cell / 2;
	if (r < f.separation) {
		const float room = f.separation + (f.coverRadius > 0 ? 0 : p.ringSettle / 2);
		const float bx = ownSide ? f.ux - f.gx : dx, bz = ownSide ? f.uz - f.gz : dz, b = ownSide ? away : r;
		dx = b > 0 ? bx / b * room : room;
		dz = b > 0 ? bz / b * room : 0;
	} else if (f.coverRadius > 0) {
		const float scale = std::min(r, CoverDistance(f, p)) / r;
		dx *= scale;
		dz *= scale;
	}
	const float miss = ownSide ? std::max(0.0f, away - f.separation) : DetMath::Dist2(f.ux - f.gx - dx, f.uz - f.gz - dz);
	const float px = f.gx + dx, pz = f.gz + dz;
	plan.ringSettled = miss <= p.ringSettle;
	// near enough stops a walk only once the charge stands: beside a moving one the walk goes on, or the guard would halt at every cell
	const bool underWay = f.frontIsMove && f.chargeMoves && f.vx * f.vx + f.vz * f.vz > Square(p.movingSpeed);
	if (plan.ringSettled && !underWay) return plan;
	if (f.frontIsMove && (!f.chargeMoves || SameCell(f.frontX, f.frontZ, px, pz, p.cell))) return plan;
	plan.removeOwnFront = true;
	plan.move = true;
	plan.x = px;
	plan.y = f.gy;
	plan.z = pz;
	return plan;
}

// PARITY:faf-re CUnitGuardTask.cpp:951-974, 1781: follow once farther than the guarded footprint + half the scan radius
float NearCharge(const FollowFacts& f, const GuardParams& p) {
	if (f.guardScan > 0 || f.guardedSide > 0) return f.guardedSide + f.guardScan / 2;
	return p.half / 2;   // DESIGN: half of half the guard radius, where the facts give no scan or footprint
}

} // namespace

bool GuardInPlace(const FollowFacts& f, const GuardParams& p) {
	if (f.hasRing) return DetMath::Dist2(f.ux - f.gx - f.ringDx, f.uz - f.gz - f.ringDz) <= NearCharge(f, p);
	return DetMath::Dist2(f.ux - f.gx, f.uz - f.gz) <= NearCharge(f, p);
}

bool KeepsSpot(const DefFacts& def) { return def.Has(DefFlag::Engineer) && def.coverRadius <= 0 && !def.Air(); }

bool HelpsCharge(const DefFacts& def) {
	return def.Has(DefFlag::Assists) && (!def.Has(DefFlag::HasSpecAccepts) || (def.specAccepts & BitOf(AcceptWord::Repair)) != 0);
}

bool SameCell(float ax, float az, float bx, float bz, float cell) {
	return std::floor(ax / cell) == std::floor(bx / cell) && std::floor(az / cell) == std::floor(bz / cell);
}

void SpotRing(float gx, float gz, float ux, float uz, float guardSide, int32_t ring, std::vector<GuardSpot>& out) {
	out.clear();
	for (int32_t i = -ring; i <= ring; ++i) {
		for (int32_t k = -ring; k <= ring; ++k) {
			if (std::max(std::abs(i), std::abs(k)) != ring) continue;
			out.push_back({gx + 2 * guardSide * static_cast<float>(i), gz + 2 * guardSide * static_cast<float>(k)});
		}
	}
	std::stable_sort(out.begin(), out.end(), [ux, uz](const GuardSpot& a, const GuardSpot& b) { return Gap2(a.x, a.z, ux, uz) < Gap2(b.x, b.z, ux, uz); });
}

FollowPlan PlanFollow(const FollowFacts& f, const GuardParams& p) {
	const bool moving = f.vx * f.vx + f.vz * f.vz > Square(p.movingSpeed);
	if (f.hasRing)
		return FollowRing(f, p);
	FollowPlan plan;
	plan.ringSettled = f.ringSettled;
	const float dist = DetMath::Dist2(f.ux - f.gx, f.uz - f.gz);
	float near = NearCharge(f, p);
	// PARITY:faf-re CUnitGuardTask.cpp:1044-1048: an engineer stays put inside twice its build distance
	if (f.coverRadius <= 0 && f.holdWithin > 0 && !(dist > f.holdWithin)) return plan;
	float behind = p.behind;
	if (f.coverRadius > 0) {
		const float limit = CoverDistance(f, p);
		behind = std::clamp(behind, f.separation, limit);
		near = std::clamp(near, f.separation, limit);
	}
	// at rest and near: a builder helps from where it stands, any other guard has nothing to do (f.repairs changes
	// nothing: the Lua's two tests give the same answer)
	if (!moving && !(dist > near) && !(f.coverRadius > 0 && dist < f.separation))
		return plan;
	const float px = f.gx + f.vx * p.leadSteps;
	const float pz = f.gz + f.vz * p.leadSteps;
	const float dd = std::max(1.0f, DetMath::Dist2(f.ux - px, f.uz - pz));   // DESIGN: at least one elmo
	const float k = std::min(1.0f, behind / dd);
	plan.removeOwnFront = true;
	plan.move = true;
	plan.x = px + (f.ux - px) * k;
	plan.y = f.gy;
	plan.z = pz + (f.uz - pz) * k;
	if (f.coverRadius > 0 && dd < f.separation) {
		// The predicted centre can pass directly through the escort.
		// Back off along its current bearing instead of aiming at that centre.
		plan.x = px + (dist > 0 ? (f.ux - f.gx) / dist : 1.0f) * f.separation;
		plan.z = pz + (dist > 0 ? (f.uz - f.gz) / dist : 0.0f) * f.separation;
	}
	return plan;
}

// DESIGN: eight fixed places round the marker (cos, sin), a guard's own by its id: a place turned from where the guard
// stood moved each time it was pushed, and the guards circled and crossed for good (UI-GAP-024 case G, trace L16547). The
// places are about 4 map units apart at the standoff
constexpr float FERRY_SPREAD[8][2] = {
	{1.000000f, 0.000000f},
	{0.707107f, 0.707107f},
	{0.000000f, 1.000000f},
	{-0.707107f, 0.707107f},
	{-1.000000f, 0.000000f},
	{-0.707107f, -0.707107f},
	{0.000000f, -1.000000f},
	{0.707107f, -0.707107f}
};

FollowPlan PlanFerryGuard(const FollowFacts& f, const GuardParams& p) {
	FollowPlan plan;
	plan.ringSettled = f.ringSettled;
	const float dist = DetMath::Dist2(f.ux - f.gx, f.uz - f.gz);
	if (!(dist > p.ferryFar))
		return plan;
	// already walking to its place round the marker: keep it.
	// Standing outside the standoff with that move still in front, the place is blocked (UI-GAP-024 case G: held at 9.6 map
	// units by the other guards or the waiting transport): take the opposite place
	// only near the marker (within twice the walk-back distance): a guard just sent from afar stands still for its first
	// steps too, and must keep its place (buddy review 2026-12-06)
	const bool stuck = f.frontIsMove && f.still && dist < 2.0f * p.ferryFar;   // DESIGN: 2x
	if (f.frontIsMove && !stuck && !(DetMath::Dist2(f.frontX - f.gx, f.frontZ - f.gz) > p.ferryFar))
		return plan;
	plan.removeOwnFront = true;
	plan.move = true;
	const float* r = FERRY_SPREAD[(stuck ? f.spread + 4 : f.spread) & 7];   // DESIGN: +4, the opposite place
	plan.x = f.gx + p.ferryNear * r[0];
	plan.y = f.gy;
	plan.z = f.gz + p.ferryNear * r[1];
	return plan;
}

AssistWant WantedAssist(const Task& task, UnitId unit, UnitId guarded, const DefFacts& def, int32_t maxUnits) {
	AssistWant want;
	const bool buildOrRepair = task.kind == WorkKind::Build || task.kind == WorkKind::Repair;
	if (buildOrRepair && task.target != unit) {
		want = {false, true, CommandKind::Repair, task.target};
	} else if (task.kind == WorkKind::Reclaim && def.Has(DefFlag::Reclaims)) {
		want = {false, true, CommandKind::Reclaim, task.isFeature ? task.target + maxUnits : task.target};
	} else if (task.kind == WorkKind::Capture && def.Has(DefFlag::Captures) && task.target != unit) {
		// PARITY:faf-re CUnitGuardTask: the guard captures what the guarded unit captures (audit-engineer-assist)
		want = {false, true, CommandKind::Capture, task.target};
	} else if (task.kind == WorkKind::Factory && task.target != guarded) {
		want = {false, true, CommandKind::Guard, task.target};   // the lead's factory, further down a chain
	} else if (task.kind == WorkKind::Factory) {
		want.leaveAlone = true;
	}
	return want;
}

bool WantsMirrorBuild(const OrderView& leadWork, bool leadHasSite, const DefFacts& guard) {
	return leadWork.kind == CommandKind::Build && leadWork.id < 0 && leadWork.numParams >= 3 && !leadHasSite
		&& guard.Has(DefFlag::IsBuilder) && !guard.Has(DefFlag::FactoryOrPlant);
}

bool SameBuild(const OrderView& a, const OrderView& b) {
	if (a.kind != CommandKind::Build || b.kind != CommandKind::Build || a.id != b.id || a.numParams < 3 || b.numParams < 3)
		return false;
	for (size_t i = 0; i < 3; ++i)
		if (a.params[i] != b.params[i]) return false;
	return a.numParams < 4 || b.numParams < 4 || a.params[3] == b.params[3];
}

bool GuardReacts(const DefFacts& guard, const DefFacts* guarded) {
	if (!guard.Armed() || guard.Has(DefFlag::PointerOnly))
		return false;
	return !(guard.Has(DefFlag::Engineer) && guarded != nullptr && guarded->Has(DefFlag::Engineer));
}

bool WantsShield(float health, float maxHealth, bool beingBuilt, bool shieldHasRoom) {
	return health >= maxHealth && !beingBuilt && shieldHasRoom;
}

ReachParams MakeReachParams(const OrdersConfig& config) {
	const ReachConfig& c = config.reach;
	ReachParams p;
	p.stepsPerSecond = static_cast<float>(Rate::StepsPerSecond());
	p.every = Rate::Every(c.every_s);
	p.walkingEvery = Rate::Every(c.walking_every_s);
	p.stall = c.stall_s * p.stepsPerSecond;
	p.walkSlack = c.walk_slack_s * p.stepsPerSecond;
	p.walkTimeFactor = c.walk_time_factor;
	p.progress = c.progress_elmo;
	p.inside = c.inside_elmo;
	p.minOut = c.min_out_elmo;
	p.clear = c.clear_elmo;
	p.tried = c.tried_elmo;
	p.out = c.out_elmo;
	p.arcStep = c.arc_step_rad;
	p.doneInside = c.done_inside_elmo;
	p.featureRadius = c.feature_radius_elmo;
	p.unitRadius = c.unit_radius_elmo;
	p.giveUp = c.give_up_s * p.stepsPerSecond;
	p.stand = c.stand_elmo;
	p.spots = c.spots;
	p.tries = std::min(c.tries, static_cast<int>(REACH_TRIED));
	return p;
}

bool ReachCheckDue(UnitId unit, Step now, bool walking, const ReachParams& p) {
	return (now + unit) % (walking ? p.walkingEvery : p.every) == 0;
}

bool NoteReach(ReachStall& stall, CommandKind kind, float target, float dist, float reach, Step now,
               const ReachParams& p) {
	if (!stall.active || stall.kind != kind || stall.target != target) {
		stall = ReachStall{};
		stall.active = true;
		stall.kind = kind;
		stall.target = target;
		stall.best = dist;
		stall.since = now;
	}
	if (dist <= reach || dist < stall.best - p.progress) {
		stall.best = std::min(stall.best, dist);
		stall.since = now;
		return false;
	}
	return !(static_cast<float>(now - stall.since) < p.stall) && stall.tries < p.tries;
}

bool StandsOut(ReachStall& stall, float x, float z, bool held, Step now, const ReachParams& p) {
	if (held || stall.standAt == NO_STEP || Gap2(stall.standX, stall.standZ, x, z) > Square(p.stand)) {
		stall.standAt = now;
		stall.standX = x;
		stall.standZ = z;
		return false;
	}
	return static_cast<float>(now - stall.standAt) >= p.giveUp;
}

float SpotRadius(float targetRadius, float reach, const ReachParams& p) {
	return std::max(targetRadius + p.minOut, reach - p.inside);
}

void SpotPoint(int32_t i, float tx, float tz, float r, const ReachParams& p, float& sx, float& sz) {
	assert(p.trig.cos != nullptr && p.trig.sin != nullptr);
	const float half = static_cast<float>(p.spots) / 2;   // DESIGN: spots per half turn
	const float a = static_cast<float>(i) * PI / half;
	sx = tx + r * p.trig.cos(a);
	sz = tz + r * p.trig.sin(a);
}

bool SpotTried(const ReachStall& stall, float sx, float sz, const ReachParams& p) {
	for (int32_t i = 0; i < stall.tried; ++i) {
		if (Gap2(stall.spots[i][0], stall.spots[i][1], sx, sz) < Square(p.tried))
			return true;
	}
	return false;
}

void NoteSpotSearch(ReachStall& stall, float dist, Step now) {
	++stall.tries;
	stall.since = now;
	stall.best = dist;
}

void NoteSpot(ReachStall& stall, float sx, float sz) {
	if (stall.tried < static_cast<int32_t>(REACH_TRIED))
		stall.spots[stall.tried++] = {sx, sz};
}

Walk PlanWalk(float ux, float uz, float tx, float tz, float spotX, float spotZ, float dist, float reach,
              const ReachParams& p) {
	assert(p.trig.cos != nullptr && p.trig.sin != nullptr && p.trig.atan2 != nullptr);
	const float ring = std::max(dist, reach) + p.out;
	const float a0 = p.trig.atan2(uz - tz, ux - tx);
	const float a1 = p.trig.atan2(spotZ - tz, spotX - tx);
	const float turn = 2 * PI;   // DESIGN: a full turn
	const float da = DetMath::Mod(a1 - a0 + PI, turn) - PI;
	// the arc has n + 1 points and the spot one more, so n leaves room for two
	const int32_t most = static_cast<int32_t>(WALK_ORDERS) - 1 - 1;
	const int32_t n = std::clamp(static_cast<int32_t>(std::ceil(std::fabs(da) / p.arcStep)), 1, most);
	Walk walk;
	for (int32_t k = 0; k <= n; ++k) {
		const float a = a0 + da * static_cast<float>(k) / static_cast<float>(n);
		walk.points[walk.count++] = {tx + ring * p.trig.cos(a), tz + ring * p.trig.sin(a)};
	}
	walk.points[walk.count++] = {spotX, spotZ};
	float px = ux;
	float pz = uz;
	for (int32_t k = 0; k < walk.count; ++k) {
		walk.length = walk.length + DetMath::Dist2(walk.points[k][0] - px, walk.points[k][1] - pz);
		px = walk.points[k][0];
		pz = walk.points[k][1];
	}
	return walk;
}

void BeginWalk(ReachStall& stall, float length, float speed, Step now, const ReachParams& p) {
	const float slackS = p.walkSlack / p.stepsPerSecond;
	stall.walked = true;
	stall.walkFrom = now;
	stall.walkFor = (length / std::max(speed, 1.0f) * p.walkTimeFactor + slackS) * p.stepsPerSecond;
}

bool WalkArrived(float ux, float uz, float tx, float tz, float reach, const ReachParams& p) {
	return Gap2(ux, uz, tx, tz) <= Square(reach - p.doneInside);
}

bool WalkExpired(const ReachStall& stall, Step now) {
	// the Lua drops a walk with no stall record, or with no start time, at once
	return !stall.active || !stall.walked || static_cast<float>(now - stall.walkFrom) >= stall.walkFor;
}

void EndWalk(ReachStall& stall, Step now) {
	if (!stall.active)
		return;
	stall.since = now;
	stall.best = std::numeric_limits<float>::infinity();
}

} // namespace KT1::Core::Orders
