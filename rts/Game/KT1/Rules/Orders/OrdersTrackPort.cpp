/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, step S10: see OrdersTrackPort.h.

#include "OrdersTrackPort.h"

#include <algorithm>
#include <array>

#include "OrdersInternal.h"

#include "Game/KT1/Core/Common/MidRect.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/RulesLightCheck.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h"
#include "Lua/LuaPathFinder.h"
#include "Lua/LuaRulesParams.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/Threading/ThreadPool.h"

namespace KT1::Orders {

namespace CO = Core::Orders;

namespace {

constexpr int GOAL_Z = 2;   // DESIGN: a move's parameters are x, y, z

// ord_orders.lua's fill as the walk takes it
CO::FillAnswer FillOf(CO::UnitId unit, float gx, float gz, Core::Move::ReachRegions& regions, const float3* ordered = nullptr) {
	CO::FillAnswer a;
	const CUnit* u = unitHandler.GetUnit(unit);
	UnitReachPoint r;
	if (u == nullptr || !GetUnitReach(*u, gx, gz, UnitReachPoint::DEFAULT_SQUARES, r, true, ordered, &regions)) return a;
	a.verdict = r.reached ? CO::Reach::Reachable : (r.limited ? CO::Reach::Undecided : CO::Reach::Unreachable);
	a.hasNearest = true;
	a.nx = r.x;
	a.nz = r.z;
	a.hasVisited = true;
	a.visited = static_cast<float>(r.visited);
	a.cost = r.cost;
	return a;
}

// as Spring.SetUnitRulesParam writes them (private)
void SetParam(CUnit& u, const char* name, float value) {
	LuaRulesParams::Param& p = u.modParams[name];
	p.value.emplace<float>(value);
}

} // namespace

bool ReadTrackFacts(CO::UnitId unit, CO::TrackFacts& out) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	if (const ::Command* front = Internal::FrontOf(*u); front != nullptr) {
		const CO::OrderView view = Internal::ViewOf(*front);
		ReadTrackFacts(*u, &view, out);
	} else {
		ReadTrackFacts(*u, nullptr, out);
	}
	return true;
}

void ReadTrackFacts(const CUnit& unit, const CO::OrderView* front, CO::TrackFacts& out) {
	const CUnit* u = &unit;
	out = CO::TrackFacts{};
	out.unit = u->id;
	out.defId = u->unitDef->id;
	out.carried = u->GetTransporter() != nullptr;
	out.stunned = u->IsStunned() || u->beingBuilt       // Spring.GetUnitIsStunned's first result
		|| u->kt1MotionLock                             // its script holds it (legs coming out, a gun unpacking): it keeps its order
		|| (u->UsingScriptMoveType() && Doors::ParamOf(*u, "cmd_arriving", 0.0f) != 0.0f)   // still in its ship: the order waits for its release
		|| FormationMoves::WaitsForRow(u);              // MO2b: made to stand too, so its move is not stuck
	if (front != nullptr) {
		const CO::OrderView& c = *front;
		out.hasCommand = true;
		out.kind = c.kind;
		out.internal = c.internal;
		out.tag = c.tag;
		if (const CCommandAI* cai = u->commandAI; c.kind == CO::CommandKind::Move && cai != nullptr && cai->commandQue.size() > 1)
			out.nextTag = cai->commandQue[1].GetTag();
		out.goalX = (c.numParams > 0) ? c.params[0] : 0;
		out.goalZ = (c.numParams > GOAL_Z) ? c.params[GOAL_Z] : 0;
	}
	out.x = u->pos.x;
	out.z = u->pos.z;
	out.speed = u->speed.w;
}

bool EngineProbeWorld::Place(CO::UnitId unit, CO::UnitPlace& out) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	out = {u->unitDef->id, u->pos.x, u->pos.z, u->midPos.x, u->midPos.z};
	return true;
}

