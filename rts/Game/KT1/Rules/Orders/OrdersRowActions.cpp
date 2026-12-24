/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: what OrderRules' native rows do to Orders' state (LUA-FREE S11, S14; OrdersInternal.h): the fire state,
// the self-destruct countdown, the ferry route, the dive toggle, the reclaim record and the transport gates, as
// ord_orders.lua has them. State is written whenever system Orders holds it; the engine only when Check::MayWrite.
// The ferry order's acknowledgement (SendToUnsynced "order_ack") is the display event OrderAck; no native listener draws
// it yet. Not carried over: the no-blast mark on a removed marker (death_blast.lua; the marker has no death blast).

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "OrdersInternal.h"
#include "Game/KT1/Rules/OrderRules/OrderRulesAdapter.h"
#include "Game/KT1/Core/Orders/FerryEdit.h"
#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/OrderEvents.h"
#include "Game/KT1/Core/Orders/OrdersSave.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Core/Orders/QueueRules.h"
#include "Game/KT1/Core/SubDive/AutoSurface.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Rules/Pickup/PickupApi.h"
#include "Lua/LuaRulesParams.h"
#include "Map/Ground.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponTarget.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitLoader.h"
#include "System/SpringHash.h"

namespace KT1::Orders::Internal {

namespace CO = Core::Orders;

namespace {

constexpr const char* FERRY_MARKER = "ord_ferry_marker";   // DESIGN: the game's unit at a route's start
constexpr size_t END_X = 3, END_Y = 4, END_Z = 5;          // DESIGN: the route's end in a ferry order
constexpr size_t POINT_Z = 2;                              // DESIGN: a point order is x, y, z
constexpr char DIVE_KEY[] = "submerged";                   // DESIGN: the move type's member (engine fact)
constexpr char STAY_IN_WATER_KEY[] = "supcomStayInWater";   // DESIGN: the move type's member (engine fact, 03-120)

using Slot = Core::DenseIndex::Slot;

// the unit's slot in Orders' state, added when new; false: no state, or no such unit
bool Tracked(int unit, CO::State*& state, Slot& slot) {
	state = State();
	const CUnit* u = unitHandler.GetUnit(unit);
	if (state == nullptr || u == nullptr) return false;
	slot = state->Track(unit, u->unitDef->id);
	return true;
}

void SetParam(CSolidObject& object, const char* name, float value, int los = LuaRulesParams::RULESPARAMLOS_PRIVATE) {
	LuaRulesParams::Param& p = object.modParams[name];   // as Spring.SetUnitRulesParam writes them
	p.los = los;
	p.value.emplace<float>(value);
}

// the first parameter of the unit's button with this command id: what Spring.EditUnitCmdDesc changes
void SetButton(CUnit& u, int commandID, const std::string& first) {
	const auto& buttons = u.commandAI->GetPossibleCommands();
	for (size_t i = 0; i < buttons.size(); ++i) {
		if (buttons[i]->id != commandID || buttons[i]->params.empty()) continue;
		SCommandDescription changed = *buttons[i];
		changed.params[0] = first;
		u.commandAI->UpdateCommandDescription(i, std::move(changed));   // KT1 lint: allow direct-write callers ask MayWrite
		return;
	}
}

int EngineFire(CO::FireState state) {
	const CO::FireConfig& fire = Config().fire;
	if (state == CO::FireState::Hold) return fire.engine_hold;
	return (state == CO::FireState::Ground) ? fire.engine_ground : fire.engine_free;
}

void Countdown(int unit, CO::State& state, Slot slot, CO::Step at) {
	const bool cancelled = at == CO::NO_STEP && state.selfDestruct[slot] != CO::NO_STEP;
	state.selfDestruct[slot] = at;
	if (at == CO::NO_STEP) state.selfDestructUnits.Erase(unit);
	else state.selfDestructUnits.Insert(unit);
	CUnit* u = unitHandler.GetUnit(unit);
	if (u != nullptr && Check::MayWrite()) {
		SetParam(*u, "selfd_frame", (at == CO::NO_STEP) ? 0.0f : static_cast<float>(at));
		// PARITY:SELFD-TEXT the frame a countdown was cancelled: the drawn 'Cancelled' word fades from it
		if (cancelled) SetParam(*u, "selfd_cancel_frame", static_cast<float>(gs->frameNum));
	}
}

bool LaterAboard(const std::vector<CO::UnitId>& order, int transport, int cargo) {
	const auto at = std::find(order.begin(), order.end(), cargo);
	if (at == order.end()) return false;
	return std::any_of(at + 1, order.end(), [transport](CO::UnitId other) {
		const CUnit* u = unitHandler.GetUnit(other);
		return u != nullptr && u->GetTransporter() != nullptr && u->GetTransporter()->id == transport;
	});
}

// ORD-007 R2: the set-down point is too far from the point of a one-point unload order
bool OffDrop(const CUnit& transport, float x, float z, float accuracy) {
	const auto& queue = transport.commandAI->commandQue;
	if (queue.empty()) return false;
	const ::Command& c = queue.front();
	if (c.GetID() != CMD_UNLOAD_UNIT || c.GetNumParams() <= POINT_Z) return false;
	return CO::OffDropPoint(x, z, c.GetParam(0), c.GetParam(POINT_Z), accuracy);
}

} // namespace

void SetFireState(int unit, CO::FireState fire) {
	CO::State* state = nullptr;
	Slot slot{};
	const bool tracked = Tracked(unit, state, slot);
	if (tracked) state->fireState[slot] = static_cast<uint8_t>(fire);
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || !Check::MayWrite()) return;
	LuaRulesParams::Param& name = u->modParams["fire_state"];
	name.value.emplace<std::string>(CO::FireStateName(fire));
	const std::array<float, 1> value{static_cast<float>(EngineFire(fire))};
	if (tracked) state->settingFire = true;
	Give(unit, CMD_FIRE_STATE, value, INTERNAL_ORDER);
	if (tracked) state->settingFire = false;
	SetButton(*u, CO::CUSTOM_FIRE_STATE, std::to_string(static_cast<int>(fire)));
}

