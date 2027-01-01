/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the move tracking walk behind TrackStep.h (ord_orders.lua TrackMoves, Fail, ApplyRedirect,
// QueuedBehind, AheadMoving and EngineEndsBlocked; LUA-FREE S10), in the Lua's statement order. No engine include.

#include "TrackStep.h"

#include <algorithm>

#include "Game/KT1/Core/Common/DetMath.h"
#include "TieBreak.h"

namespace KT1::Core::Orders {

namespace {

struct Pass {
	State& state;
	const TrackParams& p;
	const TrackSettings& set;
	Step now;
	TrackPort& port;
	TrackOutput& out;
	bool hold = false;               // a fill that goes first waited for budget
	Step longest = NO_STEP;          // since when the longest-waiting of those was due
	bool released = false;           // the held refills' one slot is taken
	Step oldest = NO_STEP;           // the longest ago a refill waiting its turn was filled
	int32_t knownSquares = 0;        // charged for answers from known areas
	bool newAreas = false;           // State::areas grew: those no move rests on any more go
};

// the unit being visited
struct Mover {
	const TrackFacts& f;
	const DefFacts& def;
};

float Gap2(float ax, float az, float bx, float bz) {
	const float dx = ax - bx;
	const float dz = az - bz;
	return dx * dx + dz * dz;
}

// moves[u], or nullptr
const MoveTrack* Held(const State& s, UnitId unit) {
	const DenseIndex::Slot slot = s.SlotOf(unit);
	return (slot != DenseIndex::NONE && s.move[slot].active) ? &s.move[slot] : nullptr;
}

// moves[u] = m
void Store(State& s, const Mover& u, const MoveTrack& m) {
	const DenseIndex::Slot slot = s.Track(u.f.unit, u.f.defId);
	if (slot == DenseIndex::NONE)
		return;
	s.move[slot] = m;
	s.moveUnits.Insert(u.f.unit);
}

// moves[u] = nil
void Drop(State& s, UnitId unit) {
	const DenseIndex::Slot slot = s.SlotOf(unit);
	if (slot != DenseIndex::NONE)
		s.move[slot] = MoveTrack{};
	s.moveUnits.Erase(unit);
}

void Give(Pass& w, const TrackOrder& order) {
	w.out.orders.push_back(order);
	w.port.Give(order);
}

// order_failed and GG.Ord.failures
void RecordFailure(Pass& w, const Mover& u, FailReason why) {
	const DenseIndex::Slot slot = w.state.Track(u.f.unit, u.f.defId);
	if (slot != DenseIndex::NONE)
		w.state.failedAt[slot] = w.now;
	w.port.Failed(u.f.unit, why);
	const Failure failure{u.f.unit, w.now, why};
	w.state.failures.push_back(failure);
	w.out.failed.push_back(failure);
}

// Lua Fail: the move's order is removed, the failure published and the track dropped
void Fail(Pass& w, const Mover& u, const MoveTrack& m, FailReason why) {
	Give(w, {u.f.unit, TrackOrderKind::Remove, m.tag, 0, 0, 0});
	RecordFailure(w, u, why);
	Drop(w.state, u.f.unit);
}

bool Ends(Pass& w, const Mover& u) {
	// the move type is read only where the answer is still open (a SupCom def, the engine not known yet)
	RouteFacts route;
	if (u.def.Has(DefFlag::OwnMove) && w.state.routeEngine < 0)
		route = w.port.Route(u.f.unit);
	return EngineEndsBlocked(w.state, &u.def, route, w.set.routeFollow);
}

// Lua QueuedBehind: a friendly unit that can move just ahead toward the goal
bool QueuedBehind(Pass& w, const Mover& u, const MoveTrack& m) {
	float px = 0;
	float pz = 0;
	if (!AheadPoint(u.f.x, u.f.z, m.gx, m.gz, w.p, px, pz))
		return false;
	for (const AheadUnit& v: w.port.Ahead(u.f.unit, px, pz, w.p.aheadRadius)) {
		if (v.unit != u.f.unit)
			return true;
	}
	return false;
}

// Lua AheadMoving: one of them moves, or its own tracked move moved recently
bool AheadMoving(Pass& w, const Mover& u, const MoveTrack& m) {
	float px = 0;
	float pz = 0;
	if (!AheadPoint(u.f.x, u.f.z, m.gx, m.gz, w.p, px, pz))
		return false;
	for (const AheadUnit& v: w.port.Ahead(u.f.unit, px, pz, w.p.aheadRadius)) {
		if (v.unit != u.f.unit && CountsAsProgressing(v.speed, Held(w.state, v.unit), w.now, w.p))
			return true;
	}
	return false;
}

// one of them drives now. A tracked move that moved recently does not count here: two that wait for each other would keep each other waiting
bool DrivesAhead(Pass& w, const Mover& u, const MoveTrack& m) {
	float px = 0;
	float pz = 0;
	if (!AheadPoint(u.f.x, u.f.z, m.gx, m.gz, w.p, px, pz))
		return false;
	if (const auto known = w.port.DrivesKnown(u.f.unit, px, pz, w.p.aheadRadius, w.p.movingSpeed))
		return *known;
	for (const AheadUnit& v: w.port.Ahead(u.f.unit, px, pz, w.p.aheadRadius)) {
		if (v.unit != u.f.unit && CountsAsProgressing(v.speed, nullptr, w.now, w.p))
			return true;
	}
	return false;
}

// ---- the redirect --------------------------------------------------------------------------------------------------

int32_t Squares(const Pass& w, const FillAnswer& a) { return (a.cost >= 0) ? a.cost : a.hasVisited ? static_cast<int32_t>(a.visited) : w.p.fillSquares; }

void Charge(Pass& w, const FillAnswer& a) {
	constexpr int32_t ENOUGH = 1000000000;   // DESIGN: the sum stays within 32 bits; the next pass keeps one whole fill of it
	if (w.state.fillSquaresUsed < ENOUGH)
		w.state.fillSquaresUsed += Squares(w, a);
}

// Lua ApplyRedirect, R1 ties: of the reachable points as near the goal as (nx, nz), the one nearest the unit (TieBreak.h).
// first: the fill that led here. Where it ran to its limit, fewer fills change nothing else: the debt is past the cap the next pass puts on it
// already, and an area larger than the limit is never kept as closed
void BreakTies(Pass& w, const Mover& u, const MoveTrack& m, const FillAnswer& first, bool exact, float& nx, float& nz) {
	const TieAsk t{m.gx, m.gz, u.f.x, u.f.z, w.set.mapX, w.set.mapZ, w.p.tieTolerance, w.p.tiePoints, exact};
	const float r = DetMath::Dist2(nx - m.gx, nz - m.gz);
	const auto point = [&](int32_t k, float& px, float& pz) { TiePoint(k, m.gx, m.gz, r, w.p, px, pz); };
	const auto answer = [&](const FillAnswer& a) {
		Charge(w, a);
		return TieAnswer{a.verdict == Reach::Reachable, a.hasNearest, a.nx, a.nz};
	};
	if (w.p.tiesNearest && first.verdict == Reach::Undecided && Squares(w, first) >= w.p.fillSquares)
		BreakTiesNearest(t, r, point, [&](int32_t k, float& px, float& pz) { return answer(w.port.ProbeTie(u.f.unit, k, px, pz)); }, nx, nz);
	else
		BreakTiesInTurn(t, r, point, [&](int32_t k, float& px, float& pz) { return answer(w.port.Probe(u.f.unit, k, px, pz)); }, nx, nz);
}

// the redirect's move put in front: INSERT at the queue's head
void InsertMove(Pass& w, UnitId unit, float tx, float tz) {
	const float ty = w.port.GroundHeight(unit, tx, tz);
	Give(w, {unit, TrackOrderKind::InsertMove, 0, tx, ty, tz});
}

void WriteStop(Pass& w, const Mover& u, float x, float z) {
	const DenseIndex::Slot slot = w.state.Track(u.f.unit, u.f.defId);
	if (slot != DenseIndex::NONE)
		w.state.stop[slot] = {true, x, z};
	w.port.SetStopPoint(u.f.unit, x, z);
	w.out.stops.push_back({u.f.unit, x, z});
}

// PTH-003 R1: only a newly inserted move can own the redirect. INSERT can be refused or finish immediately.
void ApplyRedirect(Pass& w, const Mover& u, const MoveTrack& m, const FillAnswer& answer) {
	float nx = answer.nx, nz = answer.nz;
	const bool exact = w.port.Route(u.f.unit).exactGoal;
	// A completed exact fill has already ranked every reachable footprint centre against
	// the player's point. Probing a circle with a tolerance can only replace it with a worse stop.
	if (!exact || answer.verdict != Reach::Unreachable)
		BreakTies(w, u, m, answer, exact, nx, nz);
	const int32_t tries = m.tries;
	float tx = 0;
	float tz = 0;
	RedirectAim(u.f.x, u.f.z, nx, nz, exact, w.p, tx, tz);
	// A non-exact mover aims past the stop by its arrival radius. The engine rejects moves outside
	// [0, map extent - 1], so shorten only that extra distance when the stop is near the edge.
	const auto room = [](float stop, float aim, float extent) {
		if (aim < 0 && aim < stop) return stop / (stop - aim);
		if (aim > extent - 1 && aim > stop) return (extent - 1 - stop) / (aim - stop);
		return 1.0f;
	};
	const float fraction = std::min(room(nx, tx, w.set.mapX), room(nz, tz, w.set.mapZ));
	if (fraction < 1.0f && w.set.mapX >= 1 && w.set.mapZ >= 1) {
		tx = std::clamp(nx + (tx - nx) * fraction, 0.0f, w.set.mapX - 1);
		tz = std::clamp(nz + (tz - nz) * fraction, 0.0f, w.set.mapZ - 1);
	}
	InsertMove(w, u.f.unit, tx, tz);
	uint32_t tag = 0;
	// Read before removing the original. Afterwards a queued waypoint could be mistaken for the redirect.
	if (!w.port.FrontTag(u.f.unit, tag) || tag == m.tag || tag == u.f.tag) {
		Fail(w, u, m, FailReason::Unreachable);
		return;
	}
	Give(w, {u.f.unit, TrackOrderKind::Remove, m.tag, 0, 0, 0});
	WriteStop(w, u, nx, nz);
	Store(w.state, u, RedirectedTrack(tag, nx, nz, tx, tz, w.now, NO_STEP, tries));
}

// ---- the fill ------------------------------------------------------------------------------------------------------

// fix 1's and fix 3's condition: a land unit outside a factory whose goal lies beyond the flood
bool FarOnOpenGround(Pass& w, const Mover& u, const MoveTrack& m) {
	return !u.def.Has(DefFlag::Naval) && OrderFillBeyond(u.f.x, u.f.z, m.gx, m.gz, w.p.beyond)
		&& !w.port.InFactory(u.f);
}

// An order's own fill, or one whose answer is used at once: these go before the other refills. After a pass that ran out of budget the one
// waiting longest goes first; the visits' order alone would let units of low id with dear repeats hold back one of high id for good.
bool FillNow(Pass& w, Step due) {
	if (BudgetLeft(w.state, w.p) && (w.state.fillTurn == NO_STEP || due <= w.state.fillTurn))
		return true;
	w.hold = true;
	if (w.longest == NO_STEP || due < w.longest)
		w.longest = due;
	return false;
}

// since when a move's first fill or a repeat has been due; a fill asked for between the repeats (a change at the goal, the make-up): since the last
Step DueSince(const MoveTrack& m, bool regular) { return IsOrderFill(m) ? m.start : regular ? m.nextReach : m.reachAt; }

// A refill that only looks for a change: the one filled longest ago first, so that with a short budget none is left out for good. While
// orders' own fills wait, none goes but one released every REFILL_SLOT passes, whatever is left of the budget.
bool RefillsTurn(Pass& w, const MoveTrack& m) {
	const Step turn = w.state.refillTurn;
	if (w.p.fillBudget == 0)
		return true;
	if (turn <= REFILLS_RELEASE) {
		if (!w.released && m.reachAt <= REFILLS_RELEASE - turn)
			return w.released = true;
	} else if (BudgetLeft(w.state, w.p) && (turn == NO_STEP || m.reachAt <= turn)) {
		return true;
	}
	if (w.oldest == NO_STEP || m.reachAt < w.oldest)
		w.oldest = m.reachAt;
	return false;
}

// State::refillTurn after the pass
Step NextTurn(const Pass& w) {
	if (!w.hold)
		return w.oldest;
	const bool release = w.oldest != NO_STEP && w.now / w.p.period % REFILL_SLOT == REFILL_SLOT - 1;
	return release ? REFILLS_RELEASE - w.oldest : REFILLS_HOLD;
}

// The answer from an area another unit's fill found closed in this pass: it takes a scan, no fill, so it does not wait for the budget
// (an area larger than the budget would else be filled anew for each unit in it). It has a limit of its own.
bool FillFromKnown(Pass& w, const Mover& u, const MoveTrack& m, FillAnswer& a) {
	constexpr int32_t KNOWN_BUDGETS = 2;   // DESIGN: at 1/64 of a square's fill per square scanned, 2 million squares a pass
	constexpr int32_t LOOKUP = 4;          // DESIGN: squares; asking whether the area is known
	if (w.p.fillBudget == 0 || w.knownSquares >= KNOWN_BUDGETS * w.p.fillBudget)
		return false;
	w.knownSquares += LOOKUP;
	if (!w.port.FillKnown(u.f.unit, m.gx, m.gz, a))
		return false;
	w.knownSquares += std::max(a.cost, 0);
	return true;
}

// the order's own fill: recorded unrun for a far goal (fix 1), or run when there is budget (fix 2, RunFill)
bool OrderFillAllowed(Pass& w, const Mover& u, MoveTrack& m) {
	if (!IsOrderFill(m))
		return true;
	if (w.p.skipFarOrderFill && FarOnOpenGround(w, u, m)) {
		RecordSkippedFill(m, u.f.unit, w.now, u.f.x, u.f.z, w.p);
		return false;
	}
	return true;
}

// a refill: only when something could have changed the verdict, and not a far undecided flood again (fix 3)
bool RefillAllowed(Pass& w, const Mover& u, MoveTrack& m) {
	if (m.nextReach == NO_STEP)
		return true;
	if (!RefillDue(m, w.now, u.f.x, u.f.z, w.state.changes, w.set.terrainDeforms, w.p)) {
		PostponeRefill(m, u.f.unit, w.now, w.p);
		return false;
	}
	// the look ahead is asked only where it can decide: an unreachable answer, the unit standing long enough
	const bool stood = m.lastReach == Reach::Unreachable && m.still != NO_STEP && static_cast<float>(w.now - m.still) >= w.p.trustStill;
	if (!u.def.Has(DefFlag::Naval) && !UnreachableRefillUseful(m, w.now, u.f.x, u.f.z, w.state.changes, stood && QueuedBehind(w, u, m), w.p)
		&& ClosedAreaHolds(w.state, m, u.f.x, u.f.z, w.port.Shape(u.f.unit))) {
		PostponeRefill(m, u.f.unit, w.now, w.p);
		return false;
	}
	if (m.lastReach == Reach::Undecided && w.p.skipFarRefill && FarOnOpenGround(w, u, m)) {
		RecordSkippedFill(m, u.f.unit, w.now, u.f.x, u.f.z, w.p);
		return false;
	}
	return true;
}

// whether the fill's verdict moves the order, with StaleFill's refusal
bool WantsRedirect(Pass& w, const Mover& u, const MoveTrack& m, const FillAnswer& a) {
	RedirectQuery q;
	q.naval = u.def.Has(DefFlag::Naval);
	q.verdict = a.verdict;
	q.hasNearest = a.hasNearest;
	q.nx = a.nx;
	q.nz = a.nz;
	q.gx = m.gx;
	q.gz = m.gz;
	q.hasVisited = a.hasVisited;
	q.visited = a.visited;
	// standing in a queue is not the engine giving up (PTH-002)
	if (m.still != NO_STEP && !QueuedBehind(w, u, m))
		q.stillSteps = static_cast<float>(w.now - m.still);
	const Redirect r = RedirectUnreachable(q, w.p);
	if (r == Redirect::No || (r == Redirect::IfBoxed && !w.port.BoxedIn(u.f)))
		return false;
	const bool stale = StaleIfNotBoxed(u.f.x, u.f.z, a.hasNearest, a.nx, a.nz, m.gx, m.gz, w.p.endSlack);
	return !(stale && !w.port.BoxedIn(u.f));
}

// the schedule, the fill when due and the redirect; true: the move was redirected (and its track stored)
// waits: a fill whose answer this move needs is due and waits for the budget
bool RunFill(Pass& w, const Mover& u, MoveTrack& m, bool here, bool& waits) {
	// PTH-003 R2: a change near the goal is checked at once, within the pass's fill budget (a burst of structures near many
	// goals must not flood every mover in one pass; the rest follow in later passes)
	const bool regular = FillWanted(m, w.now, here, w.p);
	const bool goalChanged = !regular && GoalChangedSinceFill(m, w.state.changes, here, w.p);
	bool due = (regular || goalChanged) && OrderFillAllowed(w, u, m) && RefillAllowed(w, u, m);
	bool inTurn = due && regular && m.nextReach != NO_STEP && m.lastReach != Reach::Unreachable;
	if (MakeUpFillWanted(m, w.now, here, w.p) && !QueuedBehind(w, u, m)) {
		due = true;
		inTurn = false;
	}
	if (!due)
		return false;
	FillAnswer a;
	if (!FillFromKnown(w, u, m, a)) {
		if (inTurn ? !RefillsTurn(w, m) : !FillNow(w, DueSince(m, regular && !m.skipped))) {
			waits = !inTurn;
			return false;
		}
		a = w.port.Fill(u.f.unit, m.gx, m.gz, (m.nextReach != NO_STEP) ? FillKind::Refill : FillKind::Order);
		Charge(w, a);
	}
	NoteFill(m, u.f.unit, w.now, u.f.x, u.f.z, a.verdict, w.p);
	if (a.verdict == Reach::Unreachable) {
		const int32_t last = w.state.lastArea;
		m.area = KeepArea(w.state, a.area);
		w.newAreas = w.newAreas || w.state.lastArea != last;
		m.shape = a.shape;
		m.offGrid = a.offGrid;
		m.pocket = a.hasVisited && a.visited <= w.p.redirectSmallFill;
	}
	if (!WantsRedirect(w, u, m, a))
		return false;
	Store(w.state, u, m);
	ApplyRedirect(w, u, m, a);
	return true;
}

// ---- the two walks of one unit -------------------------------------------------------------------------------------

// the clocks of a move that goes on: forced stops, the redirect's stop point, stuck and give-up
void CheckClocks(Pass& w, const Mover& u, MoveTrack& m, float dist, bool waits) {
	RouteFacts route;
	if (u.def.Has(DefFlag::OwnMove))
		route = w.port.Route(u.f.unit);
	// waiting its turn at a gap stops the clocks like a forced stop (PTH-009 v2 R2: none gives up there)
	// so does the turn a slow turner makes before it drives off: a giant creeps round at under moving_speed and gains nothing for
	// seconds (pr-roster-39, L21351). Bounded by one whole turn from the order, so a unit that spins in a corner still gives up.
	const bool turnsOff = route.turning && static_cast<float>(w.now - m.start) <= route.fullTurn;
	// DESIGN (PTH-002-E): and so does traffic that passes just ahead. AheadMoving below only held the end off while the clocks ran on, and the
	// order ended as the last one had passed and the way was free. The original has no clock by place at all (faf-re CAiPathNavigator.cpp:1833-1863:
	// over 30 ticks in a row without any change of place, and then it first tries the way on); ours stays, for a unit jostled in a crowd at its goal
	// (PTH-002-J). So not once the goal lies in the circle that is searched: there it stands in line for its place, and has it when the clock ends
	const bool atGoal = dist <= w.p.ahead + w.p.aheadRadius;
	const bool traffic = route.waitsForTraffic && !atGoal && DrivesAhead(w, u, m);
	if (u.f.stunned || u.f.carried || route.waitsAtGap || turnsOff || traffic)      // CMB-023 v2 R7
		ForcedStop(m, u.f.x, u.f.z, w.now);
	NoteSpeed(m, u.f.speed, w.now, w.p);
	// PARITY: faf-re CAiPathNavigator.cpp:1833-1863: any change of place, a nudge too, starts the standing count again. One that is only nudged to
	// and fro still gives up by its place (WaitedByPosition)
	if (route.moved)
		m.still = NO_STEP;
	// PTH-008 v4 R4: standing beyond a covered goal with the order held is neither stuck nor without progress
	if (route.holdsCross) {
		Store(w.state, u, m);
		return;
	}
	if (EndsAtRedirectStop(m, dist, w.now, w.p)) {
		Fail(w, u, m, FailReason::Unreachable);
		return;
	}
	// DESIGN: a move is not given up while its fill waits for the budget: the answer may redirect it. Its own first answer it waits for
	// however long the queue is (a skipped fill is one too), a repeat no longer than refillMax
	const bool first = IsOrderFill(m) || m.skipped;
	if (waits && (first || static_cast<float>(w.now - m.reachAt) < w.p.refillMax)) {
		Store(w.state, u, m);
		return;
	}
	const bool engineEnds = Ends(w, u);
	// PARITY: faf-re CAiPathNavigator.cpp:1833-1863, pr-move-107: over 30 ticks in a row without any change of place, not 2 s, and no end for a
	// unit that still gets on by small steps, as tanks do that get into line at the mouth of a gap (L23299)
	const bool stuck = !engineEnds && IsStuck(m, dist, w.now, w.p) && (!route.restClock || AtRest(m, w.now));
	const float wait = route.restClock ? PlaceClock(m, dist, w.now, w.p) : w.p.giveUp;
	const bool waited = !engineEnds && WaitedByPosition(m, u.f.x, u.f.z, w.now, w.p, wait) && !AheadMoving(w, u, m);
	if (stuck && !QueuedBehind(w, u, m))
		Fail(w, u, m, FailReason::Unreachable);
	else if (waited && dist > w.p.endSlack)
		Fail(w, u, m, FailReason::NoProgress);
	else
		Store(w.state, u, m);
}

// a player's MOVE is in front
void FollowMove(Pass& w, const Mover& u) {
	const MoveTrack* held = Held(w.state, u.f.unit);
	MoveTrack m;
	if (held != nullptr && held->tag == u.f.tag) {
		m = *held;
	} else {
		m = BeginTrack(u.f.tag, u.f.goalX, u.f.goalZ, w.now, u.f.x, u.f.z);
		Store(w.state, u, m);
		if (!w.port.InFactory(u.f) && w.port.BoxedIn(u.f)) {   // PTH-004 R5: at once (not in a yard)
			Fail(w, u, m, FailReason::BoxedIn);
			return;
		}
	}
	m.nextTag = u.f.nextTag;
	const float dist = DetMath::Dist2(u.f.x - m.gx, u.f.z - m.gz);
	NoteGain(m, dist, w.now, w.p);
	const bool here = !w.port.InsideStructure(u.f);          // BLD-001 R5: not inside a new footprint
	bool waits = false;
	if (RunFill(w, u, m, here, waits))
		return;                                              // tracked from the next pass
	CheckClocks(w, u, m, dist, waits);
}

// the engine dropped the move at once (PTH-003 v2 R1, land classes); true: it was redirected
bool RedirectDropped(Pass& w, const Mover& u, const MoveTrack& m) {
	if (Ends(w, u) && !(w.port.Route(u.f.unit).endStep < m.start))
		return false;
	const float age = static_cast<float>(w.now - m.start);
	if (!EngineDropped(age, u.f.x, u.f.z, m.hasStartPos, m.sx, m.sz, m.gx, m.gz, w.p))
		return false;
	FillAnswer a;
	if (!FillFromKnown(w, u, m, a)) {
		a = w.port.Fill(u.f.unit, m.gx, m.gz, FillKind::Drop);
		Charge(w, a);   // run at once, paid off by the later passes
	}
	if (a.verdict == Reach::Reachable || !a.hasNearest || !ShortOfGoal(u.f.x, u.f.z, a.nx, a.nz, w.p))
		return false;
	ApplyRedirect(w, u, m, a);
	return true;
}

// a redirected move gone at once, the unit not near its point: given again; true: the new order is tracked
bool GiveAgain(Pass& w, const Mover& u, const MoveTrack& m) {
	const bool away = ShortOfGoal(u.f.x, u.f.z, m.gx, m.gz, w.p);
	if (!RetryDroppedRedirect(m, away, !u.f.hasCommand, w.now, w.p))
		return false;
	InsertMove(w, u.f.unit, m.aimX, m.aimZ);
	uint32_t tag = 0;
	if (!w.port.FrontTag(u.f.unit, tag))
		return false;
	Store(w.state, u, RedirectedTrack(tag, m.gx, m.gz, m.aimX, m.aimZ, w.now, m.start, m.tries + 1));
	return true;
}

// no player's MOVE in front: a tracked move has ended
void EndedMove(Pass& w, const Mover& u) {
	const MoveTrack* held = Held(w.state, u.f.unit);
	if (held == nullptr)
		return;
	const MoveTrack m = *held;
	if (!m.failOnEnd && !u.f.hasCommand && RedirectDropped(w, u, m))
		return;
	if (m.failOnEnd) {
		if (GiveAgain(w, u, m))
			return;
		RecordFailure(w, u, FailReason::Unreachable);
	} else if (m.unreach && ShortOfGoal(u.f.x, u.f.z, m.gx, m.gz, w.p)) {
		RecordFailure(w, u, FailReason::Unreachable);        // the engine ended it short of an unreachable goal
	}
	Drop(w.state, u.f.unit);
}

// The engine deleted a unit whose move is tracked (a dying unit's move, tracked again after its UnitDestroyed): the Lua
// walk reads no command for it (its def cached), so the move ends there, as a failure when it was a redirect
void GoneUnit(Pass& w, UnitId unit) {
	const MoveTrack* held = Held(w.state, unit);
	if (held == nullptr)
		return;
	if (held->failOnEnd) {
		const DenseIndex::Slot slot = w.state.SlotOf(unit);
		w.state.failedAt[slot] = w.now;
		w.port.Failed(unit, FailReason::Unreachable);
		const Failure failure{unit, w.now, FailReason::Unreachable};
		w.state.failures.push_back(failure);
		w.out.failed.push_back(failure);
	}
	Drop(w.state, unit);
}

// The engine dropped the move at once and the order queued behind it is in front (a new order of the player's has another tag). PARITY: faf-re
// ai/CAiPathNavigator.cpp:1113-1121, ai/IAiCommandDispatchImpl.cpp:1005-1021: a move to a closed goal is driven to the nearest cell whether
// or not more is queued, and the next order starts when it ends
bool DroppedBeforeNext(Pass& w, const Mover& u) {
	const MoveTrack* held = Held(w.state, u.f.unit);
	if (held == nullptr || held->failOnEnd || !u.f.hasCommand || held->nextTag == 0 || u.f.tag != held->nextTag)
		return false;
	const MoveTrack m = *held;
	return RedirectDropped(w, u, m);
}

// Lua: a ground mover, not carried; its front a MOVE without OPT_INTERNAL, else the end of a tracked move
void VisitMover(Pass& w, UnitId unit) {
	TrackFacts f;
	if (!w.port.Read(unit, f)) {
		w.out.missing.push_back(unit);
		GoneUnit(w, unit);
		return;
	}
	const DefFacts* def = w.state.Def(f.defId);
	if (def == nullptr || !def->GroundMover() || f.carried)
		return;
	const Mover u{f, *def};
	if (DroppedBeforeNext(w, u))
		return;
	if (f.hasCommand && f.kind == CommandKind::Move && !f.internal)
		FollowMove(w, u);
	else
		EndedMove(w, u);
}

// Lua RS.Movers: the list handed in, then the tracked units not in it, ascending
void OrderOfVisits(const State& s, std::span<const UnitId> movers, TrackOutput& out) {
	out.others.assign(movers.begin(), movers.end());
	std::sort(out.others.begin(), out.others.end());
	out.visited.assign(movers.begin(), movers.end());
	for (const UnitId unit: s.moveUnits) {
		if (!std::binary_search(out.others.begin(), out.others.end(), unit))
			out.visited.push_back(unit);
	}
}

void CollectDue(const Pass& w) {
	for (const UnitId unit: w.state.moveUnits) {
		const MoveTrack* m = Held(w.state, unit);
		if (m == nullptr)
			continue;
		const DefFacts* def = w.state.DefOf(unit);
		const bool engineEnds = w.state.routeEngine == 1 && def != nullptr && def->Has(DefFlag::OwnMove);
		TrackDue due{unit, NO_STEP, NO_STEP};
		if (!engineEnds)
			due = {unit, StaleDue(*m, w.p), GiveUpDue(*m, w.p)};
		w.out.due.push_back(due);
	}
}

} // namespace

void TrackOutput::Clear() {
	visited.clear();
	orders.clear();
	stops.clear();
	failed.clear();
	due.clear();
	missing.clear();
	others.clear();
	fillSquares = 0;
}

OrderIssue ToIssue(const TrackOrder& order, const TrackOrderIds& ids) {
	OrderIssue issue;
	issue.unit = order.unit;
	if (order.kind == TrackOrderKind::Remove) {
		issue.id = ids.remove;
		issue.params[issue.numParams++] = static_cast<float>(order.tag);
		return issue;
	}
	issue.id = ids.insert;
	issue.options = ids.alt;
	// position 0, the order's id, its options (none), then the point
	for (const float v: {0.0f, static_cast<float>(ids.move), 0.0f, order.x, order.y, order.z})
		issue.params[issue.numParams++] = v;
	return issue;
}

void NoteStopped(State& state, UnitId unit) { Drop(state, unit); }

bool RemovesTracked(const State& state, UnitId unit, std::span<const float> named, bool byKind, int32_t moveKind) {
	const MoveTrack* held = Held(state, unit);
	if (held == nullptr)
		return false;
	const int32_t value = byKind ? moveKind : static_cast<int32_t>(held->tag);
	return std::any_of(named.begin(), named.end(), [value](float v) { return static_cast<int32_t>(v) == value; });
}

void NoteFresh(State& state, UnitId unit, int32_t defID, Step now) {
	const DefFacts* def = state.Def(defID);
	if (def == nullptr || !def->GroundMover())
		return;
	const DenseIndex::Slot slot = state.Track(unit, defID);
	if (slot == DenseIndex::NONE)
		return;
	state.fresh[slot] = now;
	state.freshUnits.Insert(unit);
}

// Lua: for u, ff in pairs(fresh) do if f > ff then fresh[u] = nil end end
void DropStaleFresh(State& state, Step now) {
	for (int32_t i = state.freshUnits.Size() - 1; i >= 0; --i) {
		const UnitId unit = state.freshUnits.Ids()[i];
		const DenseIndex::Slot slot = state.SlotOf(unit);
		if (slot != DenseIndex::NONE && !(now > state.fresh[slot]))
			continue;
		if (slot != DenseIndex::NONE)
			state.fresh[slot] = NO_STEP;
		state.freshUnits.Erase(unit);
	}
}

bool EngineEndsBlocked(State& state, const DefFacts* def, const RouteFacts& route, bool routeFollow) {
	if (def == nullptr || !def->Has(DefFlag::OwnMove))
		return false;
	if (state.routeEngine < 0)
		state.routeEngine = (route.routeWaits && routeFollow) ? 1 : 0;
	return state.routeEngine == 1;
}

void WalkTracking(State& state, const TrackParams& params, const TrackSettings& settings, Step now,
                  std::span<const UnitId> movers, TrackPort& port, TrackOutput& out) {
	out.Clear();
	// What a fill took beyond one pass's budget is paid off by the passes after it, one whole fill at most: moves the engine drops are
	// filled at once whatever the budget, and a burst of them must not keep every order waiting for seconds.
	state.fillSquaresUsed = (params.fillBudget == 0) ? 0 : std::max(0, std::min(state.fillSquaresUsed, params.fillSquares) - params.fillBudget);
	const int32_t owed = state.fillSquaresUsed;
	Pass w{state, params, settings, now, port, out};
	OrderOfVisits(state, movers, out);
	for (const UnitId unit: out.visited)
		VisitMover(w, unit);
	DropStaleFresh(state, now);
	CollectDue(w);
	state.refillTurn = NextTurn(w);
	state.fillTurn = BudgetLeft(state, params) ? NO_STEP : w.longest;   // budget over: only the turn held the rest back
	if (w.newAreas)
		DropUnusedAreas(state);
	out.fillSquares = state.fillSquaresUsed - owed;
}

} // namespace KT1::Core::Orders