// Spring.TestMoveOrder(defID, x, GroundHeight(x, z), z, 0, 0, 0, true, false, false), synced with full read
bool EngineProbeWorld::GroundOpen(int32_t defID, float x, float z) {
	const UnitDef* ud = unitDefHandler->GetUnitDefByID(defID);
	if (ud == nullptr || ud->pathType == -1u) return false;
	const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud->pathType);
	if (md == nullptr) return !ud->IsImmobileUnit();
	const float3 pos(x, CGround::GetHeightReal(x, z, true), z);
	MoveTypes::CheckCollisionQuery query(md, pos);
	return md->TestMoveSquare(query, pos, ZeroVector, true, false, false);
}

bool EngineTrackPort::Read(CO::UnitId unit, CO::TrackFacts& out) {
	if (next < facts.size() && facts[next].unit == unit) {
		out = facts[next++];
		return true;
	}
	const auto it = std::lower_bound(facts.begin(), facts.end(), unit,
		[](const CO::TrackFacts& f, CO::UnitId id) { return f.unit < id; });
	if (it == facts.end() || it->unit != unit) return false;
	out = *it;
	next = static_cast<size_t>(it - facts.begin()) + 1;
	return true;
}

bool EngineTrackPort::InFactory(const CO::TrackFacts& f) {
	EngineProbeWorld world;
	return CO::InFactory(state, world, probes, f.unit, f.x, f.z, scratch);
}

bool EngineTrackPort::BoxedIn(const CO::TrackFacts& f) {
	EngineProbeWorld world;
	return CO::BoxedIn(state, world, probes, f.unit, f.defId, f.x, f.z, scratch);
}

// this tree's move types report no supcomRouteWaits and no supcomRouteEndFrame; exactGoal as GetUnitMoveTypeData has it
static CO::RouteFacts RouteOf(CO::UnitId unit) {
	CO::RouteFacts route;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (const CSupComGroundMoveType* mt = (u != nullptr)? dynamic_cast<const CSupComGroundMoveType*>(u->moveType): nullptr) {
		route.exactGoal = CSupComGroundMoveType::ExactGoalEnabled();
		route.holdsCross = mt->CoverHolding();
		route.waitsAtGap = mt->WaitsAtGap();
		route.moved = CSupComGroundMoveType::NudgesCount() && mt->MovedLately();
		route.waitsForTraffic = CSupComGroundMoveType::TrafficWaits();
		route.restClock = CSupComGroundMoveType::RestClock();
		route.turning = (u->heading != mt->GetWantedHeading());
		route.fullTurn = (mt->GetTurnRate() > 0.0f)? SPRING_CIRCLE_DIVS / mt->GetTurnRate(): 0.0f;
	}
	return route;
}

const TrackAhead* EngineTrackPort::Known(CO::UnitId unit) const {
	return next > 0 && next <= answers.size() && answers[next - 1].unit == unit ? &answers[next - 1] : nullptr;
}

// one of Ahead's units, not the mover, faster than `over`; where it stands in the squares is not asked here
static bool DrivesAt(const CUnit& v, const CUnit& mover, float x, float z, float radius, float over) {
	if (!(v.speed.w > over) || &v == &mover) return false;
	if (!Core::Common::InRect(v.midPos.x, v.midPos.z, x - radius, z - radius, x + radius, z + radius) || v.midPos.SqDistance2D(float3(x, 0.0f, z)) > radius * radius) return false;
	return teamHandler.AlliedTeams(v.team, mover.team) && v.unitDef->canmove;
}

