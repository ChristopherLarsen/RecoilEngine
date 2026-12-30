/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Formations, the leader (REQ FRM-006). In a formation move only the leader asks for a path; the others steer to places
// that move with it. Part of the class Formations (KT1Formations.cpp); the arithmetic is Core/Formations/FormationLeader.
//
// Switch:     SupComFormationLeader (default on; off: every member goes to its own slot on its own path); a mod option, read once at the
//             match start, so it cannot change under a formation that moves
// Synced:     yes; saved with the rule's state
//
// Differences from the original: a follower starts at once and does not stand until the leader has its path (its place stays beside the
// leader meanwhile, and it asks for no path of its own); an air leader's look-ahead is the
// straight line to its goal; mates on the move do not block a follower's line; a leg with an order behind it asks for the members' places, not their facing;
// a member that has not moved for WAIT_GIVE_UP_S, or has moved but stayed on one spot for ROAM_GIVE_UP_S, no longer holds a leg up (the
// original has no limit there: one member that jitters short of its place stops a patrol for good); an aircraft counts once it has been at its place.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/PatrolStart.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h"
#include "Game/KT1/Rules/Formations/FormationsRule.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "System/MathConstants.h"
#include "System/SpringMath.h"
#include "System/SupComSimSwitch.h"
#include "System/Threading/ThreadPool.h"

