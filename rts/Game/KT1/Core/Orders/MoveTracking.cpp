/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: move tracking's pure rules behind MoveTracking.h, ported from ord_orders.lua as the Lua has them
// (LUA-FREE S10; port, then correct). Each function names its Lua. Float maths in the Lua's order. No engine include.

#include "MoveTracking.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "OrdersConfig.h"
#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/Standers.h"

namespace KT1::Core::Orders {

namespace {

constexpr float PI = 3.14159265358979323846f;   // DESIGN: the Lua's math.pi

float Sq(float x) { return x * x; }
float Gap2(float ax, float az, float bx, float bz) { return Sq(ax - bx) + Sq(az - bz); }

// the first whole step difference that is >= a float number of steps
Step WholeSteps(float steps) { return static_cast<Step>(std::ceil(steps)); }

// now - since >= steps, as the Lua compares frames
bool Passed(Step now, Step since, float steps) { return static_cast<float>(now - since) >= steps; }

// point k of `count` evenly round a circle: the Lua's a = k * math.pi / (count / 2)
void CirclePoint(int32_t k, int32_t count, float x, float z, float r, const Trig& trig, float& px, float& pz) {
	assert(trig.cos != nullptr && trig.sin != nullptr);
	const float halfTurn = static_cast<float>(count) / 2;   // DESIGN: points per half turn
	const float a = static_cast<float>(k) * PI / halfTurn;
	px = x + trig.cos(a) * r;
	pz = z + trig.sin(a) * r;
}

void SetTimes(TrackParams& p, const OrdersConfig& c) {
	const float sps = static_cast<float>(Rate::StepsPerSecond());
	const TrackConfig& t = c.track;
	p.period = Rate::Every(t.period_s);                      // Lua: H.Every(0.1)
	p.refill = Rate::Every(t.refill_s);                      // Lua: FPS
	// the engine ends such a move at the unit's own turn of its half second round, and the pass sees that up to a period later: without the
	// period, a move given on two of the round's 15 steps was taken for one that had ended (PROBE-MOVE3-GOROUND-NEXT-ORDER-ANY-STEP)
	p.retryWindow = static_cast<float>(Rate::Every(t.retry_window_s) + p.period);
	p.giveUp = t.give_up_s * sps;                            // Lua: OV.ord.give_up_time * FPS
	p.aheadRecent = t.ahead_recent_s * sps;
	p.stuckStill = t.stuck_still_s * sps;
	p.stuckNoGain = t.stuck_no_gain_s * sps;
	p.stopStill = t.stop_still_s * sps;
	p.trustStill = t.trust_still_s * sps;
	p.refillMax = c.refill.max_s * sps;
	p.movingSpeed = t.moving_speed_elmo_s / sps;             // Lua: 0.1 elmo per frame at 30
}

} // namespace

TrackParams MakeTrackParams(const OrdersConfig& config) {
	const TrackConfig& t = config.track;
	TrackParams p;
	SetTimes(p, config);
	p.arrive = config.ArrivalElmo();                         // Lua: ARRIVE
	p.endSlack = p.arrive + t.end_slack_elmo;                // Lua: ARRIVE + 8
	p.progressMin = t.progress_min_elmo;
	p.gain = t.gain_mu * config.elmos_per_mu;                // Lua: MU
	p.ahead = t.ahead_elmo;
	p.aheadRadius = t.ahead_radius_elmo;
	p.redirectNear = t.redirect_near_elmo;
	p.redirectSmallFill = static_cast<float>(t.redirect_small_fill);
	p.tieTolerance = t.tie_tolerance_elmo;
	p.beyond = BeyondElmo(config);
	p.refillNear = config.refill.near_elmo;
	p.refillMoved = config.refill.moved_elmo;
	p.fillSquares = t.fill_squares;
	p.fillBudget = t.fill_budget_squares;
	p.tiePoints = t.tie_points;
	p.retryMax = t.retry_max;
	p.schedule = config.refill.schedule;
	p.skipFarOrderFill = t.skip_far_order_fill;
	p.skipFarRefill = t.skip_far_refill;
	return p;
}

// Lua GameFrame: f % H.Every(0.1) == 0 or next(fresh)
bool TrackingDue(Step now, bool anyFresh, const TrackParams& p) { return now % p.period == 0 || anyFresh; }

// ---- the move's life ----------------------------------------------------------------------------------------------

// Lua TrackMoves: m = { tag, gx, gz, start = f, sx, sz }
MoveTrack BeginTrack(uint32_t tag, float gx, float gz, Step now, float sx, float sz) {
	MoveTrack m;
	m.active = true;
	m.tag = tag;
	m.gx = gx;
	m.gz = gz;
	m.start = now;
	m.hasStartPos = true;
	m.sx = sx;
	m.sz = sz;
	return m;
}

// Lua { tag, gx, gz, start, failOnEnd, aimx, aimz, tries }: ApplyRedirect (start NO_STEP: now) and the redirect given
// again (the old start)
MoveTrack RedirectedTrack(uint32_t tag, float gx, float gz, float aimX, float aimZ, Step now, Step start,
                          int32_t tries) {
	MoveTrack m;
	m.active = true;
	m.tag = tag;
	m.gx = gx;
	m.gz = gz;
	m.start = (start == NO_STEP) ? now : start;
	m.failOnEnd = true;
	m.hasAim = true;
	m.aimX = aimX;
	m.aimZ = aimZ;
	m.tries = tries;
	return m;
}

// Lua: if not m.best or d < m.best - MU then m.best, m.bestAt = d, f end
void NoteGain(MoveTrack& m, float dist, Step now, const TrackParams& p) {
	if (!m.hasBest || dist < m.best - p.gain) {
		m.hasBest = true;
		m.best = dist;
		m.bestAt = now;
	}
}

// Lua: if (speed or 0) > 0.1 then m.still = nil else m.still = m.still or f end
void NoteSpeed(MoveTrack& m, float speed, Step now, const TrackParams& p) {
	if (speed > p.movingSpeed)
		m.still = NO_STEP;
	else if (m.still == NO_STEP)
		m.still = now;
}

// Lua (CMB-023 v2 R7): m.still, m.bestAt, m.ax, m.az, m.axAt = nil, f, x, z, f
void ForcedStop(MoveTrack& m, float x, float z, Step now) {
	m.still = NO_STEP;
	m.bestAt = now;
	m.hasAnchor = true;
	m.ax = x;
	m.az = z;
	m.axAt = now;
}

// Lua WaitedTooLong, without its AheadMoving
bool WaitedByPosition(MoveTrack& m, float x, float z, Step now, const TrackParams& p, float wait) {
	if (!m.hasAnchor || Gap2(x, z, m.ax, m.az) >= p.progressMin * p.progressMin) {
		m.hasAnchor = true;
		m.ax = x;
		m.az = z;
		m.axAt = now;
		return false;
	}
	return Passed(now, m.axAt, wait);
}

bool AtRest(const MoveTrack& m, Step now) { return m.still != NO_STEP && Move::StuckAtRest(now - m.still, Rate::StepsPerSecond()); }

float PlaceClock(const MoveTrack& m, float dist, Step now, const TrackParams& p) {
	return AtRest(m, now) || dist <= GOAL_CROWD_ELMO ? p.giveUp : p.giveUp * NUDGED_GIVE_UPS;
}

// Lua: not m.skipped and m.still and f - m.still >= 2 * FPS and f - m.bestAt >= 2.5 * FPS and d > ARRIVE + 8
bool IsStuck(const MoveTrack& m, float dist, Step now, const TrackParams& p) {
	return !m.skipped && m.still != NO_STEP && Passed(now, m.still, p.stuckStill)
		&& Passed(now, m.bestAt, p.stuckNoGain) && dist > p.endSlack;
}

// Lua: m.failOnEnd and m.still and f - m.still >= FPS and d <= ARRIVE + 8
bool EndsAtRedirectStop(const MoveTrack& m, float dist, Step now, const TrackParams& p) {
	return m.failOnEnd && m.still != NO_STEP && Passed(now, m.still, p.stopStill) && dist <= p.endSlack;
}

bool ShortOfGoal(float x, float z, float gx, float gz, const TrackParams& p) {
	return Gap2(x, z, gx, gz) > p.endSlack * p.endSlack;
}

// the two times of IsStuck, whichever is later
Step StaleDue(const MoveTrack& m, const TrackParams& p) {
	if (!m.active || m.skipped || m.still == NO_STEP || m.bestAt == NO_STEP)
		return NO_STEP;
	return std::max(m.still + WholeSteps(p.stuckStill), m.bestAt + WholeSteps(p.stuckNoGain));
}

Step GiveUpDue(const MoveTrack& m, const TrackParams& p) {
	if (!m.active || !m.hasAnchor)
		return NO_STEP;
	return m.axAt + WholeSteps(p.giveUp);
}

// ---- a friend ahead -----------------------------------------------------------------------------------------------

// Lua QueuedBehind and AheadMoving: l < 1 gives false, else (x + dx / l * 24, z + dz / l * 24)
bool AheadPoint(float x, float z, float gx, float gz, const TrackParams& p, float& px, float& pz) {
	const float dx = gx - x;
	const float dz = gz - z;
	const float l = DetMath::Dist2(dx, dz);
	if (l < 1)
		return false;
	px = x + dx / l * p.ahead;
	pz = z + dz / l * p.ahead;
	return true;
}

// Lua: (sp or 0) > 0.1 or (mv and mv.axAt and f - mv.axAt < AHEAD_RECENT * FPS)
bool CountsAsProgressing(float speed, const MoveTrack* other, Step now, const TrackParams& p) {
	if (speed > p.movingSpeed)
		return true;
	return other != nullptr && other->active && other->hasAnchor
		&& static_cast<float>(now - other->axAt) < p.aheadRecent;
}

// ---- the fill's schedule -------------------------------------------------------------------------------------------

// Lua RS.BEYOND = (math.sqrt(RS.FILL_SQUARES) + 3) / 2 * RS.SQ + REDIRECT_NEAR + 4 * RS.SQ
float BeyondElmo(const OrdersConfig& config) {
	const TrackConfig& t = config.track;
	const float side = std::sqrt(static_cast<float>(t.fill_squares));
	const float halfReach = (side + t.beyond_margin_squares) / 2 * t.square_elmo;   // DESIGN: half the flood's side
	return halfReach + t.redirect_near_elmo + t.beyond_extra_squares * t.square_elmo;
}

// Lua RS.Beyond: the Chebyshev distance
bool OrderFillBeyond(float x, float z, float gx, float gz, float beyondElmo) {
	return std::max(std::fabs(x - gx), std::fabs(z - gz)) > beyondElmo;
}

// Lua: f + FPS - (f + u) % FPS (both sides non-negative)
Step NextRefill(Step now, UnitId unit, Step period) { return now + period - (now + unit) % period; }

// Lua: here and not m.failOnEnd and f >= (m.nextReach or m.start) and (not m.nextReach or f - m.bestAt >= FPS)
bool FillWanted(const MoveTrack& m, Step now, bool outsideStructures, const TrackParams& p) {
	if (!outsideStructures || m.failOnEnd)
		return false;
	if (m.nextReach == NO_STEP)
		return now >= m.start;
	return now >= m.nextReach && now - m.bestAt >= p.refill;
}

// Lua fixes 1 and 3: the undecided verdict, owed once the unit stands
void RecordSkippedFill(MoveTrack& m, UnitId unit, Step now, float x, float z, const TrackParams& p) {
	NoteFill(m, unit, now, x, z, Reach::Undecided, p);
	m.skipped = true;
}

// Lua RS.Due; RS.deform (the map deforms, or ord_reach_sched=0) refills every time
bool RefillDue(const MoveTrack& m, Step now, float x, float z, const ChangeGrid& changes, bool terrainDeforms,
               const TrackParams& p) {
	if (terrainDeforms || !p.schedule || m.reachAt == NO_STEP || m.lastReach == Reach::Unreachable)
		return true;
	if (Passed(now, m.reachAt, p.refillMax))
		return true;
	if (changes.Near(m.gx, m.gz, p.refillNear, m.reachAt) || changes.Near(x, z, p.refillNear, m.reachAt))
		return true;
	return m.lastReach == Reach::Undecided && Gap2(x, z, m.rx, m.rz) >= p.refillMoved * p.refillMoved;
}

bool UnreachableRefillUseful(const MoveTrack& m, Step now, float x, float z, const ChangeGrid& changes, bool queuedBehind, const TrackParams& p) {
	if (!p.schedule || m.reachAt == NO_STEP || m.lastReach != Reach::Unreachable)
		return true;
	if (m.still != NO_STEP && Passed(now, m.still, p.trustStill) && !queuedBehind)
		return true;
	// refused then as stale (the unit stood at its nearest point, close to the goal): pushed off it, the answer is used at once
	const float close = p.redirectNear + p.endSlack;
	if (Gap2(m.rx, m.rz, m.gx, m.gz) <= close * close)
		return true;
	return Passed(now, m.reachAt, p.refillMax) || changes.Near(m.gx, m.gz, p.refillNear, m.reachAt) || changes.Near(x, z, p.refillNear, m.reachAt);
}

bool ClosedAreaHolds(const State& state, const MoveTrack& m, float x, float z, uint8_t shape) {
	constexpr float SQUARE = 8;   // DESIGN: elmos, one square of the fill
	if (m.area == 0 || m.pocket || m.shape != shape)
		return false;
	if (m.offGrid && Gap2(x, z, m.rx, m.rz) >= SQUARE * SQUARE)
		return false;
	const auto a = std::find_if(state.areas.begin(), state.areas.end(), [&](const ClosedArea& k) { return k.id == m.area; });
	return a != state.areas.end() && state.changes.Within(a->cells, x, z) && !state.changes.AnySince(a->cells, m.reachAt);
}

int32_t KeepArea(State& state, const std::vector<int32_t>& cells) {
	if (cells.empty())
		return 0;
	for (const ClosedArea& a: state.areas) {
		if (a.cells == cells)
			return a.id;
	}
	state.areas.push_back({++state.lastArea, cells});
	return state.lastArea;
}

void DropUnusedAreas(State& state) {
	std::vector<int32_t> used;
	for (const UnitId unit: state.moveUnits.Ids()) {
		const DenseIndex::Slot slot = state.SlotOf(unit);
		if (slot != DenseIndex::NONE && state.move[slot].area != 0)
			used.push_back(state.move[slot].area);
	}
	std::sort(used.begin(), used.end());
	std::erase_if(state.areas, [&](const ClosedArea& a) { return !std::binary_search(used.begin(), used.end(), a.id); });
}

void PostponeRefill(MoveTrack& m, UnitId unit, Step now, const TrackParams& p) {
	m.nextReach = NextRefill(now, unit, p.refill);
}

// Lua: m.skipped and here and not m.failOnEnd and m.still and f - m.still >= TRUST_STILL (then: not queued, budget)
bool GoalChangedSinceFill(const MoveTrack& m, const ChangeGrid& changes, bool outsideStructures, const TrackParams& p) {
	if (!outsideStructures || m.failOnEnd || m.reachAt == NO_STEP || m.lastReach == Reach::Unreachable)
		return false;
	return changes.Near(m.gx, m.gz, p.redirectNear, m.reachAt + 1);
}
bool MakeUpFillWanted(const MoveTrack& m, Step now, bool outsideStructures, const TrackParams& p) {
	return m.skipped && outsideStructures && !m.failOnEnd && m.still != NO_STEP && Passed(now, m.still, p.trustStill);
}

// Lua: RS.budget < RS.ORDER_BUDGET
bool BudgetLeft(const State& state, const TrackParams& p) {
	return p.fillBudget == 0 || state.fillSquaresUsed < p.fillBudget;
}

// Lua: m.nextReach = ...; m.skipped = nil; m.reachAt, m.lastReach, m.rx, m.rz = f, reachable, x, z; m.unreach
void NoteFill(MoveTrack& m, UnitId unit, Step now, float x, float z, Reach verdict, const TrackParams& p) {
	m.nextReach = NextRefill(now, unit, p.refill);
	m.reachAt = now;
	m.lastReach = verdict;
	m.rx = x;
	m.rz = z;
	m.unreach = verdict == Reach::Unreachable;
	m.skipped = false;
	m.area = 0;   // the caller sets what an unreachable answer rests on
	m.offGrid = m.pocket = false;
}

// ---- the redirect --------------------------------------------------------------------------------------------------

// Lua RedirectUnreachable
Redirect RedirectUnreachable(const RedirectQuery& q, const TrackParams& p) {
	if (q.verdict != Reach::Unreachable || !q.hasNearest)
		return Redirect::No;
	if (q.naval)                                                     // REQ PTH-003 v2 R1 (ships): any distance
		return Redirect::Yes;
	if (Gap2(q.nx, q.nz, q.gx, q.gz) <= p.redirectNear * p.redirectNear)
		return Redirect::Yes;
	if (q.stillSteps >= p.trustStill)
		return Redirect::Yes;
	// a fill with no square count is never small (the Lua's visited or 1e9)
	return (q.hasVisited && q.visited <= p.redirectSmallFill) ? Redirect::IfBoxed : Redirect::No;
}

// Lua StaleFill, without its boxed()
bool StaleIfNotBoxed(float ux, float uz, bool hasNearest, float nx, float nz, float gx, float gz, float endSlack) {
	const float near = endSlack * endSlack;
	if (!hasNearest || Gap2(nx, nz, ux, uz) > near)
		return false;
	return !(Gap2(gx, gz, ux, uz) <= near);
}

bool TieNear(float px, float pz, float gx, float gz, float r, float tolerance) {
	return Gap2(px, pz, gx, gz) <= Sq(r + tolerance);
}

// Lua EngineDropped
bool EngineDropped(float ageSteps, float ux, float uz, bool hasStart, float sx, float sz, float gx, float gz,
                   const TrackParams& p) {
	if (ageSteps > p.retryWindow || !hasStart)
		return false;
	if (Gap2(ux, uz, sx, sz) > p.progressMin * p.progressMin)
		return false;
	return Gap2(gx, gz, ux, uz) > p.endSlack * p.endSlack;
}

// Lua ApplyRedirect: for k = 0, 15: a = k * math.pi / 8
void TiePoint(int32_t k, float gx, float gz, float r, const TrackParams& p, float& px, float& pz) {
	CirclePoint(k, p.tiePoints, gx, gz, r, p.trig, px, pz);
}

// Lua ApplyRedirect: al > 1 and not exact: aim past the point by the arrival radius along the approach
void RedirectAim(float x, float z, float nx, float nz, bool exactGoal, const TrackParams& p, float& tx, float& tz) {
	const float ax = nx - x;
	const float az = nz - z;
	const float al = DetMath::Dist2(ax, az);
	tx = nx;
	tz = nz;
	if (al > 1 && !exactGoal) {
		tx = nx + ax / al * p.arrive;
		tz = nz + az / al * p.arrive;
	}
}

// Lua: m.aimx and away and cid == nil and (m.tries or 0) < RETRY_MAX and f - m.start <= RETRY_WINDOW
bool RetryDroppedRedirect(const MoveTrack& m, bool away, bool noCommand, Step now, const TrackParams& p) {
	return m.hasAim && away && noCommand && m.tries < p.retryMax
		&& static_cast<float>(now - m.start) <= p.retryWindow;
}

// ---- footprint probes ----------------------------------------------------------------------------------------------

// Lua BoxedIn: for k = 0, 7: a = k * math.pi / 4
void BoxProbe(int32_t k, int32_t directions, float x, float z, float radius, const Trig& trig, float& px, float& pz) {
	CirclePoint(k, directions, x, z, radius, trig, px, pz);
}

// Lua StructureAt
bool FootprintsOverlap(float px, float pz, float hx, float hz, float vx, float vz, float vhx, float vhz) {
	return std::fabs(px - vx) < hx + vhx && std::fabs(pz - vz) < hz + vhz;
}

// Lua InFactory
bool InYard(float x, float z, float vx, float vz, float vhx, float vhz) {
	const float r = std::max(vhx, vhz);   // either facing
	return std::fabs(x - vx) < r && std::fabs(z - vz) < r;
}

// Lua InsideStructure
bool InFootprint(float x, float z, float vx, float vz, float vhx, float vhz) {
	return std::fabs(x - vx) < vhx && std::fabs(z - vz) < vhz;
}

} // namespace KT1::Core::Orders