void NoteGiven(int unit, const ::Command& command) {
	CO::State* state = nullptr;
	Slot slot{};
	if (!Tracked(unit, state, slot)) return;
	std::array<float, CO::ISSUE_PARAMS> params{};
	const size_t n = std::min<size_t>(command.GetNumParams(), params.size());
	for (size_t i = 0; i < n; ++i) params[i] = command.GetParam(i);
	CO::RecordGiven(state->given[slot], KindOf(command.GetID()), std::span<const float>(params.data(), n),
		(command.GetOpts() & SHIFT_KEY) != 0);
	if (CO::EndsPendingJob(KindOf(command.GetID()), (command.GetOpts() & SHIFT_KEY) != 0)) state->pending[slot] = {};
}

void ToggleSelfDestruct(int unit, int frame, bool now) {
	CO::State* state = nullptr;
	Slot slot{};
	if (!Tracked(unit, state, slot)) return;
	const bool running = state->selfDestruct[slot] != CO::NO_STEP;
	// REQ ORD-010 v7 R4: a unit whose data sets the instant self-destruct flag (customParams ord_selfdestruct_instant) dies at
	// once: its countdown is due this frame (the countdown state is saved as for any other)
	const CUnit* u = unitHandler.GetUnit(unit);
	const bool instant = u != nullptr && [&] {
		const auto it = u->unitDef->customParams.find("ord_selfdestruct_instant");
		return it != u->unitDef->customParams.end() && it->second == "1";
	}();
	// REQ ORD-010 v10 R4: kill-selected (now) kills at once, also a unit already counting down
	if (now || u == nullptr) {
		Countdown(unit, *state, slot, CO::SelfDestructNext(running ? state->selfDestruct[slot] : CO::NO_STEP, frame,
			Config().selfdestruct_delay_s, instant, now));
		return;
	}
	// REQ ORD-010 v11 R4: one order of a selection with any unit counting down only cancels those
	for (const auto& [v, at]: CO::SelfDestructToggle(state->selfDestructBatch, unit, u->team,
			running ? state->selfDestruct[slot] : CO::NO_STEP, frame, Config().selfdestruct_delay_s, instant)) {
		CO::State* vs = nullptr;
		Slot vslot{};
		if (Tracked(v, vs, vslot)) Countdown(v, *vs, vslot, at);
	}
}

void CancelSelfDestruct(int unit) {
	CO::State* state = nullptr;
	Slot slot{};
	if (Tracked(unit, state, slot) && state->selfDestruct[slot] != CO::NO_STEP) Countdown(unit, *state, slot, CO::NO_STEP);
}

