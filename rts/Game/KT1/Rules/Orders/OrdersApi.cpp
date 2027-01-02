/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: OrdersApi.h. The reads other families make of the family's state; the rest are stubs (LUA-FREE H01): no caller yet.

#include "OrdersApi.h"

#include <algorithm>

#include "OrdersInternal.h"
#include "Game/KT1/Host/SimContext.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Core/Orders/GuardRules.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Core/Orders/FerryEdit.h"
#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"

namespace KT1::Orders {

namespace {

namespace CO = Core::Orders;

// the state and the unit's record, or false: the system is off or keeps none of it
bool Kept(int unit, CO::State*& state, Core::DenseIndex::Slot& slot) {
	state = Internal::State();
	if (state == nullptr) return false;
	slot = state->SlotOf(unit);
	return slot != Core::DenseIndex::NONE;
}
const CO::FerryRoute* Route(int unit) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	return Kept(unit, s, slot) && s->ferry[slot].active ? &s->ferry[slot] : nullptr;
}

} // namespace

bool IsAMove(const SimContext&, int) { return false; }
int AMoveTarget(const SimContext&, int) { return -1; }
void AmTargetOf(const SimContext&, int, std::vector<int>&) {}

Core::Orders::Task GuardTask(const SimContext&, int) { return {}; }
int GuardRepairOf(const SimContext&, int builder) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	return Kept(builder, s, slot) ? s->guardRepair[slot] : CO::NO_UNIT;
}
int GuardShieldOf(const SimContext&, int builder) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	return Kept(builder, s, slot) ? s->guardShield[slot] : CO::NO_UNIT;
}
void GuardShields(const SimContext&, std::vector<std::pair<int, int>>& out) {
	const CO::State* s = Internal::State();
	if (s == nullptr) return;
	const size_t first = out.size();
	for (int32_t slot = 0; slot < s->units.index.Size(); ++slot)
		if (s->guardShield[slot] != CO::NO_UNIT) out.emplace_back(s->units.index.IdOf(slot), s->guardShield[slot]);
	std::sort(out.begin() + static_cast<std::ptrdiff_t>(first), out.end());
}
void ClearGuardShield(const SimContext&, int builder) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	if (Kept(builder, s, slot)) s->guardShield[slot] = CO::NO_UNIT;
}
bool Refused(const SimContext& c, int unit) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	return Kept(unit, s, slot) && s->stripped[slot] != CO::NO_STEP && s->stripped[slot] >= c.frame - 1;
}

constexpr float ELMOS_PER_MU = 8.0f;   // DESIGN: 1 map unit = 8 elmos
float PatrolPursuitLimit(const SimContext&) {
	return Internal::State() != nullptr ? Internal::Config().patrol.pursuit_limit_mu * ELMOS_PER_MU : 0.0f;
}
bool PatrolGoesOn(const SimContext&) { return Internal::State() != nullptr; }
bool PatrolHolds(const SimContext&, int unit) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	return Kept(unit, s, slot) && s->pending[slot].active && s->pending[slot].kind == CO::CommandKind::Reclaim;
}
float GuardScanOf(const SimContext&, int unitDefID) {
	const auto& defs = Internal::Defs();
	return Internal::State() != nullptr && unitDefID >= 0 && static_cast<size_t>(unitDefID) < defs.size() ? defs[unitDefID].guardScan : 0.0f;
}
float GuardReturnOf(const SimContext&, int unitDefID) {
	const auto& defs = Internal::Defs();
	return Internal::State() != nullptr && unitDefID >= 0 && static_cast<size_t>(unitDefID) < defs.size() ? defs[unitDefID].guardReturn : -1.0f;
}
float AttackStopDistance(const SimContext&) {
	return Internal::State() != nullptr ? Internal::Config().attack_order.stop_mu * ELMOS_PER_MU : 0.0f;
}

Core::Orders::FireState DefaultFireState(const SimContext&, int) { return Core::Orders::FireState::Hold; }
Core::Orders::FireState FireStateOf(const SimContext&, int unit) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	return Kept(unit, s, slot) ? static_cast<CO::FireState>(s->fireState[slot]) : CO::FireState::Free;
}
void SetFireState(const SimContext&, int unit, Core::Orders::FireState state) { Internal::SetFireState(unit, state); }