namespace KT1 {

namespace F = Core::Formations;

namespace {

using Num = F::Num;

constexpr float MU = 8;                     // DESIGN: elmos a map unit
constexpr float AIR_AT_POINT = 127;         // DESIGN: elmos; an aircraft's move ends this near its point (AirCAI)
constexpr int32_t AIR_AHEAD = 8;            // DESIGN: steps of 30 a second ahead that an aircraft's move looks (AirCAI)
constexpr float NO_DISTANCE = 1;            // DESIGN: elmos; nothing to look along

F::Flat At(const CUnit& u) { return {u.pos.x, u.pos.z}; }
F::Flat Sub(F::Flat a, F::Flat b) { return {a.x - b.x, a.z - b.z}; }
// a unit inside a transport is out of the formation: it neither leads nor steers while it is carried
CUnit* Afoot(int32_t id) {
	CUnit* u = Doors::Living(id);
	return u != nullptr && u->GetTransporter() == nullptr ? u : nullptr;
}
bool Living(int32_t id) { return Afoot(id) != nullptr; }
CSupComGroundMoveType* Ground(const CUnit& u) { return dynamic_cast<CSupComGroundMoveType*>(u.moveType); }
CSupComAirMoveType* Air(const CUnit& u) { return dynamic_cast<CSupComAirMoveType*>(u.moveType); }

bool AtSlot(F::Flat p, const F::HoldRecord& m) { return F::Dist(p, {m.x, m.z}) <= MU; }
// the order goes exactly to the hold's slot: a patrol's own order, or the fight order that runs its leg
bool GoesTo(const Command& c, const F::HoldRecord& m) {
	return c.GetNumParams() >= 3 && c.GetParam(0) == static_cast<float>(m.x) && c.GetParam(2) == static_cast<float>(m.z);   // DESIGN: x, y, z
}
// the leader's look-ahead before the clamp: to the point it steers for (R3). None: it still waits for its path (R4)
std::optional<F::Flat> Ahead(const CUnit& leader, F::LeadAim& aim, int32_t frame) {
	if (leader.moveType == nullptr || leader.moveType->progressState != AMoveType::Active) return F::Flat{};
	const F::Flat at = At(leader);
	const CSupComGroundMoveType* ground = Ground(leader);
	if (ground == nullptr) return Sub({leader.moveType->goalPos.x, leader.moveType->goalPos.z}, at);
	if (aim.Due(leader.id, at, frame)) {
		std::vector<float3> points;
		ground->RouteAhead(points);
		if (points.empty()) {
			aim = {};
			return std::nullopt;
		}
		std::vector<F::Flat> route;
		for (const float3& p : points) route.push_back({p.x, p.z});
		const auto clear = [&](F::Flat p) { return ground->FollowLineClear(leader.pos, float3(p.x, leader.pos.y, p.z)); };
		aim.Take(leader.id, at, F::FarthestClear(route, at, F::AIM_REACH * MU, clear), frame);
	}
	return Sub({aim.x, aim.z}, at);
}
// how far the leader's hull is turned from the formation's facing, radians in [-pi, pi]
Num TurnError(const CUnit& leader, const F::Group& g) {
	Num error = math::atan2(leader.frontdir.x, leader.frontdir.z) - math::atan2(g.fx, g.fz);
	if (error > math::PI) error -= math::TWOPI;
	if (error < -math::PI) error += math::TWOPI;
	return error;
}
// a follower that stands off its place
bool Stuck(int32_t still, const F::Follower& f) { return still >= Core::Rate::Every(F::STALL_S) && f.lag > F::STALL_LAG; }
float3 AimOf(const F::Follower& f) {
	const F::Flat aim = F::ClampToMap({f.x, f.z}, {float3::maxxpos, float3::maxzpos});
	return {aim.x, 0.0f, aim.z};
}
bool LineBlocked(const CSupComGroundMoveType& mover, const CUnit& u, F::Flat to) {
	const F::Flat way = F::ClampLength(Sub(to, At(u)), F::PROBE_REACH * MU);
	if (F::Dist(way, {}) < NO_DISTANCE) return false;
	return !mover.FollowLineClear(u.pos, u.pos + float3(way.x, 0.0f, way.z));
}

} // namespace

void Formations::ReadLeaderSwitch() { leaderOn = SupComSimSwitch::Get("SupComFormationLeader", true); }

// R8: only an attack takes a member out, by itself, and never on a plain move
bool Formations::Engaged(const CUnit& u, const F::HoldRecord& m) { return m.order != CMD_MOVE && u.HaveTarget(); }

bool Formations::OnOwnPath(const CUnit& u) {
	const CSupComGroundMoveType* mover = Ground(u);
	return mover != nullptr && !mover->StartedAsFollower();
}

// ------------------------------------------------------------------ what the engine asks

bool Formations::Follows(const CUnit& u, Num x, Num z) const {
	if (!leaderOn || u.exitFactoryId >= 0) return false;
	const auto follower = [&](int32_t group, F::UnitId leader) {
		return state.FormOf(group) != nullptr && leader != -1 && leader != u.id && Living(leader);
	};
	if (pending.unit == u.id && AtSlot({x, z}, {.x = pending.x, .z = pending.z})) {
		const auto g = state.groups.find(pending.group);
		return g != state.groups.end() && follower(pending.group, g->second.leader);
	}
	const auto h = state.held.find(u.id);
	if (h != state.held.end() && AtSlot({x, z}, h->second)) {
		const F::LeadState* lead = state.FormOf(h->second.group);
		if (lead == nullptr || lead->arrived) return false;
		const auto f = state.follow.find(u.id);
		if (f != state.follow.end() && f->second.ownUntil != 0) return false;   // R5: on its own path
		return follower(h->second.group, state.LeaderOf(h->second.group, Living));
	}
	const auto n = state.next.find(u.id);
	if (n == state.next.end()) return false;
	const auto m = std::find_if(n->second.begin(), n->second.end(), [&](const F::HoldRecord& r) { return AtSlot({x, z}, r); });
	return m != n->second.end() && follower(m->group, state.LeaderOf(m->group, Living));
}

// R10: it runs a leg of a formation move, patrol or attack-move with more to come, and the group is not in its places there yet.
// PARITY:faf-re CAiFormationInstance.cpp:3776-4034: no member's formation command is over before every ground member is at its
// place; seen 2026-12-24 with a second formation queued with Shift (card OR10)
bool Formations::KeepsLeg(const CUnit& u) const {
	const auto h = state.held.find(u.id);
	if (h == state.held.end() || !leaderOn) return false;
	const F::HoldRecord& m = h->second;
	const F::LeadState* lead = state.FormOf(m.group);
	if (lead == nullptr || lead->formed) return false;
	const CCommandQueue& q = Doors::Queue(u);
	if (q.size() < 2) return false;
	const Command& c = q.front();   // the game rewrites the point by a few elmos: as RunsSlot, not the exact compare of GoesTo
	return c.GetNumParams() >= 3 && (c.GetID() == m.order || (m.order == CMD_PATROL && c.GetID() == CMD_FIGHT))
		&& F::RunsSlot(true, c.GetParam(0), c.GetParam(2), m, MU);   // DESIGN: x, y, z
}

bool Formations::Waits(const CUnit& u) const {
	if (!KeepsLeg(u)) return false;
	const F::HoldRecord& m = state.held.find(u.id)->second;
	return InPlace(u, m, state.FormOf(m.group)->reach);
}

// R9, PARITY:faf-re CAiFormationInstance.cpp:3969-4034, CUnitFormAndMoveTask.cpp:359-370: a ground group's move is over for all its members
// at once, wherever they are within reach of their places; seen 2026-12-26: four URL0401 stop 9 to 12 map units short (card MO4)
bool Formations::OrderOver(const CUnit& u) const {
	const auto h = state.held.find(u.id);
	if (h == state.held.end() || !leaderOn) return false;
	const F::HoldRecord& m = h->second;
	const F::LeadState* lead = state.FormOf(m.group);
	if (m.order != CMD_MOVE || lead == nullptr || !lead->formed || InfoOf(u).fly) return false;
	const CCommandQueue& q = Doors::Queue(u);
	if (q.empty()) return false;
	const Command& c = q.front();
	return c.GetID() == CMD_MOVE && c.GetNumParams() >= 3 && F::RunsSlot(true, c.GetParam(0), c.GetParam(2), m, MU) && InPlace(u, m, lead->reach);   // DESIGN: x, y, z
}
// it stays where it stops: no more is asked of its slot. With an order behind it the hold goes on to the next as after any leg
void Formations::EndOrder(const CUnit& u) {
	if (Doors::Queue(u).size() < 2) EndHold(u.id);
}

namespace FormationMoves {

bool FollowsLeader(const CUnit* unit, const float3& goal) {
	const Formations* rule = Formations::Find();
	return rule != nullptr && unit != nullptr && rule->Follows(*unit, goal.x, goal.z);
}
bool KeepsLeg(const CUnit* unit) {
	const Formations* rule = Formations::Find();
	return rule != nullptr && unit != nullptr && rule->KeepsLeg(*unit);
}
bool WaitsForFormation(const CUnit* unit) {
	const Formations* rule = Formations::Find();
	return rule != nullptr && unit != nullptr && rule->Waits(*unit);
}
bool EndsWithFormation(const CUnit* unit) {
	Formations* rule = Formations::Find();
	if (rule == nullptr || unit == nullptr || !rule->OrderOver(*unit)) return false;
	rule->EndOrder(*unit);
	return true;
}
bool WaitsForRow(const CUnit* unit) {
	const Formations* rule = Formations::Find();
	return rule != nullptr && unit != nullptr && rule->WaitsForRow(*unit);
}
void QueueReplaced(int unit) {
	if (Core::Move::matchSpeed.orderSpread <= 0) return;
	if (Formations* rule = Formations::Find(); rule != nullptr) rule->QueueReplaced(unit);
}

} // namespace FormationMoves

// ------------------------------------------------------------------ the places

// R9, without the facing: near enough to its slot, `reach` for a ground group (0: not worked out yet, by its own size). An aircraft also
// where its own move would end.
bool Formations::InPlace(const CUnit& u, const F::HoldRecord& m, Num reach) const {
	const Info& info = InfoOf(u);
	const Num near = reach > 0 ? reach : F::FormedRadius(info.member.footprint * MU, info.member.speed);
	const F::Flat slot = {m.x, m.z};
	if (F::Dist(At(u), slot) <= near) return true;
	if (!info.fly) return false;
	const float ahead = static_cast<float>(Core::Rate::Of30(AIR_AHEAD));
	return F::Dist(At(u), slot) < AIR_AT_POINT || F::Dist({u.pos.x + u.speed.x * ahead, u.pos.z + u.speed.z * ahead}, slot) < AIR_AT_POINT;
}

// R10: every member that is still in the formation, and does not fight, is in its place
bool Formations::LegReady(int32_t key, const F::Group& g, F::LeadState& lead, int32_t frame, bool counts) const {
	bool ready = true;
	for (const int32_t id : g.ids) {
		if (!ready && !counts) return false;
		const CUnit* u = Afoot(id);
		const F::HoldRecord* m = state.HoldIn(id, key);
		if (u == nullptr || m == nullptr || lead.Counted(id) || Engaged(*u, *m)) continue;
		const auto f = state.follow.find(id);
		if (f != state.follow.end() && f->second.GivenUp(frame)) continue;
		const auto h = state.held.find(id);
		if (h == state.held.end() || &h->second != m || !InPlace(*u, *m, lead.reach)) ready = false;
		else if (!InfoOf(*u).fly && Doors::Queue(*u).size() < 2 && !F::FormedFacing({u->frontdir.x, u->frontdir.z}, {m->fx, m->fz})) ready = false;
		else if (InfoOf(*u).fly) lead.Count(id);   // an aircraft does not stand at its place: once is enough
	}
	return ready;
}

void Formations::LeadPass(int32_t frame) {
	if (!leaderOn) return;
	formedUp.clear();
	for (auto& [key, lead] : state.leads) {   // a ground group before the air group over it: its number is lower
		const auto g = state.groups.find(key);
		if (lead.form && g != state.groups.end()) LeadGroup(key, g->second, lead, frame);
	}
	for (const int32_t id : formedUp) {   // all in the same step, not each at its next look
		CUnit* u = Afoot(id);
		if (u != nullptr && !u->IsStunned() && !u->beingBuilt && OrderOver(*u)) u->commandAI->SlowUpdate();
	}
}

void Formations::LeadGroup(int32_t key, const F::Group& g, F::LeadState& lead, int32_t frame) {
	const bool ahead = Core::Move::ListensAhead(Core::Move::LISTEN_LEAD, g.ids.size());   // the members' places on all threads
	const auto each = [ahead](size_t n, const auto& one) {
		if (ahead) for_mt_chunk(0, static_cast<int>(n), one, Core::Move::LISTEN_CHUNK);
		else for (int i = 0; i < static_cast<int>(n); ++i) one(i);
	};
	const auto& held = state.held;
	const CUnit* first = Afoot(state.LeaderOf(key, Living));   // whom LeaderNow names below
	led.assign(g.ids.size(), {});
	each(led.size(), [&](const int i) {
		const auto h = held.find(g.ids[i]);
		CUnit* u = Afoot(g.ids[i]);
		if (u == nullptr || h == held.end() || h->second.group != key) return;
		Led& l = led[i];
		l.unit = u;
		l.hold = &h->second;
		l.fly = InfoOf(*u).fly;
		if (first != nullptr) l.away = F::Dist(At(*u), At(*first));
	});
	std::erase_if(led, [](const Led& l) { return l.unit == nullptr; });
	if (led.empty()) {   // not begun yet, or a patrol's leg that comes again
		lead.NewLeg();
		state.aims.erase(key);
		return;
	}
	Num largest = 0, slowest = 0;   // PARITY:faf-re CAiFormationInstance.cpp:3183, 3971: by the largest, and the group's speed
	for (const Led& l : led) {
		if (l.fly) continue;
		const F::Member& member = InfoOf(*l.unit).member;
		largest = std::max(largest, member.footprint);
		if (member.speed > 0 && (slowest == 0 || member.speed < slowest)) slowest = member.speed;
	}
	lead.reach = largest > 0 ? F::FormedRadius(largest * MU, slowest) : 0;
	LeadNow now;
	now.frame = frame;
	now.leader = Afoot(state.LeaderNow(key, Living));
	if (now.leader != nullptr) {            // its slot, once it is on this leg
		const auto h = held.find(now.leader->id);
		if (h != held.end() && (h->second.group == key || h->second.group == lead.follows)) now.slot = &h->second;
	}
	const F::LeadState* over = state.FormOf(lead.follows);
	if (over != nullptr && over->arrived) lead.arrived = true;
	else if (now.slot != nullptr && F::Dist(At(*now.leader), {now.slot->x, now.slot->z}) < F::LEAD_ARRIVED * MU) lead.arrived = true;   // R3

	now.arrived = lead.arrived;
	now.steering = !lead.arrived && now.slot != nullptr;
	now.farthest = F::TURN_MIN_SPAN * MU;
	if (now.steering) {
		const std::optional<F::Flat> to = Ahead(*now.leader, state.aims[key], frame);
		now.pathWait = !to.has_value();
		if (to) now.ahead = F::ClampLength(*to, F::LEAD_LOOK_AHEAD * MU);
		now.error = TurnError(*now.leader, g);
		for (const Led& l : led) now.farthest = std::max(now.farthest, l.away);
	}
	for (Led& l : led) l.follower = &state.follow[l.unit->id];
	if (ahead) {
		each(led.size(), [&](const int i) { PlaceMember(led[i], now); });
		for (const Led& l : led) if (l.steers) SteerMember(l, now);
	} else {
		for (Led& l : led) {
			PlaceMember(l, now);
			if (l.steers) SteerMember(l, now);
		}
	}
	const bool counts = !ahead || std::any_of(led.begin(), led.end(), [](const Led& l) { return l.fly; });
	if (lead.formed || (!state.batches.empty() && state.Starting(key)) || !LegReady(key, g, lead, frame, counts)) return;
	lead.formed = true;
	for (const Led& l : led) if (!l.fly) formedUp.push_back(l.unit->id);
}

// R3: the member's place in the moving group, how far off it is, and its aim there
void Formations::PlaceMember(Led& l, const LeadNow& now) const {
	CUnit* u = l.unit;
	const F::HoldRecord& m = *l.hold;
	F::Follower& f = *l.follower;
	const bool rowWaits = m.start.Waits();   // MO2b: it is told to stand, which is not being stuck
	if (rowWaits) f.stillSet = false;        // KT1 lint: allow direct-write the follower record, no unit
	l.still = f.Still(u->pos.x, u->pos.z, now.frame, MU);
	if (Engaged(*u, m)) f.foughtAt = now.frame;   // KT1 lint: allow direct-write the follower record, no unit
	if (!now.steering || u == now.leader) f.DropPlace();
	if (u == now.leader) {
		f.lag = F::Dist(now.steering ? now.ahead : Sub({m.x, m.z}, At(*u)), {}) / MU;   // as the others' (R6)
		f.ownUntil = 0;
		l.steers = !rowWaits;
		return;
	}
	if (now.steering) {
		f.Turn(now.error, l.away / now.farthest);   // KT1 lint: allow direct-write the follower record, no unit
		const F::Flat offset = F::TurnOffset({m.x - now.slot->x, m.z - now.slot->z}, math::sin(f.heading), math::cos(f.heading));
		const F::Flat goal = {now.leader->pos.x + offset.x + now.ahead.x, now.leader->pos.z + offset.z + now.ahead.z};
		f.MovePlace(goal);
		f.lag = F::Dist(At(*u), goal) / MU;
	}
	if (now.arrived || Engaged(*u, m)) f.lag = F::Dist(At(*u), {m.x, m.z}) / MU;   // R6: to its own slot
	l.steers = !rowWaits && AimMember(l, now);
}

// the member's aim; whether SteerMember has something to look at
bool Formations::AimMember(const Led& l, const LeadNow& now) const {
	const F::Follower& f = *l.follower;
	if (CSupComAirMoveType* flier = Air(*l.unit)) {   // R7: aircraft never search
		if (!flier->StartedAsFollower()) return false;
		if (now.arrived) flier->FollowToSlot();
		else if (now.steering) flier->SetFollowAim(AimOf(f));
		return false;
	}
	CSupComGroundMoveType* mover = Ground(*l.unit);
	if (mover == nullptr) return false;
	if (!mover->StartedAsFollower()) return f.ownUntil != 0 && now.frame >= f.ownUntil && now.steering;
	if (now.arrived) mover->FollowToSlot();
	else if (now.steering) mover->SetFollowAim(AimOf(f));
	if (now.pathWait) return false;   // R4: the way is not known yet, so nothing is in it
	return Stuck(l.still, f) || F::ProbeDue(l.unit->id, now.frame / Core::Rate::Every(F::LEAD_STEP_S));
}

// R3 to R5, of a member AimMember names: the leader's one path, the look ahead, and the member's own path where its place is blocked
void Formations::SteerMember(const Led& l, const LeadNow& now) {
	CUnit& u = *l.unit;
	F::Follower& f = *l.follower;
	CSupComGroundMoveType* mover = Ground(u);
	if (l.unit == now.leader) {
		if (mover != nullptr && mover->StartedAsFollower()) mover->FollowOwnPath();   // R2: the new leader's one path
		else if (CSupComAirMoveType* flier = Air(u); flier != nullptr && flier->StartedAsFollower()) flier->FollowToSlot();
		return;
	}
	const F::Flat place = {f.x, f.z};
	if (mover->StartedAsFollower()) {
		if (!Stuck(l.still, f) && !LineBlocked(*mover, u, now.steering ? place : F::Flat{l.hold->x, l.hold->z})) return;
		f.ownUntil = now.frame + Core::Rate::Every(F::OWN_PATH_S);
		mover->FollowOwnPath();
		return;
	}
	if (mover->progressState != AMoveType::Active || LineBlocked(*mover, u, place)) {
		f.ownUntil = now.frame + Core::Rate::Every(F::OWN_PATH_S);   // stays on the path it has
		return;
	}
	f.ownUntil = 0;
	mover->FollowAgain();
}

// it leaves the formation while it moves: straight on to its own slot, never to a place that no longer moves
void Formations::ReleaseFollower(int32_t unit) {
	const CUnit* u = Doors::Unit(unit);
	if (u == nullptr) return;
	if (CSupComGroundMoveType* mover = Ground(*u); mover != nullptr && mover->StartedAsFollower()) mover->FollowToSlot();
	else if (CSupComAirMoveType* flier = Air(*u); flier != nullptr && flier->StartedAsFollower()) flier->FollowToSlot();
}

// ------------------------------------------------------------------ the patrol

// R10: a patrol's points stay in the queue, so its next leg shows as the internal fight order to another hold's slot, or as the
// patrol order there while the unit's row waits for its turn (MO2b)
void Formations::NextPatrolLeg(const CUnit& u, F::HoldRecord& m) {
	if (m.order != CMD_PATROL) return;
	const CCommandQueue& q = Doors::Queue(u);
	if (q.empty() || GoesTo(q.front(), m)) return;
	if (q.front().GetID() != CMD_PATROL && (q.front().GetID() != CMD_FIGHT || !q.front().IsInternalOrder())) return;
	const auto n = state.next.find(u.id);
	if (n == state.next.end()) return;
	const auto leg = std::find_if(n->second.begin(), n->second.end(), [&](const F::HoldRecord& r) { return r.order == CMD_PATROL && GoesTo(q.front(), r); });
	if (leg == n->second.end()) return;
	Uncap(u.id, m);
	state.TakePatrolLeg(u.id, static_cast<size_t>(leg - n->second.begin()));   // the new hold is in the same record
	m.capPending = m.slowest > 0;
}

// The start (ORD-004 R16) is a point of the formation too: laid round the members' mean place, or the end of their queues
std::vector<F::Slot> Formations::PatrolInFormation(const std::vector<F::Member>& members, const MoveOrder& o) {
	std::vector<int32_t> ids;
	bool anyPatrol = false;   // DS-000016: over the whole group
	Num cx = 0, cz = 0;
	for (const F::Member& m : members) {
		ids.push_back(m.id);
		const CCommandQueue& q = Doors::Queue(*Doors::Unit(m.id));
		anyPatrol = anyPatrol || Core::Orders::QueueEndsInPatrol(!q.empty(), !q.empty() && q.back().GetID() == CMD_PATROL);
		const float3 at = Doors::Unit(m.id)->commandAI->KT1PatrolAnchor(o.shift);
		cx += at.x;
		cz += at.z;
	}
	MoveOrder leg = o;
	leg.leg = true;
	if (Core::Orders::GroupPatrolAddsStart(o.shift, anyPatrol, false)) {
		MoveOrder start = leg;
		start.x = cx / static_cast<Num>(ids.size());
		start.z = cz / static_cast<Num>(ids.size());
		start.hasOrigin = false;
		Move(ids, start);
		leg.shift = true;
	}
	return Move(ids, leg);
}

} // namespace KT1