// the marker of a new route, or null at the team's unit limit
CUnit* MakeFerryMarker(const float3& pos, int team) {
	const UnitDef* def = unitDefHandler->GetUnitDefByName(FERRY_MARKER);
	if (def == nullptr || !unitHandler.CanBuildUnit(def, team) || !Check::MayWrite()) return nullptr;
	UnitLoadParams params;
	params.unitDef = def;
	params.builder = nullptr;
	params.pos = pos;
	params.speed = ZeroVector;
	params.unitID = -1;
	params.teamID = team;
	params.facing = 0;   // DESIGN: south
	params.beingBuilt = false;
	params.flattenGround = true;
	return unitLoader->LoadUnit(params);   // KT1 lint: allow direct-write MayWrite is asked above
}

void PublishFerry(int marker, int transport) {
	const CO::State* state = State();
	CUnit* m = unitHandler.GetUnit(marker);
	if (state == nullptr || m == nullptr || !Check::MayWrite()) return;
	const CO::UnitId first = CO::FirstFerry(*state, marker);
	if (first == CO::NO_UNIT) return;
	const CO::FerryRoute& r = state->ferry[state->SlotOf(first)];
	constexpr int ALLIED = LuaRulesParams::RULESPARAMLOS_ALLIED;
	if (transport >= 0) SetParam(*m, "ferry_transport", static_cast<float>(transport), ALLIED);
	// MO11: where the beacon's order is; the beacon goes there between two legs
	const auto move = std::ranges::find(state->ferryMoves, marker, &CO::FerryMove::marker);
	SetParam(*m, "ferry_bx", move != state->ferryMoves.end() ? move->x : m->pos.x, ALLIED);
	SetParam(*m, "ferry_bz", move != state->ferryMoves.end() ? move->z : m->pos.z, ALLIED);
	SetParam(*m, "ferry_single", r.single ? 1.0f : 0.0f, ALLIED);   // the beacon is its only point: ferry_ex, ferry_ez are its place
	SetParam(*m, "ferry_ex", r.ex, ALLIED);
	SetParam(*m, "ferry_ez", r.ez, ALLIED);
	const size_t n = r.via.size() / CO::FERRY_POINT;
	SetParam(*m, "ferry_n", static_cast<float>(n), ALLIED);
	for (size_t i = 0; i < n; ++i) {
		const std::string at = "ferry_" + std::to_string(i + 1);
		SetParam(*m, (at + "_x").c_str(), r.via[i * CO::FERRY_POINT], ALLIED);
		SetParam(*m, (at + "_z").c_str(), r.via[i * CO::FERRY_POINT + POINT_Z], ALLIED);
	}
}

void SetFerryRoute(int transport, std::span<const float> params, int team, int) {
	CO::State* state = nullptr;
	Slot slot{};
	if (params.size() < CO::FERRY_PARAMS || !Tracked(transport, state, slot)) return;
	const float3 start(params[0], CGround::GetHeightReal(params[0], params[POINT_Z], true), params[POINT_Z]);
	CUnit* marker = state->ferry[slot].active ? unitHandler.GetUnit(state->ferry[slot].marker) : nullptr;
	// REQ UI-GAP-024 v3 R5: a further ferry order adds a route point but leaves the marker where the first order put it
	const bool editing = marker != nullptr && !marker->isDead && marker->team == team;
	if (!editing) {
		EndFerry(transport);
		marker = MakeFerryMarker(start, team);
	}
	if (marker == nullptr) return;
	state->ferry[slot].active = true;
	state->ferry[slot].marker = marker->id;
	state->ferryUnits.Insert(transport);
	CO::SetFerryDestination(*state, marker->id, params[END_X], params[END_Y], params[END_Z], editing);
	// UI-153 v6 R6: the order is carried out here, so the engine reports no UnitCommand
	DisplayEvents::Send(CO::OrderAck{transport, CO::CUSTOM_FERRY, params[0], params[1], params[POINT_Z], team});
	if (!Check::MayWrite()) return;
	PublishFerry(marker->id, transport);
	if (editing) {   // the boarding queue stays as it is; a trip under way goes on, by way of the old end
		if (state->ferry[slot].onTrip) ExtendFerryTrip(transport);
		return;
	}
	state->givingFerryOrder = true;
	Give(transport, CMD_STOP, {}, 0);
	state->givingFerryOrder = false;
}

