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
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Rules/Pickup/PickupRule.h"

#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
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
// via: first through these route points, in order (PARITY: faf-re CUnitFerryTask flies every point out)
void Unload(CO::State& s, int t, const CO::FerryRoute& fr, size_t n, const CO::FerryParams& p, std::span<const float> via) {
	std::uint8_t opts = 0;
	for (size_t i = 0; i + POINT <= via.size(); i += POINT) {
		FerryOrder(s, t, CMD_MOVE, via.subspan(i, POINT), opts);
		opts = SHIFT_KEY;
	}
	if (n == UNLOAD_ONE) {
		const float q[] = {fr.ex, fr.ey, fr.ez};
		FerryOrder(s, t, CMD_UNLOAD_UNIT, q, opts);
	} else {
		const float q[] = {fr.ex, fr.ey, fr.ez, p.dropRadius};
		FerryOrder(s, t, CMD_UNLOAD_UNITS, q, opts);
	}
}

bool LoadsOnto(const Command& c, int t) { return c.GetID() == CMD_LOAD_ONTO && c.GetNumParams() == 1 && static_cast<int>(c.GetParam(0)) == t; }
bool GuardsMarker(const Command& c, CO::UnitId marker) { return c.GetID() == CMD_GUARD && c.GetNumParams() == 1 && c.GetParam(0) == static_cast<float>(marker); }

// MO11: the rider's own orders, without the ones that bring it aboard
std::vector<CO::LaterOrder> OwnOrders(const CUnit& u, int t, CO::UnitId marker) {
	std::vector<CO::LaterOrder> own;
	for (const Command& c : u.commandAI->commandQue) {
		if (c.IsInternalOrder() || LoadsOnto(c, t) || GuardsMarker(c, marker)) continue;
		CO::LaterOrder o;
		o.command = c.GetID();
		o.options = c.GetOpts();
		for (unsigned i = 0; i < c.GetNumParams(); ++i) o.params.push_back(c.GetParam(i));
		own.push_back(std::move(o));
	}
	return own;
}

// MO11: a rider that is down goes on with its own orders. Called every step, outside the engine's set-down, which stops the unit
void GiveRiderOrders(CO::State& s) {
	if (s.riderOrders.empty()) return;
	::KT1::Pickup* pickup = ::KT1::Pickup::Find();
	const auto due = CO::TakeRiderOrders(s, [&](CO::UnitId r, CO::UnitId t) {
		const CUnit* u = U(r);
		if (u == nullptr || u->isDead) return false;
		if (u->GetTransporter() != nullptr) return u->GetTransporter()->id == t;
		const CCommandQueue& q = u->commandAI->commandQue;
		return (!q.empty() && LoadsOnto(q.front(), t)) || (pickup != nullptr && pickup->Loading(t, r));
	}, [](CO::UnitId r) { const CUnit* u = U(r); return u != nullptr && u->GetTransporter() != nullptr; });
	for (const CO::RiderOrders& k : due) {
		const CUnit* u = U(k.unit);
		if (u == nullptr || u->isDead) continue;
		for (const CO::LaterOrder& o : k.orders) Give(k.unit, o.command, o.params, o.options | SHIFT_KEY);
	}
}