bool EngineEndsBlocked(const SimContext&, int) { return false; }
bool EngineDropped(const SimContext&, float, float, float, bool, float, float, float, float) { return false; }
bool RedirectUnreachable(const SimContext&, const Core::Orders::RedirectQuery&, bool) { return false; }
bool StaleFill(const SimContext&, float, float, bool, float, float, float, float, bool) { return false; }
bool RefillDue(const SimContext&, const Core::Orders::MoveTrack&, float, float, bool) { return false; }
bool OrderFillBeyond(const SimContext&, float, float, float, float) { return false; }
bool TieNear(const SimContext&, float, float, float, float, float) { return false; }
void MarkBlockChange(const SimContext&, float, float, float) {}

FerryStays::FerryStays() {
	if (CO::State* s = Internal::State(); s != nullptr) { before = s->givingFerryOrder; s->givingFerryOrder = true; }
}
FerryStays::~FerryStays() {
	if (CO::State* s = Internal::State(); s != nullptr) s->givingFerryOrder = before;
}
bool HasFerry(const SimContext&, int transport) { return Route(transport) != nullptr; }
int FerryMarker(const SimContext&, int transport) {
	const CO::FerryRoute* route = Route(transport);
	return route != nullptr ? route->marker : CO::NO_UNIT;
}
int FerryEndMarker(const SimContext&, int) { return -1; }
void FerryWaiting(const SimContext&, int transport, std::vector<int>& units) {
	if (const CO::FerryRoute* route = Route(transport)) units.insert(units.end(), route->waiting.begin(), route->waiting.end());
}

void FerryStanding(const SimContext&, int transport, std::vector<int>& units) {
	if (const CO::FerryRoute* route = Route(transport)) Internal::StandingRiders(*route, units);
}

bool UseFerry(const SimContext&, int unit, int marker) {
	CO::State* s = Internal::State();
	if (s == nullptr || marker < 0) return false;
	CO::DropFerrySpot(*s, unit);   // MO11: it sets out for where the beacon is now
	bool used = false;
	for (const int32_t t : s->ferryUnits.Ids()) {
		const Core::DenseIndex::Slot slot = s->SlotOf(t);
		if (slot == Core::DenseIndex::NONE || !s->ferry[slot].active || s->ferry[slot].marker != marker) continue;
		std::vector<CO::UnitId>& r = s->ferry[slot].riders;
		const auto it = std::lower_bound(r.begin(), r.end(), unit);
		if (it == r.end() || *it != unit) r.insert(it, unit);
		used = true;   // port 11-079: every route on a shared beacon may carry it; the first to load it takes it
	}
	return used;
}

bool JoinFerry(const SimContext&, int transport, int marker) { return Internal::JoinFerry(transport, marker); }

bool IsFerryMarker(const SimContext&, int unit) {
	const CO::State* s = Internal::State();
	if (s == nullptr || unit < 0) return false;
	for (const int32_t t : s->ferryUnits.Ids()) {
		const Core::DenseIndex::Slot slot = s->SlotOf(t);
		if (slot != Core::DenseIndex::NONE && s->ferry[slot].active && s->ferry[slot].marker == unit) return true;
	}
	return false;
}

bool HasGuardRing(const SimContext&, int unit, int guarded) {
	if (Internal::State() == nullptr) return false;
	int g = -1;
	float dx = 0.0f, dz = 0.0f;
	return Internal::RingOf(unit, g, dx, dz) && g == guarded;
}

bool GuardsInGroup(const SimContext& context, int unit, int guarded) {
	return HasGuardRing(context, unit, guarded) && Internal::RingShared(unit, guarded);
}

bool KeepsGuardSpot(const SimContext&, int unit) {
	const auto& defs = Internal::Defs();
	const CUnit* u = unitHandler.GetUnit(unit);
	if (Internal::State() == nullptr || u == nullptr || static_cast<size_t>(u->unitDef->id) >= defs.size()) return false;
	return CO::KeepsSpot(defs[u->unitDef->id]);
}

bool GuardHelps(const SimContext&, int unit) {
	const auto& defs = Internal::Defs();
	const CUnit* u = unitHandler.GetUnit(unit);
	if (Internal::State() == nullptr || u == nullptr || static_cast<size_t>(u->unitDef->id) >= defs.size()) return false;
	return CO::HelpsCharge(defs[u->unitDef->id]);
}