bool JoinFerry(int transport, int marker) {
	CO::State* state = nullptr;
	Slot slot{};
	if (marker < 0 || !Tracked(transport, state, slot)) return false;
	if (state->ferry[slot].active && state->ferry[slot].marker == marker) return true;
	const CO::UnitId source = CO::FirstFerry(*state, marker);
	if (source == CO::NO_UNIT) return false;
	if (state->ferry[slot].active) EndFerry(transport);
	CO::JoinRoute(state->ferry[slot], state->ferry[state->SlotOf(source)]);
	state->ferryUnits.Insert(transport);
	if (!Check::MayWrite()) return true;
	state->givingFerryOrder = true;
	Give(transport, CMD_STOP, {}, 0);
	state->givingFerryOrder = false;
	return true;
}

void EndFerryHelpers(int transport) {
	CO::State* state = State();
	if (state == nullptr) return;
	// MO11 (PARITY:faf-re unit/CUnitCommand.cpp:1539-1541, CUnitFerryTask.cpp:963-969): the beacon goes with the first transport's order,
	// and a helper ends with the beacon. It flies the leg it is on to its end and keeps what it carries
	for (const CO::UnitId t : CO::HelpersEnded(*state, transport)) {
		CO::FerryRoute& route = state->ferry[state->SlotOf(t)];
		const bool onTrip = route.onTrip;
		const std::vector<CO::FerryHeld> held = std::move(route.held);
		route = CO::FerryRoute{};
		state->ferryUnits.Erase(t);
		const CUnit* h = unitHandler.GetUnit(t);
		if (h == nullptr || h->isDead || !Check::MayWrite()) continue;
		if (onTrip && h->commandAI->commandQue.size() >= 2) {
			const Command front = h->commandAI->commandQue.front();
			if (front.GetID() == CMD_MOVE && !front.IsInternalOrder()) {
				const float3 to = front.GetPos(0);
				const float leg[] = {to.x, to.y, to.z};
				state->givingFerryOrder = true;
				Give(t, CMD_MOVE, leg, 0);
				state->givingFerryOrder = false;
			}
		}
		PickupApi::HeldLoads(t, held, true);   // UI-GAP-024 v6 R8: its ferry order has ended, so what waited behind it is next
	}
}

void EndFerry(int transport) {
	CO::State* state = State();
	if (state == nullptr) return;
	const Slot slot = state->SlotOf(transport);
	state->ferryUnits.Erase(transport);
	if (slot == Core::DenseIndex::NONE || !state->ferry[slot].active) return;
	CUnit* marker = unitHandler.GetUnit(state->ferry[slot].marker);
	const CO::UnitId markerId = state->ferry[slot].marker;
	EndFerryHelpers(transport);
	const std::vector<CO::FerryHeld> held = std::move(state->ferry[slot].held);
	state->ferry[slot] = CO::FerryRoute{};
	if (!held.empty() && Check::MayWrite()) PickupApi::HeldLoads(transport, held, false);   // UI-GAP-024 v6 R8: the new order replaced them too
	// port 11-079: when a helper leaves, the beacon stays
	const CO::UnitId remaining = CO::FirstFerry(*state, markerId);
	if (remaining != CO::NO_UNIT) {
		if (marker != nullptr && !marker->isDead && Check::MayWrite())
			SetParam(*marker, "ferry_transport", static_cast<float>(remaining), LuaRulesParams::RULESPARAMLOS_ALLIED);
		return;
	}
	// removed, not destroyed: no wreck
	if (marker != nullptr && !marker->isDead && Check::MayWrite())
		marker->ForcedKillUnit(nullptr, false, true, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write MayWrite is asked
}

void SetDive(int unit, bool submerged) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || !Check::MayWrite()) return;
	bool value = submerged;
	// as Spring.MoveCtrl.SetGroundMoveTypeData
	u->moveType->SetMemberValue(spring::LiteHash(DIVE_KEY, sizeof(DIVE_KEY) - 1, 0), &value);   // KT1 lint: allow direct-write MayWrite is asked above
	// the move type ignores the order mid-transition (03-084): the button shows the order it actually holds
	const auto* sub = dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
	SetButton(*u, CO::CUSTOM_DIVE, (sub != nullptr ? sub->IsSubmergedOrdered() : submerged) ? "1" : "0");
}

namespace {
// Derived only. CREG saves the current mode with the unit's command descriptions.
std::optional<std::set<int>> surfaceUnits;

std::optional<bool> SurfaceMode(const CUnit* u) {
	if (u == nullptr || u->isDead || u->commandAI == nullptr) return std::nullopt;
	return Core::SubDive::SavedSurfaceMode(u->commandAI->GetPossibleCommands(), CO::CUSTOM_AUTO_SURFACE);
}
}