// the first such unit, nullptr: none. `last`: asked first. Only reads, so on several threads too
static const CUnit* WhoDrives(const CUnit& mover, float x, float z, float radius, float over, const CUnit* last = nullptr) {
	const float3 mins(x - radius, 0.0f, z - radius), maxs(x + radius, 0.0f, z + radius);
	QuadFieldQuery query;
	quadField.GetQuadsRectangle(query, mins, maxs);
	// only if the search below would meet it: a carried unit, say, is in no square
	if (last != nullptr && DrivesAt(*last, mover, x, z, radius, over)
		&& std::any_of(query.quads->begin(), query.quads->end(), [&](int q) { return std::find(last->quads.begin(), last->quads.end(), q) != last->quads.end(); })) return last;
	for (const int q : *query.quads) {
		for (const CUnit* v : quadField.GetQuad(q).units)   // a unit in two quads may be looked at twice
			if (DrivesAt(*v, mover, x, z, radius, over)) return v;
	}
	return nullptr;
}

void ReadTrackAhead(const CO::State& state, const CO::ProbeParams& probes, const CO::TrackParams& params, std::span<const CO::TrackFacts> facts, std::vector<TrackAhead>& out) {
	out.assign(facts.size(), {});
	if (facts.empty()) return;
	CSupComGroundMoveType::NudgesCount();
	CSupComGroundMoveType::TrafficWaits();
	CSupComGroundMoveType::RestClock();
	CSupComGroundMoveType::ExactGoalEnabled();   // its first question reads the match option: not on several threads
	const bool looks = (Core::Move::matchSpeed.listenAhead & Core::Move::LISTEN_DRIVES) != 0;
	for_mt_chunk(0, static_cast<int>(facts.size()), [&](const int i) {
		const CO::TrackFacts& f = facts[i];
		if (!f.hasCommand || f.kind != CO::CommandKind::Move || f.internal || f.carried) return;   // the walk follows no move of it
		thread_local std::vector<CO::UnitId> around;
		EngineProbeWorld world;
		out[i].inside = CO::InsideStructure(state, world, probes, f.unit, f.x, f.z, around);
		out[i].route = RouteOf(f.unit);
		out[i].unit = f.unit;
		const CUnit* u = looks && out[i].route.waitsForTraffic ? unitHandler.GetUnit(f.unit) : nullptr;
		if (u == nullptr) return;
		const auto slot = state.SlotOf(f.unit);   // the goal as the walk will hold it: another one is asked for then
		const bool tracked = slot != Core::DenseIndex::NONE && state.move[slot].active && state.move[slot].tag == f.tag;
		if (!CO::AheadPoint(f.x, f.z, tracked ? state.move[slot].gx : f.goalX, tracked ? state.move[slot].gz : f.goalZ, params, out[i].x, out[i].z)) return;
		out[i].drives = WhoDrives(*u, out[i].x, out[i].z, params.aheadRadius, params.movingSpeed) != nullptr;
		out[i].looked = true;
	}, Core::Move::LISTEN_CHUNK);
}

bool EngineTrackPort::InsideStructure(const CO::TrackFacts& f) {
	const TrackAhead* known = Known(f.unit);
	if (known != nullptr && !Core::Move::ListenChecks()) return known->inside;
	EngineProbeWorld world;
	const bool inside = CO::InsideStructure(state, world, probes, f.unit, f.x, f.z, scratch);
	if (known != nullptr && known->inside != inside) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH inside structure f=%d unit=%d", gs->frameNum, f.unit);
	return inside;
}

std::optional<bool> EngineTrackPort::DrivesKnown(CO::UnitId unit, float x, float z, float radius, float over) {
	const TrackAhead* known = Known(unit);
	if (known == nullptr || !known->looked || known->x != x || known->z != z)
		return drivers != nullptr && Core::Move::Lighter(Core::Move::RULES_TRAFFIC) ? std::optional<bool>(DrivesNow(unit, x, z, radius, over)) : std::nullopt;
	if (!Core::Move::ListenChecks()) return known->drives;
	bool drives = false;
	for (const CO::AheadUnit& v : Ahead(unit, x, z, radius)) drives = drives || (v.unit != unit && v.speed > over);
	if (known->drives != drives) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH drives ahead f=%d unit=%d", gs->frameNum, unit);
	return drives;
}