bool WalksToHelp(const SimContext& context, int unit, int guarded) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const CUnit* g = unitHandler.GetUnit(guarded);
	if (u == nullptr || g == nullptr || g->beingBuilt || g->health < g->maxHealth || !GuardHelps(context, unit)) return false;
	if (!CO::StandsStill(g->speed.x, g->speed.z)) return false;
	if (Core::Reach::Reaches(u->pos.x - g->pos.x, u->pos.z - g->pos.z, u->unitDef->kt1ReachSide, g->unitDef->kt1ReachSide,
			u->unitDef->buildDistance)) return false;
	float room = 0, max = 0, perWork = -1;
	return Internal::WorksOnItself(guarded) || (ShieldsApi::Room(guarded, room, max, &perWork) && room > 0 && perWork != 0);
}

bool GuardWalksBack(const SimContext&, int unit, int guarded) {
	const auto& defs = Internal::Defs();
	const CUnit* u = unitHandler.GetUnit(unit);
	const CUnit* g = unitHandler.GetUnit(guarded);
	if (Internal::State() == nullptr || u == nullptr || g == nullptr) return false;
	if (static_cast<size_t>(std::max(u->unitDef->id, g->unitDef->id)) >= defs.size()) return false;
	const CO::DefFacts& guard = defs[u->unitDef->id];
	const CO::DefFacts& charge = defs[g->unitDef->id];
	CO::FollowFacts f;
	f.gx = g->pos.x;
	f.gz = g->pos.z;
	f.ux = u->pos.x;
	f.uz = u->pos.z;
	f.guardedSide = 2 * std::max(charge.halfX, charge.halfZ);
	f.guardScan = guard.guardScan;
	return !CO::GuardInPlace(f, CO::MakeGuardParams(Internal::Config()));
}

bool FerryBeside(const SimContext&, int transport) {
	const CO::FerryRoute* route = Route(transport);
	if (route == nullptr) return false;
	const CUnit* t = unitHandler.GetUnit(transport);
	const CUnit* m = route->marker >= 0 ? unitHandler.GetUnit(route->marker) : nullptr;
	if (t == nullptr || m == nullptr) return false;
	const CO::FerryParams p = CO::MakeFerryParams(Internal::Config());
	const float reach = p.waitDistance + p.returnDistance;
	const float dx = t->pos.x - m->pos.x, dz = t->pos.z - m->pos.z;
	return dx * dx + dz * dz <= reach * reach;
}

bool FerryHolds(const SimContext&, int transport, int unit) {
	const CO::FerryRoute* route = Route(transport);
	return route != nullptr && CO::HoldsFerryLoad(*route, unit);
}

bool FerryLoadHeld(const SimContext&, int transport, int unit, bool queued, std::span<const int> joined) {
	const CO::FerryRoute* route = Route(transport);
	if (route == nullptr) return false;
	if (std::binary_search(route->riders.begin(), route->riders.end(), unit)) return false;
	if (queued) {
		CO::State* state = nullptr;
		Core::DenseIndex::Slot slot{};
		if (Kept(transport, state, slot)) CO::HoldFerryLoad(state->ferry[slot], unit, joined);
		return true;
	}
	Internal::EndFerry(transport);
	return false;
}

bool KeepForRide(const SimContext&, int transport, int unit, int command, int options, const std::vector<float>& params) {
	const CO::FerryRoute* route = Route(transport);
	if (route == nullptr || !std::binary_search(route->riders.begin(), route->riders.end(), unit)) return false;
	CO::State* state = nullptr;
	Core::DenseIndex::Slot slot{};
	if (!Kept(transport, state, slot)) return false;
	CO::AddRiderOrder(*state, unit, transport, {command, static_cast<uint8_t>(options), params});
	return true;
}

void NoteGoalCell(const SimContext&, int, const Core::Orders::GoalCellRecord&) {}
std::span<const Core::Orders::GoalCellRecord> GoalCellRecords(int unit) {
	CO::State* s = nullptr;
	Core::DenseIndex::Slot slot{};
	if (!Kept(unit, s, slot)) return {};
	const auto& records = s->goalCells[slot];
	return {records.data(), records.size()};
}
std::span<const Core::Orders::GoalCellRecord> GoalCellRecords(const SimContext&, int unit) { return GoalCellRecords(unit); }

} // namespace KT1::Orders