// after the drop: back through the route points in reverse, then to the wait spot (PARITY: faf-re CUnitFerryTask)
void Return(CO::State& s, int t, const CO::FerryRoute& fr, const CO::FerryFacts& facts, const CO::FerryParams& p) {
	std::uint8_t opts = 0;
	for (size_t i = fr.via.size() / POINT; i-- > 0;) {
		FerryOrder(s, t, CMD_MOVE, std::span<const float>(fr.via.data() + i * POINT, POINT), opts);
		opts = SHIFT_KEY;
	}
	CO::FerryFacts last = facts;   // the wait spot on the side of the last route point
	if (fr.via.size() >= POINT) { last.x = fr.via[0]; last.z = fr.via[2]; }
	float wx = facts.markerX, wz = facts.markerZ;
	CO::WaitSpot(last, p, wx, wz);
	const float to[POINT] = {wx, CGround::GetHeightReal(wx, wz), wz};
	FerryOrder(s, t, CMD_MOVE, to, opts);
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
	if (marker == nullptr || marker->isDead || marker->team != tr->team) { EndFerry(t); return; }
	const float mx = marker->pos.x, my = marker->pos.y, mz = marker->pos.z;
	// UI-GAP-024 v4 R6/R7: only the units given the order to use the marker board; a guard of it never does
	std::vector<CO::UnitId> guarding;
	int32_t boarding = 0;
	::KT1::Pickup* pickup = ::KT1::Pickup::Find();
	std::erase_if(fr.riders, [&](CO::UnitId r) {
		const CUnit* u = U(r);
		if (u == nullptr || u->isDead || u->team != tr->team) return true;
		if (u->GetTransporter() != nullptr) return false;
		const CCommandQueue& rq = u->commandAI->commandQue;
		if (!rq.empty() && LoadsOnto(rq.front(), t)) { ++boarding; return false; }
		// UI-GAP-024 v6 R7: handed to the transport's pickup (sent straight to it, case I, or by a Load below): still boarding
		if (pickup != nullptr && pickup->Loading(t, r)) { ++boarding; return false; }
		const auto guard = CO::FindFerryGuard(rq, [&](const Command& c) { return GuardsMarker(c, fr.marker); }, [](const Command& c) { return c.IsInternalOrder(); });
		if (guard == CO::FerryGuard::Active) guarding.push_back(r);
		return guard == CO::FerryGuard::Missing;
	});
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
			case K::Load:   // UI-GAP-024 v4 R7: the unit walks to the stopped transport (its own load-onto order; GLUE's pickup)
			{
				if (const CUnit* rider = U(act.unit)) CO::KeepRiderOrders(s, act.unit, t, OwnOrders(*rider, t, fr.marker));   // MO11: the order aboard replaces its queue
				const float onto[] = {static_cast<float>(t)};
				Give(act.unit, CMD_LOAD_ONTO, onto, 0);
				break;
			}
			case K::NoteRefused: Cargo::NoteRefused(t, act.count, false, f); break;
			case K::Unload: Unload(s, t, fr, static_cast<size_t>(act.count), p, act.queued ? std::span<const float>(fr.via) : std::span<const float>{}); break;
			case K::Return: Return(s, t, fr, facts, p); break;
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

// UI-GAP-024 v6 R7 (PARITY:G0-TRANSPORT-LOAD r6, baked ord_pickup_roster, T1-AIR-TRANS-A, every transport): the ferry times.
// Read once per data set (a file of the game, the same on every client); missing, the config's values stay
struct FerryTimes {
	bool read = false, design = false;
	float boardStart = -1, boardDone = -1, lift = -1;   // seconds; -1: not in the roster
};
const FerryTimes& Times() {
	static FerryTimes t;
	const bool design = MatchFacts::Design();
	if (t.read && t.design == design) return t;
	t = FerryTimes{};
	t.read = true;
	t.design = design;
	if (design) return t;
	if (const auto roster = MatchFacts::Table("gamedata/ord_pickup_roster")) {
		const Data::Node* row = MatchFacts::At(&*roster, "T1-AIR-TRANS-A");
		t.boardStart = MatchFacts::Number(row, "ferry_board_start", -1);
		t.boardDone = MatchFacts::Number(row, "ferry_board_done", -1);
		t.lift = MatchFacts::Number(row, "ferry_lift_delay", -1);
	}
	return t;
}

} // namespace

// Lua: for u, at in SortedPairs(selfd) do if f >= at then selfd[u] = nil; DestroyUnit(u, true) (with its explosion)
void RunSelfDestructs(const SimContext& c) {
	CO::State* s = State();
	if (s == nullptr || c.check) return;
	CO::KillDueSelfDestructs(*s, c.frame, [&c](CO::UnitId u) { return c.ids.Contains(u); }, [&c](CO::UnitId u) {
		CUnit* unit = unitHandler.GetUnit(u);
		if (unit != nullptr && !unit->isDead)
			c.Write([unit]() {
				if (!Damage::KillInAir(unit->id)) unit->ForcedKillUnit(nullptr, true, false, -CSolidObject::DAMAGE_KILLED_LUA);
			});
	});
}