void ResetAutoSurface() { surfaceUnits.reset(); }

void SetAutoSurface(int unit, bool on) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (!Check::MayWrite() || !SurfaceMode(u).has_value()) return;
	if (surfaceUnits) surfaceUnits->insert(unit);
	SetButton(*u, CO::CUSTOM_AUTO_SURFACE, on ? "1" : "0");
}

bool AutoSurface(int unit) {
	return SurfaceMode(unitHandler.GetUnit(unit)).value_or(false);
}

void StepAutoSurface() {
	if (!surfaceUnits) {
		surfaceUnits.emplace();
		for (const CUnit* u : unitHandler.GetActiveUnits())
			if (SurfaceMode(u).has_value()) surfaceUnits->insert(u->id);
	}
	auto& units = *surfaceUnits;
	for (auto it = units.begin(); it != units.end();) {
		CUnit* u = unitHandler.GetUnit(*it);
		const auto* mt = u != nullptr ? dynamic_cast<const CSupComGroundMoveType*>(u->moveType) : nullptr;
		if (mt == nullptr || !mt->IsSubmarine() || u->isDead) { it = units.erase(it); continue; }
		// port 13-006: surface to attack a unit no weapon can engage from below (not when idle, as the original)
		Core::SubDive::SurfaceAsk ask;
		ask.submerged = mt->IsSubmergedOrdered();
		const CUnit* target = nullptr;
		unsigned int tag = 0;
		if (u->commandAI != nullptr && !u->commandAI->commandQue.empty()) {
			const Command& c = u->commandAI->commandQue.front();
			if (c.GetID() == CMD_ATTACK && c.GetNumParams() == 1) {
				target = unitHandler.GetUnit(static_cast<int>(c.GetParam(0)));
				tag = c.GetTag();
			}
		}
		ask.attacking = target != nullptr && !target->isDead;
		if (ask.submerged && ask.attacking) {
			const auto mode = SurfaceMode(u);
			if (!mode.has_value()) { it = units.erase(it); continue; }
			ask.modeOn = *mode;
			const SWeaponTarget trg(target, true);
			for (const CWeapon* w : u->weapons) if (w->TestTarget(target->pos, trg)) { ask.weaponCanHit = true; break; }
		}
		if (Core::SubDive::SurfacesToAttack(ask)) SetDive(*it, false);
		else if (Core::SubDive::DropsAttack(ask)) {
			const std::array<float, 1> remove{static_cast<float>(tag)};
			Give(*it, CMD_REMOVE, remove, 0);
		}
		++it;
	}
}

void SetStayInWater(int unit, bool stayInWater) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || !Check::MayWrite()) return;
	bool value = stayInWater;
	// as Spring.MoveCtrl.SetGroundMoveTypeData; the button follows only when the move type accepted
	// (it refuses a unit that is not stay-in-water capable, and its state then does not move)
	const bool accepted = u->moveType->SetMemberValue(
		spring::LiteHash(STAY_IN_WATER_KEY, sizeof(STAY_IN_WATER_KEY) - 1, 0), &value);   // KT1 lint: allow direct-write MayWrite is asked above
	if (accepted)
		SetButton(*u, CO::CUSTOM_STAY_IN_WATER, stayInWater ? "1" : "0");
}

void NoteLivingReclaim(int builder, int target) {
	CO::State* state = nullptr;
	Slot slot{};
	if (!Tracked(builder, state, slot)) return;
	state->livingReclaim[slot] = target;
	state->reclaimUnits.Insert(builder);
}

namespace {

// by unit def id; absent: the def has orders.json's values
std::vector<std::pair<bool, CO::TransportTimes>>& Handed() {
	static std::vector<std::pair<bool, CO::TransportTimes>> handed;
	return handed;
}

CO::TransportTimes TimesOf(const CUnit& transport, const CO::DefFacts& facts) {
	const size_t def = static_cast<size_t>(transport.unitDef->id);
	if (def >= Handed().size() || !Handed()[def].first) return CO::TimesFor(Config(), facts);
	CO::TransportTimes times = Handed()[def].second;
	CO::SetDownTogether(times, facts);
	return times;
}

} // namespace

void HandTransportTimes(int unitDefId, const CO::TransportTimes& times) {
	if (unitDefId < 0) return;
	if (static_cast<size_t>(unitDefId) >= Handed().size()) Handed().resize(unitDefId + 1);
	Handed()[unitDefId] = {true, times};
}