// kt1ruleslight 16: in a march the unit that drove ahead at the last look mostly still does, so it is asked before the squares are searched
bool EngineTrackPort::DrivesNow(CO::UnitId unit, float x, float z, float radius, float over) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::TRAhead);
	const CUnit* mover = unitHandler.GetUnit(unit);
	if (mover == nullptr) return false;
	if (drivers->size() < unitHandler.MaxUnits()) drivers->assign(unitHandler.MaxUnits(), -1);
	int32_t& last = (*drivers)[unit];
	const CUnit* who = WhoDrives(*mover, x, z, radius, over, last >= 0 ? unitHandler.GetUnit(last) : nullptr);
	last = who != nullptr ? who->id : -1;
	if (Core::Move::Lighter(Core::Move::RULES_CHECK)) {
		++RulesLightCheck::counts.looks;
		bool drives = false;
		for (const CO::AheadUnit& v : Ahead(unit, x, z, radius)) drives = drives || (v.unit != unit && v.speed > over);
		if (drives != (who != nullptr) && RulesLightCheck::Say()) LOG_L(L_ERROR, "[KT1Light] MISMATCH traffic ahead f=%d unit=%d", gs->frameNum, unit);
	}
	return who != nullptr;
}

// Spring.GetUnitsInCylinder, filtered as QueuedBehind and AheadMoving filter it
std::span<const CO::AheadUnit> EngineTrackPort::Ahead(CO::UnitId unit, float x, float z, float radius) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::TRAhead);
	ahead.clear();
	const CUnit* mover = unitHandler.GetUnit(unit);
	if (mover == nullptr) return ahead;
	QuadFieldQuery query;
	quadField.GetUnitsExactMid(query, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* v : *query.units) {
		if (v == mover || v->midPos.SqDistance2D(float3(x, 0.0f, z)) > radius * radius) continue;
		if (!teamHandler.AlliedTeams(v->team, mover->team) || !v->unitDef->canmove) continue;
		ahead.push_back({v->id, v->speed.w});
	}
	return ahead;
}

CO::FillAnswer EngineTrackPort::Fill(CO::UnitId unit, float gx, float gz, CO::FillKind) {
	const KT1::StepCosts::Slice slice(KT1::StepCosts::TRFill);
	// PTH-003: goal_cell nudges the rest point on approach. When that point
	// cannot be reached, rank alternatives by the actual order, as the waypoint step does.
	const auto withArea = [&](CO::FillAnswer a) {
		if (a.verdict != CO::Reach::Unreachable) return a;
		a.shape = GetUnitReachShape(*unitHandler.GetUnit(unit));
		a.offGrid = !regions.last.fits;
		if (const int k = regions.last.region; k >= 0) {
			if (static_cast<size_t>(k) >= regionCells.size()) regionCells.resize(k + 1);
			if (regionCells[k].empty()) regionCells[k] = CellsOfLast();
			a.area = regionCells[k];
		} else {
			a.area = CellsOfLast();
		}
		return a;
	};
	const auto slot = state.SlotOf(unit);
	CO::GoalCellRecord record;
	if (slot != Core::DenseIndex::NONE && CO::FindGoalCell(state.goalCells[slot], gx, gz, CO::GOAL_CELL_EPS, record)) {
		const float3 ordered(record.x, record.y, record.z);
		return withArea(FillOf(unit, gx, gz, regions, &ordered));
	}
	return withArea(FillOf(unit, gx, gz, regions));
}

bool EngineTrackPort::FillKnown(CO::UnitId unit, float gx, float gz, CO::FillAnswer& answer) {
	if (regions.Size() == 0) return false;
	regions.knownOnly = true;
	answer = Fill(unit, gx, gz, CO::FillKind::Refill);   // the kind makes no difference to the answer
	regions.knownOnly = false;
	return answer.verdict == CO::Reach::Unreachable && regions.last.region >= 0;
}

