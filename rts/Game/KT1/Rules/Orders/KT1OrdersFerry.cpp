/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, step S12: the self-destruct countdown pass and the ferry pass of ord_orders.lua's GameFrame, as the Lua has
// them (LUA-FREE S12; port, then correct). Orders' pre-turn pass calls them, in the Lua's order: dropped
// reclaims, RunSelfDestructs, move tracking, RunFerries (then the waypoint insert).
// Core: Core/Orders/QueueHandling.cpp. The route set-up and EndFerry are ORDERS C's (OrdersRowActions.cpp).
//
// The load plan, the full test and the left-behind note are GLUE's room rules, pulled forward as native calls
// (Rules/Cargo/CargoApi.h; plan ruling 2026-11-28).

#include <algorithm>
#include <vector>

#include "OrdersInternal.h"

#include "Game/KT1/Rules/Cargo/CargoApi.h"

#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/SimContext.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Map/Ground.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"

namespace KT1::Orders::Internal {

namespace CO = Core::Orders;

namespace {

constexpr int GUARD_READ = 4;            // DESIGN (the Lua's Spring.GetUnitCommands(u, 4)): entries read for the guard order
constexpr size_t UNLOAD_ONE = 1;         // DESIGN (ORD-007 R5): a lone unit is set down at the end point
constexpr int POINT = 3;                 // DESIGN (engine fact): x, y, z

const CUnit* U(int id) { return (id < 0) ? nullptr : unitHandler.GetUnit(id); }

// Lua FerryOrder(t, cmdID, params, opts): an order the EndsFerry row lets through
void FerryOrder(CO::State& s, int t, int cmd, std::span<const float> params, std::uint8_t opts) {
	s.givingFerryOrder = true;
	Give(t, cmd, params, opts);
	s.givingFerryOrder = false;
}

// Lua Unload(t, fr, n)
void Unload(CO::State& s, int t, const CO::FerryRoute& fr, size_t n, const CO::FerryParams& p) {
	if (n == UNLOAD_ONE) {
		const float q[] = {fr.ex, fr.ey, fr.ez};
		FerryOrder(s, t, CMD_UNLOAD_UNIT, q, 0);
	} else {
		const float q[] = {fr.ex, fr.ey, fr.ez, p.dropRadius};
		FerryOrder(s, t, CMD_UNLOAD_UNITS, q, 0);
	}
}

// Lua: the guard order on the marker among the first four entries
bool GuardsMarker(const CUnit* u, int marker) {
	int n = 0;
	for (const Command& c : u->commandAI->commandQue) {
		if (n++ >= GUARD_READ) break;
		if (c.GetID() == CMD_GUARD && c.GetNumParams() >= 1 && static_cast<int>(c.GetParam(0)) == marker) return true;
	}
	return false;
}

// GG.SpcCargo and the unit facts PlanFerry reads
class World final : public CO::FerryWorld {
public:
	explicit World(int t) : t(t) {}
	bool SetDown(CO::UnitId u) const override { const CUnit* cu = U(u); return cu != nullptr && cu->GetTransporter() == nullptr; }
	void SelectLoad(std::span<const CO::UnitId> waiting, std::vector<CO::UnitId>& taken, std::vector<CO::UnitId>& left) const override {
		Cargo::SelectLoad(t, waiting, taken, left);
	}
	bool Full() const override { return Cargo::Full(t); }
private:
	int t;
};

// Lua Ferry(t, fr): the facts, then PlanFerry's writes in its order
void Ferry(CO::State& s, int t, CO::FerryRoute& fr, int f, const CO::FerryParams& p) {
	using K = CO::FerryAction::Kind;
	const CUnit* tr = U(t);
	const CUnit* marker = U(fr.marker);
	if (tr == nullptr) return;
	if (marker == nullptr) { EndFerry(t); return; }
	const float mx = marker->pos.x, my = marker->pos.y, mz = marker->pos.z;
	// UI-GAP-024 v4 R6/R7: only the units given the order to use the marker board; a guard of it never does
	std::vector<CO::UnitId> guarding;
	int32_t boarding = 0;
	std::vector<CO::UnitId> reached;
	const float mu = Config().elmos_per_mu;
	const float walkTo = 2.0f * mu;     // DESIGN: a move ending within 2 map units of the transport is the walk to it
	const float reachPad = 1.0f * mu;   // DESIGN: a unit within 1 map unit of the transport's edge has reached it
	std::erase_if(fr.riders, [&](CO::UnitId r) {
		const CUnit* u = U(r);
		if (u == nullptr) return true;
		if (u->GetTransporter() != nullptr) return false;
		const CCommandQueue& rq = u->commandAI->commandQue;
		if (!rq.empty() && rq.front().GetID() == CMD_LOAD_ONTO && rq.front().GetNumParams() == 1 && static_cast<int>(rq.front().GetParam(0)) == t) { ++boarding; return false; }
		// UI-GAP-024 v4 R7: walking to the stopped transport (K::Load's move); loaded once it reaches it
		if (!rq.empty() && rq.front().GetID() == CMD_MOVE && rq.front().GetNumParams() >= 3
		    && rq.front().GetPos(0).SqDistance2D(tr->pos) <= walkTo * walkTo) {
			++boarding;
			if (u->pos.SqDistance2D(tr->pos) <= (tr->radius + u->radius + reachPad) * (tr->radius + u->radius + reachPad)) reached.push_back(r);
			return false;
		}
		return !GuardsMarker(u, fr.marker);
	});
	for (const CO::UnitId r : reached) {   // at the transport: its load order (GLUE's pickup, the transport beside it)
		const float onto[] = {static_cast<float>(t)};
		Give(r, CMD_LOAD_ONTO, onto, 0);
	}
	// UI-GAP-024 v4 R7: every rider still on its way counts, wherever it is: once the transport stops, each starts toward it
	// within ferry_board_start, those still walking to the marker included (riders are kept ascending)
	for (const CO::UnitId r : fr.riders) {
		const CUnit* u = U(r);
		if (u != nullptr && u->GetTransporter() == nullptr && GuardsMarker(u, fr.marker)) guarding.push_back(r);
	}
	const CCommandQueue& q = tr->commandAI->commandQue;
	std::vector<CO::UnitId> carried;
	for (const CUnit::TransportedUnit& tu : tr->transportedUnits) carried.push_back(tu.unit->id);
	CO::FerryFacts facts;
	facts.guarding = guarding;
	facts.carried = carried;
	facts.queueEmpty = q.empty();
	facts.frontIsLoad = !q.empty() && q.front().GetID() == CMD_LOAD_UNITS;
	facts.x = tr->pos.x; facts.z = tr->pos.z;
	facts.speed = tr->speed.Length2D();
	facts.boarding = boarding;
	facts.markerX = mx; facts.markerZ = mz;
	std::vector<CO::FerryAction> plan;
	CO::PlanFerry(fr, facts, World(t), f, p, plan);
	for (const CO::FerryAction& act : plan) {
		switch (act.kind) {
			case K::Stop: Give(act.unit, CMD_STOP, {}, 0); break;
			case K::Load:   // UI-GAP-024 v4 R7: the unit walks to the stopped transport; it is loaded on reaching it (above)
			{
				const float to[POINT] = {tr->pos.x, CGround::GetHeightReal(tr->pos.x, tr->pos.z), tr->pos.z};
				Give(act.unit, CMD_MOVE, to, 0);
				break;
			}
			case K::NoteRefused: Cargo::NoteRefused(t, act.count, false, f); break;
			case K::Unload: Unload(s, t, fr, static_cast<size_t>(act.count), p); break;
			case K::MoveBack: {
				float wx = mx, wz = mz;
				CO::WaitSpot(facts, p, wx, wz);
				const float to[POINT] = {wx, CGround::GetHeightReal(wx, wz), wz};
				FerryOrder(s, t, CMD_MOVE, to, 0);
				break;
			}
		}
	}
}

} // namespace

// Lua: for u, at in SortedPairs(selfd) do if f >= at then selfd[u] = nil; DestroyUnit(u, true) (with its explosion)
void RunSelfDestructs(const SimContext& c) {
	CO::State* s = State();
	if (s == nullptr || c.check) return;
	CO::KillDueSelfDestructs(*s, c.frame, [&c](CO::UnitId u) { return c.ids.Contains(u); }, [&c](CO::UnitId u) {
		CUnit* unit = unitHandler.GetUnit(u);
		if (unit != nullptr && !unit->isDead)
			c.Write([unit]() { unit->ForcedKillUnit(nullptr, true, false, -CSolidObject::DAMAGE_KILLED_LUA); });
	});
}

// Lua: if f % H.Every(0.5) == 0 then for t, fr in SortedPairs(ferries) do Ferry(t, fr) or EndFerry(t)
void RunFerries(const SimContext& c) {
	CO::State* s = State();
	if (s == nullptr || c.check) return;
	const CO::FerryParams p = CO::MakeFerryParams(Config());
	if (c.frame % p.period != 0) return;
	const std::vector<int32_t> ids(s->ferryUnits.Ids().begin(), s->ferryUnits.Ids().end());
	for (const int32_t t : ids) {
		if (!c.ids.Contains(t)) continue;
		const auto slot = s->SlotOf(t);
		if (unitHandler.GetUnit(t) == nullptr || slot == Core::DenseIndex::NONE || !s->ferry[slot].active) { EndFerry(t); continue; }
		Ferry(*s, t, s->ferry[slot], c.frame, p);
	}
}

namespace {

constexpr int UNLOAD_CLIENT_ORDER = 19992;   // DESIGN: beside Orders' UnitCmdDone client (19990)
constexpr const char* SYSTEM = "Orders";

// Lua gadget:UnitUnloaded: a trip unit is stopped as it is set down (on mode; check writes nothing)
class UnloadClient final : public CEventClient {
public:
	UnloadClient() : CEventClient("[KT1OrdersFerry]", UNLOAD_CLIENT_ORDER, true) {}
	bool WantsEvent(const std::string& name) override { return name == "UnitUnloaded"; }
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void UnitUnloaded(const CUnit* u, const CUnit* t) override {
		CO::State* s = State();
		if (s == nullptr || u == nullptr || t == nullptr || Check::InCheck(SYSTEM)) return;
		const auto slot = s->SlotOf(t->id);
		if (slot != Core::DenseIndex::NONE && CO::StopOnSetDown(s->ferry[slot], u->id)) Give(u->id, CMD_STOP, {}, 0);
	}
};

// Not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit.
UnloadClient* unloadClient = nullptr;

} // namespace

// called from RegisterQueueHandling (game setup)
void AddUnloadClient() {
	if (unloadClient == nullptr) unloadClient = new UnloadClient();
	else eventHandler.RemoveClient(unloadClient);
	eventHandler.AddClient(unloadClient);
}

} // namespace KT1::Orders::Internal