void ForgetTransportTimes() { Handed().clear(); }

void SaveTransportTimes(CO::RuleSave& out) {
	out.transport.clear();
	for (const auto& [handed, times] : Handed()) out.transport.push_back({handed, times});
}

// LoadRule kept the list within the defs
void LoadTransportTimes(const CO::RuleSave& in) {
	Handed().clear();
	for (const CO::TransportHand& t : in.transport) Handed().emplace_back(t.handed, t.times);
}

namespace {
// a load of another unit still queued for this trip
bool MoreLoads(const CUnit& transport, int cargo) {
	for (const Command& c : transport.commandAI->commandQue) {
		if (c.GetID() == CMD_UNLOAD_UNITS || c.GetID() == CMD_UNLOAD_UNIT) return false;
		if ((c.GetID() == CMD_LOAD_UNITS || c.GetID() == CO::CUSTOM_PICKUP) && c.GetNumParams() == 1 && static_cast<int>(c.GetParam(0)) != cargo) return true;
	}
	return false;
}
} // namespace

bool AskTransportLoad(const CUnit& transport, const CUnit& cargo, bool engineAllows, int frame) {
	CO::State* state = nullptr;
	Slot slot{};
	if (!Tracked(transport.id, state, slot)) return engineAllows;
	const CO::DefFacts& facts = Defs()[transport.unitDef->id];
	// a transport with a load height waits until the engine says it is docked (MOV-015-A)
	if (!engineAllows && facts.Has(CO::DefFlag::AirLoadHeight)) {
		state->loading[slot] = CO::GateClock{};
		return false;
	}
	const CO::TransportParams p = CO::MakeTransportParams(Config());
	const CO::TransportTimes times = TimesOf(transport, facts);
	// UI-GAP-024 v6 R7 (case H, ferry_board_done): a ferry route's riders board together, not one load_time each: the
	// load time runs from the pickup order (given when the transport stopped), as an unload-all transport's does, and that
	// clock stays for the riders after the first, so each that has waited it out loads as it arrives
	const bool ferry = state->ferry[slot].active;
	const CO::Step start = CO::OrderStart(state->orderClock[slot], CO::ClockKind::Load, frame, ferry || facts.Has(CO::DefFlag::UnloadAll));
	if (!CO::AskLoad(state->loading[slot], cargo.id, frame, start, times.loadS, p)) return false;
	// MO10: the clock stays for the rest of the load, so a rider after the first waits no load time of its own
	if (!ferry && !MoreLoads(transport, cargo.id)) state->orderClock[slot] = CO::OrderClock{};
	return true;
}

bool AskTransportUnload(const CUnit& transport, const CUnit& cargo, float x, float z, bool engineAllows, int frame) {
	CO::State* state = nullptr;
	Slot slot{};
	if (!Tracked(transport.id, state, slot)) return engineAllows;
	const CO::DefFacts& facts = Defs()[transport.unitDef->id];
	if (!engineAllows && facts.Has(CO::DefFlag::AirLoadHeight)) {
		state->unloading[slot] = CO::GateClock{};
		return false;
	}
	const CO::TransportParams p = CO::MakeTransportParams(Config());
	if (p.reverseOrder && LaterAboard(state->loadOrder[slot], transport.id, cargo.id)) {
		if (CO::Holding(state->reverseHold[slot], frame, p.reverseHold, p)) return false;
	} else {
		state->reverseHold[slot] = CO::HoldClock{};
	}
	const CO::TransportTimes times = TimesOf(transport, facts);
	if (OffDrop(transport, x, z, times.dropAccuracy)) {
		if (CO::Holding(state->dropHold[slot], frame, p.dropHold, p)) {
			state->unloading[slot] = CO::GateClock{};   // the set-down clock starts on the point
			return false;
		}
	} else {
		state->dropHold[slot] = CO::HoldClock{};
	}
	const CO::Step start = CO::OrderStart(state->orderClock[slot], CO::ClockKind::Unload, frame, facts.Has(CO::DefFlag::UnloadAll));
	if (!CO::AskUnload(state->unloading[slot], cargo.id, frame, start, times.unloadS, times.intervalS, p)) return false;
	if (times.intervalS < 0) state->orderClock[slot] = CO::OrderClock{};
	return true;
}

} // namespace KT1::Orders::Internal