// Lua: if f % H.Every(0.5) == 0 then for t, fr in SortedPairs(ferries) do Ferry(t, fr) or EndFerry(t)
void RunFerries(const SimContext& c) {
	CO::State* s = State();
	if (s == nullptr || c.check) return;
	GiveRiderOrders(*s);
	CO::FerryParams p = CO::MakeFerryParams(Config());
	if (c.frame % p.period != 0) return;
	if (Times().lift >= 0) p.leaveDelay = Times().lift * static_cast<float>(Core::Rate::StepsPerSecond());   // ferry_lift_delay, as MakeFerryParams scales leave_delay_s
	const std::vector<int32_t> ids(s->ferryUnits.Ids().begin(), s->ferryUnits.Ids().end());
	for (const int32_t t : ids) {
		if (!c.ids.Contains(t)) continue;
		const auto slot = s->SlotOf(t);
		if (unitHandler.GetUnit(t) == nullptr || slot == Core::DenseIndex::NONE || !s->ferry[slot].active) { EndFerry(t); continue; }
		Ferry(*s, t, s->ferry[slot], c.frame, p);
	}
}

// a further ferry order while the transport is on its way out (Core EditFerryTrip); its queue is this trip's own orders
void ExtendFerryTrip(int transport) {
	CO::State* s = State();
	const CUnit* tr = U(transport);
	if (s == nullptr || tr == nullptr) return;
	const auto slot = s->SlotOf(transport);
	if (slot == Core::DenseIndex::NONE || !s->ferry[slot].active) return;
	const CO::FerryRoute& fr = s->ferry[slot];
	const auto Unloads = [](const Command& c) { return c.GetID() == CMD_UNLOAD_UNIT || c.GetID() == CMD_UNLOAD_UNITS; };
	std::vector<float> moves, drop;
	const CCommandQueue& q = tr->commandAI->commandQue;
	for (const Command& c : q) {
		const bool unload = Unloads(c);
		if (!unload && (c.GetID() != CMD_MOVE || c.IsInternalOrder())) continue;
		const float3 at = c.GetPos(0);
		std::vector<float>& into = unload ? drop : moves;
		into.insert(into.end(), {at.x, at.y, at.z});
		if (unload) break;
	}
	const float end[] = {fr.ex, fr.ey, fr.ez};
	const CO::FerryTripEdit edit = CO::EditFerryTrip(fr.onTrip, !q.empty() && Unloads(q.front()), moves, drop, end);
	if (edit.change) Unload(*s, transport, fr, tr->transportedUnits.size(), CO::MakeFerryParams(Config()), edit.points);
}

namespace {

constexpr int UNLOAD_CLIENT_ORDER = 19992;   // DESIGN: beside Orders' UnitCmdDone client (19990)
constexpr const char* SYSTEM = "Orders";

// Lua gadget:UnitUnloaded: a trip unit is stopped as it is set down (on mode; check writes nothing)
class UnloadClient final : public CEventClient {
public:
	UnloadClient() : CEventClient("[KT1OrdersFerry]", UNLOAD_CLIENT_ORDER, true) {}
	bool WantsEvent(const std::string& name) override {
		return name == "UnitUnloaded" || name == "UnitGiven" || name == "UnitDestroyed";
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void UnitGiven(const CUnit* u, int, int) override { Leave(u); }
	void UnitDestroyed(const CUnit* u, const CUnit*, int) override { Leave(u); }
	void UnitUnloaded(const CUnit* u, const CUnit* t) override {
		CO::State* s = State();
		if (s == nullptr || u == nullptr || t == nullptr || Check::InCheck(SYSTEM)) return;
		const auto slot = s->SlotOf(t->id);
		if (slot == Core::DenseIndex::NONE || !CO::StopOnSetDown(s->ferry[slot], u->id)) return;
		// The completion pass must not stop this rider again after the player has issued another order.
		CO::RiderSetDown(*s, u->id, t->id, u->team == t->team ? OwnOrders(*u, t->id, s->ferry[slot].marker) : std::vector<CO::LaterOrder>{});
		CO::ForgetFerryUnit(*s, u->id);
		if (u->team == t->team) Give(u->id, CMD_STOP, {}, 0);
	}
private:
	static void Leave(const CUnit* u) {
		CO::State* s = State();
		if (s != nullptr && u != nullptr && !Check::InCheck(SYSTEM)) {
			CO::ForgetFerryUnit(*s, u->id);
			CO::KeepRiderOrders(*s, u->id, CO::NO_UNIT, {});
		}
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
	// ferry-routes f: a ferry transport speeds through its route points (Core/Move/Arrival.h)
	Core::Move::ferryingHook = [](int t) { return ::KT1::Orders::HasFerry(::KT1::Doors::Now(), t); };
}

} // namespace KT1::Orders::Internal
