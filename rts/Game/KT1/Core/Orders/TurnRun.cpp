/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: see TurnRun.h. Statement order is ord_orders.lua's: the order of the orders given reaches the sim.

#include "TurnRun.h"

#include "PatrolWork.h"

#include <algorithm>

#include "OrdersConfig.h"
#include "QueueRules.h"
#include "TurnActions.h"
#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/FerryEdit.h"

namespace KT1::Core::Orders {

namespace {

constexpr int32_t FRONT = 1;         // DESIGN: entries read to see the front order
constexpr int32_t ROUTE_ENTRIES = 64; // DESIGN: queue entries read for the patrol's corners
constexpr uint8_t POINT = 3;         // DESIGN: a move's parameters, x y z

DenseIndex::Slot SlotOf(const Actor& a, UnitId unit) { return a.state.SlotOf(unit); }

OwnStep OwnOf(const Actor& a, UnitId unit) {
	const DenseIndex::Slot slot = SlotOf(a, unit);
	return slot == DenseIndex::NONE ? OwnStep{} : a.state.own[slot];
}

bool IsOwnEntry(const OwnStep& own, const OrderView& entry) {
	return own.kind != OwnKind::None && own.tag == entry.tag;
}

// the front order now; false: an empty queue
bool Front(Actor& a, UnitId unit, OrderView& out) {
	a.port.Queue(unit, FRONT, a.scratch.queue2);
	if (a.scratch.queue2.empty())
		return false;
	out = a.scratch.queue2.front();
	return true;
}

void RemoveOne(Actor& a, UnitId unit, uint32_t tag) {
	a.port.Remove(unit, std::span<const uint32_t>(&tag, 1));
}

// ord_orders.lua Insert: the step becomes the unit's own when it took the front
void InsertOwn(Actor& a, UnitId unit, CommandKind kind, std::span<const float> params, OwnKind own, int32_t target) {
	StepOrderSpec spec;
	spec.kind = kind;
	spec.numParams = static_cast<uint8_t>(std::min<size_t>(params.size(), POINT));
	std::copy_n(params.begin(), spec.numParams, spec.params);
	uint32_t tag = 0;
	if (!a.port.Insert(unit, spec, tag))
		return;
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (slot != DenseIndex::NONE)
		a.state.own[slot] = {tag, own, target};
}

void InsertOnUnit(Actor& a, UnitId unit, CommandKind kind, int32_t param, OwnKind own, int32_t target) {
	const float p = static_cast<float>(param);
	InsertOwn(a, unit, kind, std::span<const float>(&p, 1), own, target);
}

void SetShield(Actor& a, UnitId unit, DenseIndex::Slot slot, UnitId guarded) {
	a.state.guardShield[slot] = guarded;
	if (guarded == NO_UNIT)
		a.state.shieldUnits.Erase(unit);
	else
		a.state.shieldUnits.Insert(unit);
}

float Gap(const UnitView& a, const UnitView& b) { return DetMath::Dist2(a.x - b.x, a.z - b.z); }
float Gap3(const UnitView& a, const UnitView& b) { return DetMath::Dist3(a.x - b.x, a.y - b.y, a.z - b.z); }   // the leash's: CAcquireTargetTask.cpp:240-255

bool NearRoute(const std::vector<OrderView>& route, float x, float z, float reach);

// Filter before ranking so an ineligible contact cannot mask an eligible one.
UnitId NearestPatrolEnemy(Actor& a, UnitId self, const UnitView& me, float reach, const DefFacts& def) {
	const PatrolArea area = a.port.WorkArea(self);   // DS-000268: nothing outside the no-rush circle
	const float aside = PatrolAside(a.params.pursuitLimit, def.guardScan);
	BestEnemy best;   // DS-000051: by the weapon's target priorities, then nearest
	a.port.InCylinder(me.x, me.z, reach, a.scratch.near);
	for (const UnitId e: a.scratch.near) {
		UnitView v;
		if (!a.port.Unit(e, v) || v.ally == me.ally || v.dead || v.neutral || !a.port.Blip(me.ally, e) || !area.Contains(v.x, v.z))
			continue;
		if (aside > 0 && !NearRoute(a.scratch.queue, v.x, v.z, aside))
			continue;
		if (def.amoveLeash == 0 && ChaseOver(0, 0, Gap(me, v), def.reach))   // RR-21: it never leaves its route to close in
			continue;
		best.Offer(e, a.port.TargetLane(self, e), Gap(me, v), true);
	}
	return best.id;
}

// R2: an enemy near the guard itself, the first of the nearest in the engine's order. The radius is the guard's own
// scan radius (11-078), else half the shared guard radius, never past its weapons' reach; an enemy on radar counts as well
// as one in sight. PARITY:Unit.cpp:14955-14967, CUnitGuardTask.cpp:1639-1658, CAiAttackerImpl.cpp:862-867 (OR2a, OR2d)
// 11-078: the guarding unit's own scan radius from its def; a def without one (0) keeps the shared half radius
// (PLACEHOLDER: the old fixed value)
float GuardScan(const DefFacts& def, const GuardParams& p) {
	const float scan = def.guardScan > 0 ? def.guardScan : p.half;
	return def.reach > 0 ? std::min(scan, def.reach) : scan;
}

UnitId EnemyNearGuard(Actor& a, UnitId self, const UnitView& me, const DefFacts& def) {
	const PatrolArea area = a.port.WorkArea(self);   // DS-000268: the guard's own circle
	BestEnemy best;   // DS-000051: by the weapon's target priorities, then nearest
	// IN2, PARITY:faf-re Unit.cpp:15035-15041: a jammer in the scan brings its false contacts, and a guard goes for one. A patrol and an
	// attack-move never do: a contact has no body to meet their search box (CUnitPatrolTask.cpp:493-500, sim/ReconBlip.cpp:752-762)
	a.port.GuardTargets(self, me, GuardScan(def, a.params.guard), std::max(def.guardScan, def.reach), a.scratch.near);
	for (const UnitId e: a.scratch.near) {
		UnitView v;
		if (!a.port.Unit(e, v) || v.ally == me.ally || v.dead || v.neutral || !a.port.Blip(me.ally, e) || !area.Contains(v.x, v.z))
			continue;
		best.Offer(e, a.port.TargetLane(self, e), Gap(me, v), false);
	}
	return best.id;
}

// where the guard stands beside its charge
FollowFacts PlaceFacts(Actor& a, UnitId unit, UnitId guarded, const DefFacts& def, const UnitView& g, const UnitView& me) {
	FollowFacts f;
	f.gx = g.x;
	f.gy = g.y;
	f.gz = g.z;
	f.ux = me.x;
	f.uz = me.z;
	if (const auto* guardedDef = a.state.Def(g.defId)) {
		f.guardedSide = 2 * std::max(guardedDef->halfX, guardedDef->halfZ);
		f.chargeMoves = guardedDef->Has(DefFlag::CanMove);
	}
	f.guardScan = def.guardScan;
	if (def.Has(DefFlag::Engineer)) f.holdWithin = 2 * def.buildReach;   // PARITY:faf-re CUnitGuardTask
	RingView ring;
	if (a.port.Ring(unit, ring) && ring.guarded == guarded) {
		f.hasRing = true;
		f.ringDx = ring.dx;
		f.ringDz = ring.dz;
		f.ringSettled = ring.settled;
	}
	return f;
}

float SideOf(const DefFacts& def) { return 2 * std::max(def.halfX, def.halfZ); }

// PARITY:faf-re CUnitGuardTask.cpp:793-824, Unit.cpp:15538-15668: an engineer's spot: the guarded unit's own place where it can stand there
// clear of that unit's body, else on the nearest ring round it that has one, the one nearest the engineer. False: none
bool ReserveSpot(Actor& a, GuardWork& work, const UnitView& g, const UnitView& me, const DefFacts& def) {
	constexpr int32_t RINGS = 8;   // DESIGN: past the largest building
	const DefFacts* charge = a.state.Def(g.defId);
	const float clearX = charge != nullptr && !g.airborne ? charge->halfX + def.halfX : 0;
	const float clearZ = charge != nullptr && !g.airborne ? charge->halfZ + def.halfZ : 0;
	for (int32_t ring = 0; ring <= RINGS; ++ring) {
		SpotRing(g.x, g.z, me.x, me.z, SideOf(def), ring, a.scratch.spots);
		for (const GuardSpot& s: a.scratch.spots) {
			if (std::fabs(s.x - g.x) < clearX && std::fabs(s.z - g.z) < clearZ) continue;
			if (!a.port.CanStand(me.defId, s.x, a.port.GroundHeight(s.x, s.z), s.z)) continue;
			work.anchored = true;
			work.ax = s.x;
			work.az = s.z;
			return true;
		}
	}
	return false;
}

// PARITY:faf-re CUnitGuardTask.cpp:1019-1048: an engineer stays where it is within twice its build distance of its charge, or while the
// charge drives, as long as its spot is; farther, it takes a new spot and walks to it. False: no spot to be had
bool FollowSpot(Actor& a, UnitId unit, UnitId guarded, DenseIndex::Slot slot, const DefFacts& def, const UnitView& g, const UnitView& me) {
	GuardWork& work = a.state.guardWork[slot];
	OrderView front;
	const bool hasFront = Front(a, unit, front);
	const bool moving = g.vx * g.vx + g.vz * g.vz > a.params.guard.movingSpeed * a.params.guard.movingSpeed;
	const float hold = 2 * def.buildReach;
	const float spotOff = DetMath::Dist2(work.ax - g.x, work.az - g.z);
	const auto onWay = [&] {
		return hasFront && front.kind == CommandKind::Move && front.numParams >= POINT
			&& SameCell(front.params[0], front.params[2], work.ax, work.az, a.params.guard.cell);
	};
	// DESIGN: a spot does not count while the engineer is itself that far from it and not on its way there
	if (moving && work.anchored) {
		if (spotOff <= hold && (onWay() || DetMath::Dist2(work.ax - me.x, work.az - me.z) <= hold)) return true;
	} else if (Gap(g, me) <= hold || (work.anchored && spotOff <= hold && onWay())) {
		return true;
	}
	work.anchored = false;
	if (!ReserveSpot(a, work, g, me, def)) return false;
	if (onWay()) return true;
	if (hasFront && IsOwnEntry(a.state.own[slot], front)) {
		RemoveOne(a, unit, front.tag);
		a.state.own[slot] = OwnStep{};
	}
	const float point[3] = {work.ax, a.port.GroundHeight(work.ax, work.az), work.az};
	InsertOwn(a, unit, CommandKind::Move, point, OwnKind::Follow, guarded);
	return true;
}

// R5: follow the guarded unit: to its slot in that unit's guard formation, an engineer to a spot of its own
void Follow(Actor& a, UnitId unit, UnitId guarded, const DefFacts& def) {
	const DenseIndex::Slot slot = SlotOf(a, unit);
	OrderView front;
	const bool hasFront = Front(a, unit, front);
	UnitView g, me;
	if (!a.port.Unit(guarded, g) || !a.port.Unit(unit, me))
		return;
	FollowFacts f = PlaceFacts(a, unit, guarded, def, g, me);
	f.vx = g.vx;
	f.vz = g.vz;
	f.repairs = def.Has(DefFlag::Repairs);
	if (!def.Air()) {
		const auto* target = a.state.Def(g.defId);
		const float escort = std::max({me.radius, def.halfX, def.halfZ});
		const float other = target ? std::max({g.radius, target->halfX, target->halfZ}) : g.radius;
		f.separation = escort + std::max(0.0f, other);
		if (def.coverRadius > 0) {
			f.coverRadius = def.coverRadius;
			f.coverDeltaY = me.y + def.coverHeight - g.y;
		} else if (target != nullptr && !target->Has(DefFlag::CanMove)) {
			f.separation = escort + std::max(g.radius, DetMath::Dist2(target->halfX, target->halfZ));   // clear of a building's corners
		}
	}
	if (hasFront && front.kind == CommandKind::Move && front.numParams >= POINT) {
		f.frontIsMove = true;
		f.frontX = front.params[0];
		f.frontZ = front.params[2];
	}
	bool ferryMarker = false;           // UI-GAP-024 v3 R6: a ferry route's marker is guarded by standing round it, no ring
	for (const int32_t t: a.state.ferryUnits.Ids()) {
		const DenseIndex::Slot ts = a.state.SlotOf(t);
		if (ts != DenseIndex::NONE && a.state.ferry[ts].active && a.state.ferry[ts].marker == guarded) { ferryMarker = true; break; }
	}
	if (ferryMarker) {
		f.spread = unit & 7;
		if (const FerrySpot* spot = FerrySpotOf(a.state, unit, guarded)) {   // MO11: the beacon was dragged after this rider set out
			f.gx = spot->x;
			f.gy = spot->y;
			f.gz = spot->z;
		}
		f.still = me.vx * me.vx + me.vz * me.vz < a.params.guard.stillSpeed * a.params.guard.stillSpeed;
		f.hasRing = f.ringSettled = false;
	}
	if (!ferryMarker && KeepsSpot(def) && FollowSpot(a, unit, guarded, slot, def, g, me))
		return;
	if (f.hasRing && hasFront && !IsOwnEntry(a.state.own[slot], front))
		f.frontIsMove = false;   // the engine's own guard step: not the way to its slot
	const FollowPlan plan = ferryMarker ? PlanFerryGuard(f, a.params.guard) : PlanFollow(f, a.params.guard);
	if (f.hasRing)
		a.port.SetRingSettled(unit, plan.ringSettled);
	if (!plan.move)
		return;
	const bool ownFront = plan.removeOwnFront && hasFront && IsOwnEntry(a.state.own[slot], front);
	const bool reaim = ownFront && front.kind == CommandKind::Move && a.state.own[slot].kind == OwnKind::Follow;
	if (reaim) a.port.ReaimBegins(unit);
	if (ownFront) {
		RemoveOne(a, unit, front.tag);
		a.state.own[slot] = OwnStep{};
	}
	const float point[3] = {plan.x, plan.y, plan.z};
	InsertOwn(a, unit, CommandKind::Move, point, OwnKind::Follow, guarded);
	if (reaim) a.port.ReaimEnds();
}

// ---- the guard's chain (GG.Ord.GuardTask) ---------------------------------------------------------------------------

// the order that is the work of `unit` as a lead; false: none
bool LeadWork(Actor& a, UnitId unit, OrderView& out) {
	a.port.Queue(unit, GUARD_READ, a.scratch.queue);
	if (a.scratch.queue.empty())
		return false;
	const DenseIndex::Slot slot = SlotOf(a, unit);
	static const ReachWalk noWalk;
	static const std::vector<GivenWork> noGiven;
	const bool known = slot != DenseIndex::NONE;
	const int32_t at = LeadWorkIndex(a.scratch.queue, known ? a.state.walk[slot] : noWalk,
	                                 known ? a.state.given[slot] : noGiven, OwnOf(a, unit));
	if (at < 0)
		return false;
	out = a.scratch.queue[at];
	return true;
}

WorkFacts FactsOfWork(Actor& a, UnitId lead, const OrderView& work) {
	WorkFacts f;
	UnitView v;
	if (work.kind == CommandKind::Repair && work.numParams == 1) {
		f.targetValid = a.port.Unit(static_cast<UnitId>(work.params[0]), v);
		if (f.targetValid)
			f.targetBuild = v.build;
		return f;
	}
	f.building = a.port.Building(lead);
	if (f.building != NO_UNIT && a.port.Unit(f.building, v))
		f.buildingBuild = v.build;
	return f;
}

// ---- reach ----------------------------------------------------------------------------------------------------------

struct Target {
	int32_t id = NO_UNIT;            // a unit id, or a feature id
	float x = 0, z = 0;
	float radius = 0;
	bool feature = false;
};

// WorkTarget: the target of a one-target repair, reclaim or capture order; false: gone
bool WorkTarget(Actor& a, CommandKind kind, float param, Target& out) {
	const int32_t p = static_cast<int32_t>(param);
	out.feature = kind == CommandKind::Reclaim && p >= a.params.maxUnits;
	out.id = out.feature ? p - a.params.maxUnits : p;
	if (out.feature) {
		if (!a.port.Feature(out.id, out.x, out.z, out.radius))
			return false;
		if (out.radius < 0)
			out.radius = a.params.reach.featureRadius;
		return true;
	}
	UnitView v;
	if (!a.port.Unit(out.id, v))
		return false;
	out.x = v.x;
	out.z = v.z;
	out.radius = v.radius >= 0 ? v.radius : a.params.reach.unitRadius;
	return true;
}

bool SpotFree(Actor& a, int32_t defId, UnitId unit, const Target& t, float sx, float sz) {
	if (!a.port.CanStand(defId, sx, a.port.GroundHeight(sx, sz), sz))
		return false;
	a.port.InCylinder(sx, sz, a.params.reach.clear, a.scratch.near2);
	// the Lua compares unit ids with the target's id, a wreck's included
	return std::all_of(a.scratch.near2.begin(), a.scratch.near2.end(),
	                   [&](UnitId v) { return v == unit || v == t.id; });
}

// the nearest free, untried spot round the target
bool FindSpot(Actor& a, const ReachStall& stall, int32_t defId, UnitId unit, const UnitView& me, const Target& t,
              float reach, float& bx, float& bz) {
	const ReachParams& p = a.params.reach;
	const float r = SpotRadius(t.radius, reach, p);
	bool found = false;
	float best = 0;
	for (int32_t i = 0; i < p.spots; ++i) {
		float sx = 0, sz = 0;
		SpotPoint(i, t.x, t.z, r, p, sx, sz);
		bool free = SpotFree(a, defId, unit, t, sx, sz);
		if (SpotTried(stall, sx, sz, p))
			free = false;
		const float dd = (sx - me.x) * (sx - me.x) + (sz - me.z) * (sz - me.z);
		if (free && (!found || dd < best)) {
			found = true;
			best = dd;
			bx = sx;
			bz = sz;
		}
	}
	return found;
}

// the way round to the spot, put in front of the work, and the tags of its steps
void StartWalk(Actor& a, UnitId unit, DenseIndex::Slot slot, const Walk& walk) {
	for (int32_t i = walk.count - 1; i >= 0; --i) {
		StepOrderSpec spec;
		spec.kind = CommandKind::Move;
		spec.numParams = POINT;
		spec.params[0] = walk.points[i][0];
		spec.params[1] = a.port.GroundHeight(walk.points[i][0], walk.points[i][1]);
		spec.params[2] = walk.points[i][1];
		uint32_t tag = 0;
		a.port.Insert(unit, spec, tag);
	}
	a.port.Queue(unit, walk.count, a.scratch.queue);
	ReachWalk w;
	w.active = true;
	for (const OrderView& c: a.scratch.queue) {
		if (c.kind == CommandKind::Move && w.count < static_cast<int32_t>(WALK_ORDERS))
			w.tags[w.count++] = c.tag;
	}
	a.state.walk[slot] = w;
}

void Strip(Actor& a, const TurnUnit& unit, int32_t below) {
	a.scratch.strips.clear();
	StripEntries(unit, below, a.scratch.strips);
	const DenseIndex::Slot slot = SlotOf(a, unit.unit);
	for (const TurnStrip& s: a.scratch.strips) {
		RemoveOne(a, unit.unit, s.tag);
		if (slot != DenseIndex::NONE)
			a.state.stripped[slot] = a.now;
	}
}

void ReachWork(Actor& a, const TurnUnit& unit, ReachAction action) {
	const DenseIndex::Slot slot = SlotOf(a, unit.unit);
	if (action == ReachAction::CheckWalk)
		CheckWalk(a, unit.unit);
	else if (action == ReachAction::CheckReach)
		CheckReach(a, unit.unit, unit.queue[0].kind, unit.queue[0].params[0]);
	else if (action == ReachAction::ForgetStall && slot != DenseIndex::NONE)
		a.state.stall[slot] = ReachStall{};
}

// PARITY:faf-re CUnitPatrolTask (ORD-003 v3 R9): the order an unarmed builder is on is an attack-move: its leg runs from
// where the unit stood when the leg began to the order's point. false: it is on another order
bool FightRoute(Actor& a, UnitId unit) {
	const DefFacts* def = a.state.DefOf(unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (def == nullptr || slot == DenseIndex::NONE || !WorksOnFight(*def))
		return false;
	std::vector<OrderView>& queue = a.scratch.queue;
	const auto at = std::find_if(queue.begin(), queue.end(), [](const OrderView& o) { return !o.internal; });
	if (at == queue.end() || at->kind != CommandKind::Fight || at->numParams < POINT)
		return false;
	const OrderView goal = *at;
	PatrolPicks& picks = a.state.picks[slot];
	if (!picks.set || picks.fightTag != goal.tag) {
		UnitView me;
		if (!a.port.Unit(unit, me))
			return false;
		picks = {true, goal.params[0], goal.params[2], goal.tag, me.x, me.z, {}};
		a.state.pending[slot] = {};
	}
	OrderView from = goal;
	from.params[0] = picks.fromX;
	from.params[2] = picks.fromZ;
	queue.assign({goal, from});   // as a patrol's: the point ahead first, the one behind last
	return true;
}

// ORD-004 v5 R6: the corners of the patrol, from the queue's patrol entries
void PatrolRoute(Actor& a, UnitId unit) {
	a.port.Queue(unit, ROUTE_ENTRIES, a.scratch.queue);
	if (FightRoute(a, unit))
		return;
	std::erase_if(a.scratch.queue, [](const OrderView& o) { return o.kind != CommandKind::Patrol || o.numParams < 3; });
}

// within `reach` of the patrol, taken as a closed line; a route of one point rules nothing out
bool NearRoute(const std::vector<OrderView>& route, float x, float z, float reach) {
	if (route.size() < 2)
		return true;
	for (size_t i = 0; i < route.size(); ++i) {
		const OrderView& p = route[i];
		const OrderView& q = route[(i + 1) % route.size()];
		const float dx = q.params[0] - p.params[0], dz = q.params[2] - p.params[2];
		const float len = dx * dx + dz * dz;
		const float t = len > 0 ? std::clamp(((x - p.params[0]) * dx + (z - p.params[2]) * dz) / len, 0.0f, 1.0f) : 0.0f;
		if (DetMath::Dist2(x - p.params[0] - t * dx, z - p.params[2] - t * dz) <= reach)
			return true;
	}
	return false;
}

// ORD-004 v14 R6 (DS-000085): the box of the leg the builder walks (from the point it came from to the next one), grown by
// `reach` on every side: centred on the leg's middle, `reach` to each side and half the leg plus `reach` along it
struct LegBox {
	bool on = false;
	float px = 0, pz = 0, ux = 0, uz = 0, len = 0, reach = 0;   // (ux, uz): unit direction
	float cx = 0, cz = 0, radius = 0;                           // a circle round the box, for the map queries
};
LegBox LegOf(const std::vector<OrderView>& route, float reach) {
	LegBox b;
	if (route.size() < 2)
		return b;
	const OrderView& p = route.back();    // the point behind: the queue's front patrol entry is the one ahead
	const OrderView& q = route.front();
	const float dx = q.params[0] - p.params[0], dz = q.params[2] - p.params[2];
	b.len = DetMath::Dist2(dx, dz);
	b.ux = b.len > 0 ? dx / b.len : 0.0f;
	b.uz = b.len > 0 ? dz / b.len : 0.0f;
	b.on = true;
	b.px = p.params[0];
	b.pz = p.params[2];
	b.reach = reach;
	b.cx = p.params[0] + dx * 0.5f;
	b.cz = p.params[2] + dz * 0.5f;
	b.radius = DetMath::Dist2(b.len * 0.5f + reach, reach);
	return b;
}
bool InLeg(const LegBox& b, float x, float z) {
	const float rx = x - b.px, rz = z - b.pz;
	const float along = rx * b.ux + rz * b.uz, across = rx * -b.uz + rz * b.ux;
	return along >= -b.reach && along <= b.len + b.reach && across >= -b.reach && across <= b.reach;
}

// The engine's own patrol step has often put an attack on the nearest enemy in front by now. A unit has one attack at a time: on the
// same enemy it is this job's, on another it gives way (DS-000051). Two in the queue began the leash anew at the second (IN2)
void StartJob(Actor& a, UnitId unit, CommandKind kind, int32_t param, OwnKind own) {
	OrderView front;
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (kind == CommandKind::Attack && slot != DenseIndex::NONE && Front(a, unit, front) && front.internal
	    && front.kind == CommandKind::Attack && front.numParams == 1) {
		if (front.params[0] == static_cast<float>(param)) {
			a.state.own[slot] = {front.tag, own, param};
			return;
		}
		RemoveOne(a, unit, front.tag);
	}
	InsertOnUnit(a, unit, kind, param, own, param);
}

// PARITY:faf-re CUnitPatrolTask, CUnitReclaimTask (DS-000245): the job a check chose starts one check interval later. A unit
// that will reclaim stands still until then; any other goes on along its route.
void ChooseJob(Actor& a, UnitId unit, CommandKind kind, int32_t param, OwnKind own) {
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (a.params.patrolDelay <= 0 || slot == DenseIndex::NONE) {
		StartJob(a, unit, kind, param, own);
		return;
	}
	a.state.pending[slot] = {true, kind, own, param};
	a.state.nextCheck[slot] = a.now + a.params.patrolDelay;
	if (kind == CommandKind::Reclaim)
		a.port.Hold(unit);
}

// the chosen job starts now; false: there is none, or its target is gone
bool StartChosenJob(Actor& a, UnitId unit) {
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (slot == DenseIndex::NONE || !a.state.pending[slot].active)
		return false;
	const PatrolPending job = a.state.pending[slot];
	a.state.pending[slot] = {};
	UnitView v;
	float x = 0, z = 0, radius = 0;
	const bool there = job.param >= a.params.maxUnits ? a.port.Feature(job.param - a.params.maxUnits, x, z, radius)
	                                                  : a.port.Unit(job.param, v) && !v.dead;
	if (there)
		StartJob(a, unit, job.kind, job.param, job.own);
	return there;
}

// 11-106: the patrol helper minimizes weighted squared distance.
constexpr float REPAIR_WEIGHT = 2.0f;
constexpr float OBJECT_WEIGHT = 1.0f;
constexpr float ENEMY_WEIGHT = 0.5f;

// ORD-004 R3 to R6: choose one eligible job in the scan radius.
void PatrolBuild(Actor& a, UnitId unit, const UnitView& me, const DefFacts& def) {
	const bool repairs = def.Has(DefFlag::Repairs), reclaims = def.Has(DefFlag::Reclaims);
	if ((!repairs && !reclaims) || !def.Has(DefFlag::PatrolHelper))   // OR9a, PARITY:faf-re CUnitPatrolTask.cpp:549
		return;
	const PatrolWork may = PatrolWorkFor(a.port.MassShare(unit), a.port.EnergyShare(unit), a.port.EnergyEmpty(unit),
	                                     a.params.massGate, a.params.energyGate);
	PatrolRoute(a, unit);
	const std::vector<OrderView>& route = a.scratch.queue;
	const PatrolArea area = a.port.WorkArea(unit);
	const float scan = def.guardScan > 0 ? def.guardScan : def.vision;
	const float reach = scan * a.params.patrolReachScale;
	// a target this builder stalled on and dropped (CheckReach) is not taken again while the stall remembers it
	const DenseIndex::Slot slot = SlotOf(a, unit);
	const ReachStall* dropped = (slot != DenseIndex::NONE && a.state.stall[slot].active && a.state.stall[slot].tries >= a.params.reach.tries)? &a.state.stall[slot]: nullptr;
	// DS-000120: the objects chosen on this leg; a new leg (another next patrol point) starts the set again
	PatrolPicks* picks = slot != DenseIndex::NONE ? &a.state.picks[slot] : nullptr;
	if (picks != nullptr && !route.empty() &&
	    (!picks->set || picks->legX != route.front().params[0] || picks->legZ != route.front().params[2] ||
	     (picks->fightTag != 0 && route.front().kind == CommandKind::Patrol))) {
		picks->set = true;
		picks->fightTag = 0;
		picks->legX = route.front().params[0];
		picks->legZ = route.front().params[2];
		picks->features.clear();
	}
	Nearest best;
	CommandKind kind = CommandKind::Repair;
	int32_t param = 0;
	// PARITY: the work is looked for in the box of the current leg, also by a builder that a wreck has led off the route
	// (DS-000246: before, it swept from wreck to wreck); a patrol of one point looks round the builder
	const LegBox leg = LegOf(route, reach);
	const float qx = leg.on ? leg.cx : me.x, qz = leg.on ? leg.cz : me.z, qr = leg.on ? leg.radius : scan;
	const auto offer = [&](CommandKind k, int32_t p, float x, float z, float weight) {
		if (!area.Contains(x, z) || (leg.on && !InLeg(leg, x, z)))
			return;
		if (dropped != nullptr && dropped->kind == k && dropped->target == static_cast<float>(p))
			return;
		if (picks != nullptr && p >= a.params.maxUnits &&
		    std::find(picks->features.begin(), picks->features.end(), p) != picks->features.end())
			return;
		const float dx = me.x - x, dz = me.z - z;
		const float d = (dx * dx + dz * dz) * weight;
		if (best.id != NO_UNIT && d >= best.distance)
			return;
		best.id = p;
		best.distance = d;
		kind = k;
		param = p;
	};
	a.scratch.near.clear();
	if ((repairs && may.repair) || (reclaims && may.enemies))
		a.port.InCylinder(qx, qz, qr, a.scratch.near);
	for (const UnitId v: a.scratch.near) {
		UnitView o;
		if (v == unit || !a.port.Unit(v, o) || o.dead || o.airborne || o.neutral || !StandsStill(o.vx, o.vz))
			continue;
		if (o.ally != me.ally) {
			if (reclaims && may.enemies && o.reclaimable && a.port.Seen(me.ally, v))
				offer(CommandKind::Reclaim, v, o.x, o.z, ENEMY_WEIGHT);
		// PARITY: CUnitPatrolTask.cpp, the allied lane: a unit still being built is helped too, the repair order builds on it
		} else if (repairs && may.repair &&
		           NeedsRepair(o.health, o.maxHealth, a.params.repairThreshold) && !a.port.BeingReclaimed(v)) {
			offer(CommandKind::Repair, v, o.x, o.z, REPAIR_WEIGHT);
		}
	}
	if (reclaims && (may.wrecks || may.objects)) {
		a.port.Reclaimable(qx, qz, qr, a.scratch.features);
		for (const int32_t f: a.scratch.features) {
			float x = 0, z = 0, radius = 0;
			float mass = 0, energy = 0;
			a.port.FeatureYield(f, mass, energy);
			if (WorthReclaiming(may, mass, energy) && a.port.Feature(f, x, z, radius))
				offer(CommandKind::Reclaim, a.params.maxUnits + f, x, z, OBJECT_WEIGHT);
		}
	}
	if (best.id != NO_UNIT && picks != nullptr && param >= a.params.maxUnits)
		picks->features.push_back(param);
	if (best.id != NO_UNIT)
		ChooseJob(a, unit, kind, param, kind == CommandKind::Repair ? OwnKind::Repair : OwnKind::Reclaim);
}

} // namespace

ActParams MakeActParams(const OrdersConfig& config, int32_t maxUnits, const Trig& trig) {
	ActParams p;
	p.guard = MakeGuardParams(config);
	p.reach = MakeReachParams(config);
	p.reach.trig = trig;
	p.repairThreshold = config.patrol.repair_threshold;
	p.massGate = config.patrol.mass_gate;
	p.energyGate = config.patrol.energy_gate;
	p.pursuitLimit = config.patrol.pursuit_limit_mu * config.elmos_per_mu;
	p.patrolReachScale = config.patrol.reach_scale;
	p.patrolDelay = Rate::Every(config.patrol.patrol_check_s);
	p.maxUnits = maxUnits;
	return p;
}

// its own step leads the queue, or only the walk round to that step's target stands before it
bool AtOwnStep(Actor& a, UnitId unit) {
	const OwnStep own = OwnOf(a, unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (slot == DenseIndex::NONE)
		return false;
	a.port.Queue(unit, static_cast<int32_t>(WALK_ORDERS) + 1, a.scratch.queue2);
	for (const OrderView& c: a.scratch.queue2) {
		if (IsOwnEntry(own, c))
			return true;
		if (!a.state.walk[slot].Has(c.tag))
			return false;
	}
	return false;
}

void CheckPatrol(Actor& a, UnitId unit) {
	if (AtOwnStep(a, unit))   // PARITY: the original's patrol does not look for work until its present work has ended
		return;
	const DefFacts* def = a.state.DefOf(unit);
	if (def != nullptr && WorksOnFight(*def))
		PatrolRoute(a, unit);   // a new attack-move drops the last one's chosen job
	if (StartChosenJob(a, unit))
		return;
	UnitView me;
	if (def == nullptr || !a.port.Unit(unit, me))
		return;
	// OR7, PARITY:faf-re CUnitPatrolTask.cpp:486-487, CAcquireTargetTask.cpp:506-512, 576: on hold fire no enemy is found; an attack
	// begun before stays
	if (def->Armed() && !me.holdsFire) {
		// ORD-004-Q: never restart a diversion outside the route limit.
		if (a.params.pursuitLimit > 0) {
			PatrolRoute(a, unit);
			if (!NearRoute(a.scratch.queue, me.x, me.z, a.params.pursuitLimit)) return;
		}
		const UnitId e = NearestPatrolEnemy(a, unit, me, def->guardScan > 0 ? def->guardScan : def->reach, *def);
		if (e != NO_UNIT) {
			ChooseJob(a, unit, CommandKind::Attack, e, OwnKind::Attack);
			return;
		}
	}
	PatrolBuild(a, unit, me, *def);
}

Task GuardTask(Actor& a, UnitId unit) {
	Task none;
	UnitView me;
	if (!a.port.Unit(unit, me) || me.dead) return none;
	OrderView c;
	if (!LeadWork(a, unit, c) || c.kind != CommandKind::Guard)
		return none;
	std::vector<UnitId>& seen = a.scratch.chain;
	seen.assign(1, unit);
	for (;;) {
		const UnitId g = c.numParams > 0 ? static_cast<UnitId>(c.params[0]) : NO_UNIT;
		UnitView v;
		if (g == NO_UNIT || !a.port.Unit(g, v) || v.dead || v.ally != me.ally || std::find(seen.begin(), seen.end(), g) != seen.end())
			return none;
		const DefFacts* def = a.state.Def(v.defId);
		if (def != nullptr && def->Has(DefFlag::FactoryOrPlant))
			return {WorkKind::Factory, g, false, g};
		// PARITY:faf-re CUnitGuardTask.cpp:1404-1433: what the guarded builder helps with, a missile or an upgrade, its guard helps too
		if (seen.size() > 1 && a.port.WorksOnItself(g)) {
			const DefFacts* lead = a.state.DefOf(none.lead);
			if (lead != nullptr && HelpsCharge(*lead)) return {WorkKind::Factory, g, false, g};
		}
		if (def == nullptr || !def->Has(DefFlag::Assists))
			return none;
		seen.push_back(g);
		none.lead = g;
		if (!LeadWork(a, g, c))
			return none;
		const OrderView work = c;
		Task task = WorkOf(work, FactsOfWork(a, g, work), a.params.maxUnits);
		if (task.kind != WorkKind::Guard) {
			if (task.kind == WorkKind::None)
				return none;
			task.lead = g;
			return task;
		}
	}
}

// OR2b, PARITY:faf-re CUnitGuardTask.cpp:1263-1291: only a structure, and one the guard can build itself
static bool Mirrors(Actor& a, UnitId unit, UnitId lead, const OrderView& work) {
	return WantsMirrorBuild(work, a.port.Building(lead) != NO_UNIT, *a.state.DefOf(unit)) && a.port.BuildsStructure(unit, work.id);
}

// OR2b, PARITY:faf-re CUnitGuardTask.cpp:1815-1855: the lead has a structure to start or reclaims something: the guard does
// that with it before it mends it
static bool LeadHasWork(Actor& a, UnitId unit, UnitId lead, const DefFacts& def) {
	OrderView work;
	if (!LeadWork(a, lead, work))
		return false;
	return Mirrors(a, unit, lead, work)
		|| (def.Has(DefFlag::Reclaims) && WorkOf(work, FactsOfWork(a, lead, work), a.params.maxUnits).kind == WorkKind::Reclaim);
}

// The guard's own step becomes the one step in front of the guard. BuilderCAI::ExecuteGuard puts a repair of a damaged unit within
// reach there each time the guard is in front, so also when an old step is taken out; behind the new step it reads as the guard's
// own work, and the step was taken back at the next look (OR2b, L21370). It comes back by itself when the guard is in front again.
static void OnlyOwnStep(Actor& a, UnitId unit, DenseIndex::Slot slot) {
	std::vector<OrderView>& queue = a.scratch.guard;
	a.port.Queue(unit, GUARD_READ, queue);
	if (queue.empty() || !IsOwnEntry(a.state.own[slot], queue[0]))
		return;
	size_t behind = 1;
	while (behind < queue.size() && queue[behind].internal && queue[behind].kind == CommandKind::Repair) ++behind;
	if (behind == queue.size() || queue[behind].kind != CommandKind::Guard)
		return;
	for (size_t i = 1; i < behind; ++i)
		RemoveOne(a, unit, queue[i].tag);
}

// PARITY:faf-re CUnitGuardTask.cpp:1829-1835: the guarded builder is about to build (a build order, no site yet): the
// guard places the same building itself. Its own build step stays in front while the lead's order is unchanged; once the
// site stands (or the lead's work changed) the step is taken back and the usual assist of the site follows.
static bool MirrorBuild(Actor& a, UnitId unit, const Task& task, std::vector<OrderView>& queue, OwnStep& own) {
	const bool haveOwn = !queue.empty() && IsOwnEntry(own, queue[0]) && queue[0].kind == CommandKind::Build;
	OrderView lead;
	const bool wants = task.kind == WorkKind::None && task.lead != NO_UNIT && LeadWork(a, task.lead, lead)
		&& Mirrors(a, unit, task.lead, lead);
	if (haveOwn && wants && SameBuild(queue[0], lead))
		return true;
	if (haveOwn) {
		RemoveOne(a, unit, queue[0].tag);
		own = OwnStep{};
		queue.erase(queue.begin());
	}
	if (!wants)
		return false;
	StepOrderSpec spec;
	spec.kind = CommandKind::Build;
	spec.id = lead.id;
	spec.numParams = static_cast<uint8_t>(std::min<int32_t>(lead.numParams, 4));
	std::copy_n(lead.params.begin(), spec.numParams, spec.params);
	uint32_t tag = 0;
	if (!a.port.Insert(unit, spec, tag))
		return false;
	own = {tag, OwnKind::Assist, task.lead};
	OnlyOwnStep(a, unit, SlotOf(a, unit));
	return true;
}

bool CheckAssist(Actor& a, UnitId unit, UnitId guarded) {
	const DefFacts* def = a.state.DefOf(unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (def == nullptr || slot == DenseIndex::NONE || !def->Has(DefFlag::Assists))
		return false;
	if (!def->Has(DefFlag::FactoryOrPlant) && !HelpsCharge(*def))
		return false;   // it has a build rate for what it makes itself (a carrier, a missile ship): its guard only follows
	std::vector<OrderView>& queue = a.scratch.guard;
	a.port.Queue(unit, GUARD_READ, queue);
	OwnStep& own = a.state.own[slot];
	if (!queue.empty() && IsOwnEntry(own, queue[0]) && (own.kind == OwnKind::Attack || own.kind == OwnKind::Repair))
		return false;   // R2, R4 first
	const Task task = GuardTask(a, unit);
	const AssistWant want = WantedAssist(task, unit, guarded, *def, a.params.maxUnits);
	if (want.leaveAlone)
		return false;
	if (MirrorBuild(a, unit, task, queue, own))
		return true;
	const AssistFound found = FindAssistStep(queue, a.state.walk[slot], a.state.given[slot], own);
	if (found.step >= 0) {
		const OrderView& have = queue[found.step];
		if (want.wanted && have.kind == want.kind && have.numParams >= 1
		    && have.params[0] == static_cast<float>(want.param)) {
			if (!IsOwnEntry(own, have))
				own = {have.tag, OwnKind::Assist, task.target};   // the engine's own push
			return true;
		}
		const bool mine = IsOwnEntry(own, have);
		RemoveOne(a, unit, have.tag);
		if (mine)
			own = OwnStep{};
	}
	ReachWalk& walk = a.state.walk[slot];
	if (walk.active) {   // a walk for the old work
		a.scratch.tags.assign(walk.tags.begin(), walk.tags.begin() + walk.count);
		std::sort(a.scratch.tags.begin(), a.scratch.tags.end());
		if (!a.scratch.tags.empty())
			a.port.Remove(unit, a.scratch.tags);
		walk = ReachWalk{};
	}
	if (!want.wanted)
		return false;
	if (own.kind == OwnKind::Follow) {
		for (const OrderView& c: queue) {
			if (c.tag == own.tag)
				RemoveOne(a, unit, c.tag);
		}
		own = OwnStep{};
	}
	InsertOnUnit(a, unit, want.kind, want.param, OwnKind::Assist, task.target);
	OnlyOwnStep(a, unit, slot);
	return a.state.own[slot].kind == OwnKind::Assist;
}

// DS-000168 PARITY:faf-re CUnitGuardTask: an engineer's guard with nothing to do ends when another order waits behind it
static bool HasFollower(Actor& a, UnitId unit, uint32_t orderTag) {
	std::vector<OrderView>& queue = a.scratch.guard;
	a.port.Queue(unit, GUARD_READ, queue);
	size_t i = 0;
	while (i < queue.size() && queue[i].tag != orderTag) ++i;
	return i + 1 < queue.size() && !queue[i + 1].internal;
}

// BuilderCAI::ExecuteGuard can have put its own repair of `target` in front of the guard first: that one is adopted (L20866:
// the guarded builder; L20908: the site in a guarded factory).
static bool AdoptRepair(Actor& a, UnitId unit, DenseIndex::Slot slot, UnitId target) {
	OrderView front;
	if (!Front(a, unit, front) || IsOwnEntry(a.state.own[slot], front) || !front.internal
	    || front.kind != CommandKind::Repair || front.numParams != 1 || front.params[0] != static_cast<float>(target))
		return false;
	a.state.own[slot] = {front.tag, OwnKind::Repair, target};
	return true;
}

// The guard's repair of `target` becomes the one step in front of the guard. The engine's own of another target goes, and
// comes back by itself when the guard is in front again.
static void TakeRepair(Actor& a, UnitId unit, DenseIndex::Slot slot, UnitId target) {
	if (AdoptRepair(a, unit, slot, target))
		return;
	OrderView front;
	if (Front(a, unit, front) && IsOwnEntry(a.state.own[slot], front))
		RemoveOne(a, unit, front.tag);
	InsertOnUnit(a, unit, CommandKind::Repair, target, OwnKind::Repair, target);
	OnlyOwnStep(a, unit, slot);
}

// PARITY:faf-re CUnitGuardTask.cpp:1140-1146: an engineer that came to help a structure go up or upgrade is free once it
// stands with no order left; one that guards a finished structure stays
static bool SiteDone(Actor& a, DenseIndex::Slot slot, UnitId guarded) {
	if (!a.state.guardWork[slot].ends || a.port.SiteOrUpgrade(guarded))
		return false;
	a.port.Queue(guarded, 1, a.scratch.guard);
	return a.scratch.guard.empty();
}

void CheckGuard(Actor& a, UnitId unit, UnitId guarded, uint32_t orderTag) {
	const DefFacts* def = a.state.DefOf(unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (def == nullptr || slot == DenseIndex::NONE)
		return;
	OrderView front;
	bool hasFront = Front(a, unit, front);
	bool frontOwn = hasFront && IsOwnEntry(a.state.own[slot], front);
	UnitView g, me;
	if (!a.port.Unit(unit, me)) return;
	if (!a.port.Unit(guarded, g) || g.dead || g.ally != me.ally) {   // R6: the order ends, with the step put ahead of it
		if (frontOwn)
			RemoveOne(a, unit, front.tag);
		RemoveOne(a, unit, orderTag);
		return;
	}
	GuardWork& work = a.state.guardWork[slot];
	if (!work.seen || work.tag != orderTag)
		work = {true, orderTag, def->Has(DefFlag::Engineer) && a.port.SiteOrUpgrade(guarded)};
	OwnKind ownKind = a.state.own[slot].kind;
	// guard-leash: as in the original, a guard that chased too far from its charge drops the target and comes back
	if (frontOwn && ownKind == OwnKind::Attack && BeyondLeash(Gap3(g, me), def->guardReturn)) {
		RemoveOne(a, unit, front.tag);
		a.state.own[slot] = OwnStep{};
		frontOwn = false;
		ownKind = OwnKind::None;
	}
	// its attack goes on behind a step aside from a building site (BLD-001 R5): no second one ahead of that step
	if (!frontOwn && ownKind == OwnKind::Attack) {
		a.port.Queue(unit, GUARD_READ, a.scratch.guard);
		for (const OrderView& c: a.scratch.guard) {
			if (c.tag == orderTag) break;
			if (IsOwnEntry(a.state.own[slot], c)) return;
		}
	}
	// ORD-005 R3/R4: the guarded builder's live construction site takes priority over
	// mending that builder. Never interrupt a player repair or a guard's combat step.
	const bool mendingLead = frontOwn && ownKind == OwnKind::Repair && a.state.own[slot].target == guarded;
	if (frontOwn && !mendingLead && ownKind != OwnKind::Follow && ownKind != OwnKind::Assist)
		return;
	const DefFacts* leadDef = a.state.Def(g.defId);
	bool activeSite = false;
	if (def->Has(DefFlag::Assists) && leadDef != nullptr && leadDef->Has(DefFlag::Assists) && !leadDef->Has(DefFlag::FactoryOrPlant)) {
		const UnitId site = a.port.Building(guarded);
		UnitView target;
		activeSite = site != NO_UNIT && site != unit && site != guarded && a.port.Unit(site, target)
			&& !target.dead && target.ally == me.ally && target.beingBuilt;
		activeSite = activeSite || LeadHasWork(a, unit, guarded, *def);
	}
	// PARITY:BP3a faf-re CUnitGuardTask.cpp:1380-1382 no work on a charge under way, CUnitRepairTask.cpp:397-400 which ends a mending under way too
	const bool standing = StandsStill(g.vx, g.vz);
	if (!frontOwn && !standing && !g.beingBuilt && AdoptRepair(a, unit, slot, guarded)) {   // the engine's own, put there while it stood
		RemoveOne(a, unit, front.tag);
		a.state.own[slot] = OwnStep{};
	}
	if (mendingLead) {
		if (!activeSite && (standing || g.beingBuilt))
			return;
		RemoveOne(a, unit, front.tag);
		a.state.own[slot] = OwnStep{};
		a.state.guardRepair[slot] = NO_UNIT;
		frontOwn = false;
	}
	// R2, but not for a pointer-only escort (11-129): its pointer deals no damage, so the guard order itself is
	// the off-switch and it falls through to Follow, keeping station; the halt is on again once the guard ends
	// PARITY:faf-re CUnitGuardTask.cpp:551-555: an engineer guarding an engineer never reacts to enemies
	// OR7, PARITY:faf-re CUnitGuardTask.cpp:1651: the patrol's list, so on hold fire no enemy is found
	// PARITY:faf-re CUnitGuardTask.cpp:894-913: an engineer goes by its own spot, an aircraft by its charge, any other by its slot.
	// DESIGN: nor past its leash, which would drop the enemy again at the next check (a battleship's 15 is far inside half its scan radius)
	const auto inPlace = [&] {
		FollowFacts place = PlaceFacts(a, unit, guarded, *def, g, me);
		if (def->Air()) place.hasRing = false;
		if (KeepsSpot(*def) && (work.anchored || ReserveSpot(a, work, g, me, *def))) {
			place.hasRing = true;
			place.ringDx = work.ax - g.x;
			place.ringDz = work.az - g.z;
		}
		return GuardInPlace(place, a.params.guard);
	};
	if (!me.holdsFire && GuardReacts(*def, leadDef) && !BeyondLeash(Gap3(g, me), def->guardReturn) && inPlace()) {   // R2
		const UnitId e = EnemyNearGuard(a, unit, me, *def);
		if (e != NO_UNIT) {
			if (frontOwn)
				RemoveOne(a, unit, front.tag);
			work.anchored = false;   // CUnitGuardTask.cpp:1657-1660
			InsertOnUnit(a, unit, CommandKind::Attack, e, OwnKind::Attack, e);
			return;
		}
	}
	if (activeSite && CheckAssist(a, unit, guarded)) {
		work.anchored = false;
		SetShield(a, unit, slot, NO_UNIT);
		return;
	}
	// Playtest 12-31, bug 20. PARITY:faf-re CUnitGuardTask.cpp:1386-1388: an unfinished charge is work itself, a right click resumes it.
	// CheckAssist below took the engine's own repair of it for a step of old work and removed it at every check: nobody built
	if (g.beingBuilt && !def->Has(DefFlag::FactoryOrPlant) && HelpsCharge(*def)) {
		if (def->Has(DefFlag::CanMove)) TakeRepair(a, unit, slot, guarded);
		else AdoptRepair(a, unit, slot, guarded);   // what stands still builds only in its reach, which the engine looks at first
		work.anchored = false;
		a.state.guardRepair[slot] = NO_UNIT;   // it builds; it does not mend its charge
		SetShield(a, unit, slot, NO_UNIT);
		return;
	}
	if (def->Has(DefFlag::Repairs)) {   // R4
		// DS-000167 PARITY:faf-re CUnitGuardTask: a landed aircraft short of fuel is work too
		if ((g.health < g.maxHealth || (g.fuelShort && !g.airborne)) && !g.beingBuilt && standing) {
			TakeRepair(a, unit, slot, guarded);
			a.state.guardRepair[slot] = guarded;
			SetShield(a, unit, slot, NO_UNIT);
			return;
		}
		// PARITY:BP3a faf-re CUnitGuardTask.cpp:1377-1436: a guard of a unit serves that unit alone; the search for other work
		// around (:1438-1524) belongs to a guard order on a spot. What the charge is building is part of serving it
		// (:1407-1416): the engine's own repair of that site is adopted. A factory's product is taken up at this check, not at the
		// engine's next slow updates: the original's guard of a factory looks every tick (:560-564, :1861-1865; L21268)
		if (const UnitId site = a.port.Building(guarded); site != NO_UNIT) {
			UnitView product;
			const bool start = def->Has(DefFlag::Assists) && leadDef != nullptr && leadDef->Has(DefFlag::FactoryOrPlant)
				&& a.port.Unit(site, product) && !product.dead && product.ally == me.ally && product.beingBuilt;
			if (start)
				TakeRepair(a, unit, slot, site);
			if (start || AdoptRepair(a, unit, slot, site)) {
				work.anchored = false;
				a.state.guardRepair[slot] = NO_UNIT;   // it builds; it does not mend its charge
				SetShield(a, unit, slot, NO_UNIT);
				return;
			}
		}
		const bool shield = standing && WantsShield(g.health, g.maxHealth, g.beingBuilt, a.port.ShieldHasRoom(guarded));
		SetShield(a, unit, slot, shield ? guarded : NO_UNIT);
	}
	if (CheckAssist(a, unit, guarded)) {
		work.anchored = false;
		return;
	}
	if (def->Has(DefFlag::Engineer) && !g.beingBuilt && a.state.guardShield[slot] == NO_UNIT
	    && (HasFollower(a, unit, orderTag) || SiteDone(a, slot, guarded))) {
		if (Front(a, unit, front) && IsOwnEntry(a.state.own[slot], front)) {   // its follow step
			RemoveOne(a, unit, front.tag);
			a.state.own[slot] = OwnStep{};
		}
		RemoveOne(a, unit, orderTag);
		return;
	}
	Follow(a, unit, guarded, *def);
}

// PARITY:faf-re CUnitGuardTask.cpp:1438-1524: what a guard of a spot repairs or helps: of the allies standing within its scan radius of the
// spot, one unfinished or damaged, else what such a unit works on, or one that upgrades itself; the nearest to the guard
static UnitId WorkNearSpot(Actor& a, UnitId unit, const UnitView& me, const DefFacts& def, float x, float z, bool& helps) {
	const DenseIndex::Slot slot = SlotOf(a, unit);
	const ReachStall* dropped = a.state.stall[slot].active && a.state.stall[slot].tries >= a.params.reach.tries ? &a.state.stall[slot] : nullptr;
	const PatrolArea area = a.port.WorkArea(unit);
	const float scan = def.guardScan > 0 ? def.guardScan : def.vision;
	UnitId best = NO_UNIT;
	float bestGap = 0;
	a.port.InCylinder(x, z, scan, a.scratch.near);
	for (const UnitId v: a.scratch.near) {
		UnitView o, t;
		if (v == unit || !a.port.Unit(v, o) || o.dead || o.airborne || o.ally != me.ally || !StandsStill(o.vx, o.vz) || !area.Contains(o.x, o.z))
			continue;
		UnitId target = v;
		bool help = false;
		t = o;
		if (!o.beingBuilt && !(o.health < o.maxHealth)) {
			const UnitId site = a.port.Building(v);
			if (site != NO_UNIT && site != unit) {
				if (!a.port.Unit(site, t) || t.dead || t.ally != me.ally || !(t.beingBuilt || t.health < t.maxHealth))
					continue;
				target = site;
			} else if (a.port.WorksOnItself(v)) {
				help = true;
			} else {
				continue;
			}
		}
		// a target this builder stalled on and dropped (CheckReach) is not taken again while the stall remembers it
		if (!help && dropped != nullptr && dropped->kind == CommandKind::Repair && dropped->target == static_cast<float>(target))
			continue;
		const float gap = Gap3(me, t);
		if (best != NO_UNIT && gap >= bestGap)
			continue;
		best = target;
		bestGap = gap;
		helps = help;
	}
	return best;
}

// PARITY:faf-re CUnitGuardTask.cpp:1019-1115: the guard goes to its place at the spot and stays there; pushed off, it goes back.
// DESIGN: where its walk ended counts as the place, for our walks end up to a cell or two off, and a blocked place has no end
static void KeepSpot(Actor& a, UnitId unit, GuardWork& work, const UnitView& me, const DefFacts& def, float x, float z) {
	// DESIGN: an aircraft never stands still: it is in place within half its scan radius
	const float slack = def.Air() ? std::max(a.params.guard.ringSettle, def.guardScan / 2) : a.params.guard.ringSettle;
	if (work.anchored) {
		if (work.ax == x && work.az == z) {   // the walk there is over
			work.ax = me.x;
			work.az = me.z;
			return;
		}
		if (DetMath::Dist2(me.x - work.ax, me.z - work.az) <= slack)
			return;
	}
	work.anchored = true;
	work.ax = me.x;
	work.az = me.z;
	if (DetMath::Dist2(me.x - x, me.z - z) <= (def.Air() ? slack : a.params.guard.cell))
		return;
	work.ax = x;
	work.az = z;
	const float point[3] = {x, a.port.GroundHeight(x, z), z};
	InsertOwn(a, unit, CommandKind::Move, point, OwnKind::Follow, NO_UNIT);
}

// PARITY:faf-re CUnitGuardTask.cpp:1690-1861, CWldSession.cpp:9705-9736: a guard of a spot. An enemy in its scan radius first, then
// repairs and helping for a unit that can, then its place. It never ends by itself, but for an engineer with a further order (:1127-1138)
void CheckGuardSpot(Actor& a, UnitId unit, float x, float z, uint32_t orderTag) {
	const DefFacts* def = a.state.DefOf(unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	UnitView me;
	if (def == nullptr || slot == DenseIndex::NONE || !a.port.Unit(unit, me))
		return;
	GuardWork& work = a.state.guardWork[slot];
	if (!work.seen || work.tag != orderTag)
		work = {true, orderTag};
	UnitView spot;
	spot.x = x;
	spot.y = a.port.GroundHeight(x, z);
	spot.z = z;
	const bool leashed = !BeyondLeash(Gap3(spot, me), def->guardReturn);
	const auto drop = [&](const OrderView& step) {
		RemoveOne(a, unit, step.tag);
		a.state.own[slot] = OwnStep{};
	};
	OrderView front;
	bool walks = false;
	if (Front(a, unit, front) && front.tag != orderTag) {
		if (!IsOwnEntry(a.state.own[slot], front))
			return;   // a step of another rule (a waypoint, a step aside) goes first
		const OwnStep own = a.state.own[slot];
		UnitView t;
		switch (own.kind) {
			case OwnKind::Attack:   // CAcquireTargetTask.cpp:231-256: too far from the spot it lets the enemy go
				if (leashed) return;
				drop(front);
				break;
			case OwnKind::Repair:   // CUnitRepairTask.cpp:397-400: a mending ends when its target moves off
				if (a.port.Unit(own.target, t) && !t.dead && (t.beingBuilt || StandsStill(t.vx, t.vz))) return;
				drop(front);
				break;
			case OwnKind::Assist:
				if (a.port.Unit(own.target, t) && !t.dead && t.ally == me.ally && a.port.WorksOnItself(own.target)) return;
				drop(front);
				break;
			case OwnKind::Follow: walks = true; break;
			default: return;
		}
	}
	FollowFacts place;
	place.gx = x;
	place.gz = z;
	place.ux = me.x;
	place.uz = me.z;
	place.guardedSide = a.params.guard.cell;   // :955: 1 without a guarded unit
	place.guardScan = def->guardScan;
	if (work.ends && GuardInPlace(place, a.params.guard))   // :1779-1785
		work.ends = false;
	if (!work.ends) {
		// DESIGN: none past its leash, which would drop the enemy again at the next check
		const UnitId e = !me.holdsFire && leashed && GuardReacts(*def, nullptr) ? EnemyNearGuard(a, unit, me, *def) : NO_UNIT;
		if (e != NO_UNIT) {
			if (walks) drop(front);
			work.anchored = false;
			work.ends = true;
			InsertOnUnit(a, unit, CommandKind::Attack, e, OwnKind::Attack, e);
			return;
		}
		if (def->Has(DefFlag::Repairs)) {
			bool helps = false;
			const UnitId w = WorkNearSpot(a, unit, me, *def, x, z, helps);
			if (w != NO_UNIT) {
				if (walks) drop(front);
				work.anchored = false;
				InsertOnUnit(a, unit, helps ? CommandKind::Guard : CommandKind::Repair, w, helps ? OwnKind::Assist : OwnKind::Repair, w);
				return;
			}
		}
		if (def->Has(DefFlag::Engineer) && HasFollower(a, unit, orderTag)) {
			if (walks) drop(front);
			RemoveOne(a, unit, orderTag);
			return;
		}
	}
	if (!walks)
		KeepSpot(a, unit, work, me, *def, x, z);
}

// the builder has stood out of reach for a while and no way over the ground leads there. One held up by others, in a jam or in the
// outer ring round a full site, keeps its order, and its clock starts anew
bool GivesUp(Actor& a, ReachStall& stall, UnitId unit, const UnitView& me, const Target& t, float reach) {
	if (!StandsOut(stall, me.x, me.z, me.held, a.now, a.params.reach))
		return false;
	const WayIn way = a.port.WayTo(unit, t.x, t.z, reach + me.radius);   // the engine's own reach counts the builder's footprint too
	if (way == WayIn::Open)
		stall.standAt = a.now;
	return way == WayIn::Shut;
}

void CheckReach(Actor& a, UnitId unit, CommandKind kind, float target) {
	const DefFacts* def = a.state.DefOf(unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (def == nullptr || slot == DenseIndex::NONE)
		return;
	ReachStall& stall = a.state.stall[slot];
	Target t;
	// a builder at work is no stalled one: the engine's own reach (Common/Reach.h, both footprints) lets it work from further
	// away than buildReach + radius below
	if (!WorkTarget(a, kind, target, t) || (!t.feature && a.port.Building(unit) == t.id) || a.port.Reclaiming(unit, t.id, t.feature)
	    || (kind == CommandKind::Capture && a.port.Capturing(unit, t.id))) {
		stall = ReachStall{};
		return;
	}
	UnitView me;
	if (!a.port.Unit(unit, me))
		return;
	const float reach = def->buildReach + t.radius;
	const float dist = DetMath::Dist2(me.x - t.x, me.z - t.z);
	// ORD-004 v11 R6 (owner play-test 2026-12-09, L17272): on patrol the job and every spot walked to for it lie within
	// reach of the route; a job with no such spot, or out of tries, is dropped and the patrol goes on. Before, each stall
	// walked the builder to a further untried spot and the commander left its route for good.
	PatrolRoute(a, unit);
	const bool onPatrol = a.scratch.queue.size() >= 2;
	const float scan = def->guardScan > 0 ? def->guardScan : def->vision;
	const float routeReach = scan * a.params.patrolReachScale;
	const auto drop = [&]() {
		a.port.Queue(unit, 1, a.scratch.queue2);
		if (!a.scratch.queue2.empty() && a.scratch.queue2[0].kind == kind)
			RemoveOne(a, unit, a.scratch.queue2[0].tag);
		stall.tries = a.params.reach.tries;   // PatrolBuild skips this target while the stall remembers it
	};
	const bool search = NoteReach(stall, kind, target, dist, reach, a.now, a.params.reach);
	// the player's order on something no way leads to (up a cliff, over water) ends once it has tried a way round and has stood in one
	// place for a while, and the orders behind it run on. Before, it waited there for good. A capture has no tries: no walk round for it
	if (dist <= reach && kind != CommandKind::Capture) {   // a capture works from nearer than the build reach, and its work is asked above
		stall.standAt = NO_STEP;
	} else {
		a.port.Queue(unit, 1, a.scratch.queue2);
		// patrol points behind a repair or reclaim: the patrol's rule below drops it. It has none for a capture
		const bool may = !a.scratch.queue2.empty() && !a.scratch.queue2[0].internal
		                 && (kind == CommandKind::Capture || (!onPatrol && stall.tries > 0));
		if (!may) {
			StandsOut(stall, me.x, me.z, me.held, a.now, a.params.reach);   // the clock runs on
		} else if (GivesUp(a, stall, unit, me, t, reach)) {
			drop();
			stall = ReachStall{};   // ordered there again, it tries again
			return;
		}
	}
	if (kind == CommandKind::Capture)
		return;
	if (!search) {
		if (onPatrol && dist > reach && stall.tries >= a.params.reach.tries && !(static_cast<float>(a.now - stall.since) < a.params.reach.stall))
			drop();
		return;
	}
	float sx = 0, sz = 0;
	const bool found = FindSpot(a, stall, me.defId, unit, me, t, reach, sx, sz);
	NoteSpotSearch(stall, dist, a.now);
	if (onPatrol && (!found || !NearRoute(a.scratch.queue, sx, sz, routeReach))) {
		drop();
		return;
	}
	if (!found)
		return;
	NoteSpot(stall, sx, sz);
	const Walk walk = PlanWalk(me.x, me.z, t.x, t.z, sx, sz, dist, reach, a.params.reach);
	StartWalk(a, unit, slot, walk);
	BeginWalk(stall, walk.length, def->speed, a.now, a.params.reach);
}

void CheckWalk(Actor& a, UnitId unit) {
	const DefFacts* def = a.state.DefOf(unit);
	const DenseIndex::Slot slot = SlotOf(a, unit);
	if (def == nullptr || slot == DenseIndex::NONE)
		return;
	a.port.Queue(unit, WALK_READ, a.scratch.queue);
	const OrderView* work = nullptr;
	a.scratch.tags.clear();
	for (const OrderView& c: a.scratch.queue) {
		if (a.state.walk[slot].Has(c.tag))
			a.scratch.tags.push_back(c.tag);
		else if (work == nullptr)
			work = &c;
	}
	const bool onWork = work != nullptr && (work->kind == CommandKind::Repair || work->kind == CommandKind::Reclaim)
	                    && work->numParams == 1;
	ReachStall& stall = a.state.stall[slot];
	bool done = a.scratch.tags.empty() || !onWork;
	if (!done) {
		Target t;
		UnitView me;
		done = !WorkTarget(a, work->kind, work->params[0], t) || !a.port.Unit(unit, me)
		       || WalkArrived(me.x, me.z, t.x, t.z, def->buildReach + t.radius, a.params.reach);
		// the walk gets it nowhere: CheckReach ends the player's order at its next look
		if (!done && !work->internal && stall.active)
			done = GivesUp(a, stall, unit, me, t, def->buildReach + t.radius);
	}
	if (!done && !WalkExpired(stall, a.now))
		return;
	if (!a.scratch.tags.empty())
		a.port.Remove(unit, a.scratch.tags);
	a.state.walk[slot] = ReachWalk{};
	EndWalk(stall, a.now);
}

void RunTurnWork(Actor& a, const TurnUnit& unit, const TurnWork& work) {
	if (work.startAMove) {
		const OrderView& order = unit.queue[0];
		a.port.StartAMove(unit.unit, order.tag, order.params[0], order.params[1], order.params[2]);
	}
	ReachWork(a, unit, work.reach);
	const UnitId guarded = static_cast<UnitId>(work.guarded);
	if (work.guard == GuardAction::Check)
		CheckGuard(a, unit.unit, guarded, work.orderTag);
	else if (work.guard == GuardAction::Assist)
		CheckAssist(a, unit.unit, guarded);
	else if (work.guard == GuardAction::Spot)
		CheckGuardSpot(a, unit.unit, work.spotX, work.spotZ, work.orderTag);
	if (work.stripBelow > 0)
		Strip(a, unit, work.stripBelow);
	if (work.patrolCheck)
		CheckPatrol(a, unit.unit);
}

} // namespace KT1::Core::Orders