std::vector<int32_t> EngineTrackPort::CellsOfLast() const {
	return state.changes.CellsOf(regions.LastSquares(), mapDims.mapx, SQUARE_SIZE, static_cast<float>(regions.last.margin * SQUARE_SIZE));
}

uint8_t EngineTrackPort::Shape(CO::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return (u != nullptr) ? GetUnitReachShape(*u) : uint8_t{0};
}

CO::FillAnswer EngineTrackPort::Probe(CO::UnitId unit, int32_t, float& x, float& z) { return FillOf(unit, x, z, regions); }

CO::FillAnswer EngineTrackPort::ProbeTie(CO::UnitId unit, int32_t k, float& x, float& z) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const bool shut = u != nullptr && GetUnitReachShut(*u, x, z, UnitReachPoint::DEFAULT_SQUARES, tieUnit != unit);
	tieUnit = unit;
	const bool check = Core::Move::Light(Core::Move::LIGHT_CHECK);
	CO::FillAnswer a;
	if (!shut || check) a = Probe(unit, k, x, z);
	static int asked = 0, answered = 0;   // over the process; log lines only
	if (check && ++asked % 16 == 1) LOG("[KT1Light] tie points asked: %d, now f=%d unit=%d", asked, gs->frameNum, unit);
	if (!shut) return a;
	if (check && ++answered % 16 == 1) LOG("[KT1Light] tie points answered without a fill: %d, now f=%d unit=%d", answered, gs->frameNum, unit);
	if (check && a.verdict == CO::Reach::Reachable) LOG_L(L_ERROR, "[KT1Light] MISMATCH tie point f=%d unit=%d (%.0f, %.0f)", gs->frameNum, unit, x, z);
	a = {};
	a.verdict = CO::Reach::Unreachable;
	a.cost = 0;
	return a;
}

CO::RouteFacts EngineTrackPort::Route(CO::UnitId unit) {
	const TrackAhead* known = Known(unit);
	if (known != nullptr && !Core::Move::ListenChecks()) return known->route;
	const CO::RouteFacts route = RouteOf(unit);
	if (known != nullptr && known->route != route) LOG_L(L_ERROR, "[KT1Crowd] MISMATCH route f=%d unit=%d", gs->frameNum, unit);
	return route;
}

float EngineTrackPort::GroundHeight(CO::UnitId, float x, float z) { return CGround::GetHeightReal(x, z, true); }

void EngineTrackPort::SetStopPoint(CO::UnitId unit, float x, float z) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (!write || u == nullptr || !Check::MayWrite()) return;
	SetParam(*u, "ord_stop_x", x);
	SetParam(*u, "ord_stop_z", z);
}

void EngineTrackPort::Give(const CO::TrackOrder& order) {
	if (!write) return;
	answers = {};   // an order can change what was read
	tieUnit = CO::NO_UNIT;
	// a push-resistant unit blocks like a structure while it stands: an order can change that
	const CUnit* u = unitHandler.GetUnit(order.unit);
	if (u != nullptr && u->moveType->IsPushResistant()) {
		regions.Clear();
		regionCells.clear();
	}
	if (order.kind == CO::TrackOrderKind::Remove) {
		Internal::Remove(order.unit, order.tag);
		return;
	}
	// position 0, the move, no options of its own, the point
	const std::array<float, 6> params = {0.0f, static_cast<float>(CMD_MOVE), 0.0f, order.x, order.y, order.z};
	Internal::Give(order.unit, CMD_INSERT, params, ALT_KEY);
}

bool EngineTrackPort::FrontTag(CO::UnitId unit, uint32_t& tag) {
	Internal::ReadQueue(unit, 1, queue);
	if (queue.empty()) return false;
	tag = queue.front().tag;
	return true;
}

void EngineTrackPort::Failed(CO::UnitId unit, CO::FailReason) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (!write || u == nullptr || !Check::MayWrite()) return;
	SetParam(*u, "order_failed", static_cast<float>(gs->frameNum));
}

} // namespace KT1::Orders
