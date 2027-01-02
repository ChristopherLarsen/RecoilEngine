/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: transports and carriers, as spc_cargo.lua has them.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/AbortNav/AbortNavState.h"
#include "Game/KT1/Core/Carry/Attachment.h"
#include "Game/KT1/Core/Carry/LaunchPose.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Exp/ExpRule.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/SelectedUnitsHandler.h"   // KT1 lint: allow sim-draw-include as Spring.SetUnitNoSelect: a stored unit leaves the selection; nothing is read back
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/HoverAirMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"

namespace KT1 {

namespace CC = Core::Cargo;
namespace CY = Core::Carry;
using namespace CarryWorld;

namespace {
constexpr float DOCK_REACH = 10;          // PLACEHOLDER (ORD-007 R1 "from nearby"; spc_cargo.lua), map units
constexpr float AIR_REACH = 20;           // PLACEHOLDER (Q55; spc_cargo.lua), map units
constexpr float ORBIT_MARGIN = 2;         // DESIGN (map units of clearance; spc_cargo.lua)
constexpr float ORBIT_SHARE = 0.85f;      // DESIGN (of the storing reach; spc_cargo.lua)
constexpr float UNLOAD_REACH = 6;         // DESIGN (map units; spc_cargo.lua PaceUnloads)
constexpr float NOTE_JOIN_S = 2;          // PLACEHOLDER (spc_cargo.lua NOTE_JOIN), seconds
constexpr float LOOK_S = 0.5f;            // DESIGN (spc_cargo.lua H.Every(0.5))
constexpr float FLIGHT_HEIGHT = 4;        // DESIGN (elmos, the height the fuel rules use; spc_cargo.lua)
constexpr float EPS_FRAME = 1e-6f;        // DESIGN (spc_cargo.lua)
constexpr int32_t UNLOAD_RINGS = 3;       // DESIGN (rings of footprint cells searched for a free spot; port 13-084)

void SetBlocking(CUnit& u, bool on) {     // Spring.SetUnitBlocking(u, on, on, on)
	if (on) u.SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	else u.ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	if (on) u.Block();
	else u.UnBlock();
	u.UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, on);
}

void SetHidden(CUnit& u, bool on) {
	u.kt1Stored = on;   // DS-000013: storage switches the aircraft's intel and upkeep off until it leaves (Store: only some carriers)
	u.noDraw = on;
	u.noSelect = on;
	if (on && selectedUnitsHandler.selectedUnits.find(u.id) != selectedUnitsHandler.selectedUnits.end()) selectedUnitsHandler.RemoveUnit(&u);
	u.SetNeutral(on);
	SetBlocking(u, !on);
}

void Show(int32_t a) {
	CUnit* u = Unit(a);
	if (u == nullptr) return;
	SetHidden(*u, false);
	u->allowUseWeapons = true;   // recheck 02-093
	u->DisableScriptMoveType();
}

float Sq(float x) { return x * x; }
// DS-000124: the shown aircraft at the launch point, already flying ahead at its top speed
void Fling(const CUnit& carrier, CUnit& u) {
	const float3 f = GetVectorFromHeading(carrier.heading);
	// DESIGN: the front of the carrier's footprint, at half its height; our models name no launch piece
	const CY::LaunchPose p = CY::LaunchFrom(carrier.pos.x, carrier.pos.z, f.x, f.z,
		static_cast<float>(carrier.unitDef->zsize * SQUARE_SIZE) * 0.5f, u.moveType->GetMaxSpeed());
	const float maxX = static_cast<float>(mapDims.mapx * SQUARE_SIZE - 1), maxZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE - 1);
	u.ForcedMove(float3(std::clamp(p.x, 0.0f, maxX), carrier.midPos.y, std::clamp(p.z, 0.0f, maxZ)));
	u.SetHeading(carrier.heading, false, false, 0.0f);
	if (auto* m = dynamic_cast<CSupComAirMoveType*>(u.moveType)) m->LaunchAt();
	u.SetVelocityAndSpeed(float3(p.vx, 0.0f, p.vz));
	if (u.commandAI->commandQue.empty()) {   // no order of its own: it still flies clear of the deck
		const float x = std::clamp(p.gx, 0.0f, maxX), z = std::clamp(p.gz, 0.0f, maxZ);
		Order(u, CMD_MOVE, {x, CGround::GetHeightReal(x, z), z});
	}
}
// port 13-084: set an unloaded unit down on free, passable ground near the transport (the original searches for room around
// the transport, then the nearest valid spot). The engine must see the rider still attached to check its terrain.
std::optional<float3> LandingSpot(const Core::Carry::State& state, const CUnit& c, const CUnit& by) {
	const float cell = std::max(c.radius * 2, static_cast<float>(SQUARE_SIZE));
	for (const CC::Cell& o : CC::UnloadSpots(UNLOAD_RINGS)) {
		const float x = std::clamp(by.pos.x + o.x * cell, 0.0f, static_cast<float>(mapDims.mapx * SQUARE_SIZE - 1));
		const float z = std::clamp(by.pos.z + o.z * cell, 0.0f, static_cast<float>(mapDims.mapy * SQUARE_SIZE - 1));
		float3 p(x, CGround::GetHeightReal(x, z), z);
		if (c.moveDef != nullptr && CMoveMath::GetPosSpeedMod(*c.moveDef, p) <= 0) continue;
		float contact = 0;
		if (!by.CanLoadUnloadAtPos(p, &c, &contact)) continue;
		p.y = contact - c.height;
		QuadFieldQuery qf;
		quadField.GetUnitsExact(qf, p, c.radius);
		bool taken = false;
		for (const CUnit* u : *qf.units) if (u != &c && u != &by && !state.Hidden(u->id) && !Fakes::Is(u)) { taken = true; break; }
		if (taken) continue;
		return p;
	}
	return std::nullopt;
}

bool UnloadsAt(const Command& c) { return (c.GetID() == CMD_UNLOAD_UNIT || c.GetID() == CMD_UNLOAD_UNITS); }

// 03-106: paced transports bypass MobileCAI's docking check. Do not count
// a flyover as arrival or start the release clock while still descending.
bool AtUnloadPoint(const CUnit& u, const Command& order, float reach) {
	if (u.IsStunned() || u.GetTransporter() != nullptr) return false;
	const float3 point = order.GetPos(0);
	const float d2 = u.pos.SqDistance2D(point);
	if (d2 > Sq(reach)) return false;
	const auto* air = dynamic_cast<const CSupComAirMoveType*>(u.moveType);
	if (air == nullptr || !air->HoldsLoadHeight()) return true;
	const float ground = CGround::GetHeightAboveWater(u.pos);
	const float hover = air->TransportHeight(u.pos, ground) - ground;
	const float distance = std::sqrt(d2);
	return Core::AbortNav::TransportMayDrop({}, u.speed.Length2D(), distance, distance, u.pos.y - ground, hover);
}
} // namespace

CC::Transport Carry::View(const CUnit& t) const {
	const Def& d = state.Of(t.unitDef->id);
	CC::Transport v;
	v.hasSlots = d.hasSlots;
	v.slots = d.slots;
	v.capacity = t.unitDef->transportCapacity;
	if (d.hasSlots) v.aboard = state.Aboard(t.id);
	else v.aboard.assign(t.transportedUnits.size(), CC::NO_SIZE);
	return v;
}

namespace {
bool Param1(const UnitDef& ud, const char* key) {
	const auto it = ud.customParams.find(key);
	return it != ud.customParams.end() && (it->second == "1" || it->second == "true");
}
}

// port 13-091: a command unit boards only a transport flagged to carry one (spc_carries_command)
bool Carry::CommandBarred(const UnitDef& t, const UnitDef& c) {
	return Param1(c, "command_unit") && !Param1(t, "spc_carries_command");
}
bool Carry::CommandBarred(const CUnit& t, const CUnit& c) const { return CommandBarred(*t.unitDef, *c.unitDef); }

// test only (mod option kt1_portleavestest): every transport def bars a command unit unless flagged spc_carries_command,
// and bars no other cargo (13-091)
void Carry::GameFrame(int frame) {
	if (portLeavesDone || frame <= 0 || gs->frameNum <= 0) return;
	portLeavesDone = true;
	if (!PortLeaves::Wanted("13-091")) return;
	const auto& defs = unitDefHandler->GetUnitDefsVec();
	const UnitDef* command = nullptr;
	const UnitDef* plain = nullptr;
	for (const UnitDef& d : defs) {
		if (d.id <= 0) continue;
		if (Param1(d, "command_unit")) { if (command == nullptr) command = &d; }
		else if (plain == nullptr && !d.IsTransportUnit()) plain = &d;
	}
	int flagged = 0, barring = 0;
	bool ok = command != nullptr && plain != nullptr;
	for (const UnitDef& t : defs) {
		if (!ok) break;
		if (t.id <= 0 || !t.IsTransportUnit()) continue;
		const bool carries = Param1(t, "spc_carries_command");
		ok = CommandBarred(t, *command) == !carries && !CommandBarred(t, *plain);
		(carries ? flagged : barring) += 1;
	}
	ok = ok && flagged > 0;
	LOG("[PL13] 13-091 command transport bar %s (%d carry a command unit, %d bar it)", ok ? "ok" : "FAIL", flagged, barring);
}

bool Carry::FitsCargo(const CUnit& t, const CUnit& c) const {
	if (CommandBarred(t, c)) return false;
	if (!state.Of(t.unitDef->id).hasSlots) return true;
	return CC::Place(View(t), state.Of(c.unitDef->id).size, CC::Room{}, state.room) != CC::NO_SIZE;
}

void Carry::SelectLoad(int32_t t, const std::vector<int32_t>& cands, std::vector<int32_t>& taken, std::vector<int32_t>& left) const {
	const CUnit* u = Unit(t);
	if (u == nullptr) { left = cands; return; }
	std::vector<int32_t> sizes, ti, li;
	for (const int32_t c : cands) {
		const CUnit* x = Unit(c);
		sizes.push_back(x != nullptr && !CommandBarred(*u, *x) ? state.Of(x->unitDef->id).size : CC::NO_SIZE);
	}
	CC::SelectLoad(View(*u), sizes, state.room, ti, li);
	for (const int32_t i : ti) taken.push_back(cands[static_cast<size_t>(i)]);
	for (const int32_t i : li) left.push_back(cands[static_cast<size_t>(i)]);
}

bool Carry::Full(const CUnit& t) const { return CC::Full(View(t), state.room); }

void Carry::Publish(const CUnit& t) {
	if (!state.Of(t.unitDef->id).hasSlots) return;
	const CC::Room used = CC::Used(View(t), state.room);
	static constexpr const char* NAMES[] = {"cargo_used_s", "cargo_used_m", "cargo_used_l"};
	CUnit& u = *Unit(t.id);
	for (size_t k = 0; k < used.size(); ++k) Param(u, NAMES[k], used[k], true);
}

void Carry::NoteRefused(int32_t t, int32_t n, bool add) {
	CUnit* u = Unit(t);
	if (n <= 0 || u == nullptr) return;
	const int32_t f = gs->GetLuaSimFrame();
	const auto prev = state.notes.find(t);
	if (add && prev != state.notes.end() && static_cast<float>(f - prev->second.frame) <= NOTE_JOIN_S * static_cast<float>(FPS)) n += prev->second.n;
	state.notes[t] = {n, f};
	Param(*u, "cargo_refused_n", static_cast<float>(n), true);
	Param(*u, "cargo_refused_f", static_cast<float>(f), true);
}

float Carry::CargoFactorOf(int32_t a) const {
	const auto it = state.cargoFactor.find(a);
	return it == state.cargoFactor.end() ? 1.0f : it->second;
}

// the transport's speeds from scratch: base (one saved pair) x the empty-tank factor x the cargo factor (CarryAir.cpp has the tank's side)
void Carry::ApplyCargoSpeed(int32_t t) {
	const CUnit* u = Unit(t);
	if (u == nullptr) return;
	float sum = 0;
	const auto seq = state.loadSeq.find(t);
	if (seq != state.loadSeq.end())
		for (const int32_t c : seq->second) {
			const CUnit* cargo = Unit(c);
			if (cargo != nullptr) sum += std::max(0.0f, state.Of(cargo->unitDef->id).transportReduction);
		}
	const std::array<float, 2> base = SpeedBase(*u);
	const float factor = CY::TransportSpeedFactor(base[0], sum, state.cargoCap);
	state.cargoFactor[t] = factor;
	const float tank = state.emptied.count(t) != 0 ? state.empty.speed : 1.0f;
	SetMove(t, "maxSpeed", base[0] * tank * factor);
	SetMove(t, "maxWantedSpeed", base[1] * tank * factor);
	const auto r = state.restoring.find(t);   // a restore still owing the unaided speeds is settled here
	if (r != state.restoring.end()) {
		for (size_t k = 0; k < CY::MOVE_KEYS; ++k)
			if (const char* key = MoveKey(k); std::strcmp(key, "maxSpeed") == 0 || std::strcmp(key, "maxWantedSpeed") == 0) r->second[k].reset();
		if (std::none_of(r->second.begin(), r->second.end(), [](const std::optional<float>& v) { return v.has_value(); })) state.restoring.erase(r);
	}
}

void Carry::Loaded(int32_t c, int32_t cDef, int32_t t) {
	const CUnit* u = Unit(t);
	if (u == nullptr) return;
	if (const CUnit* cu = Unit(c)) boarding[c] = BoardGlide{-1, cu->pos};   // A13 13-069
	if (state.Of(u->unitDef->id).hasSlots) {
		state.alloc[c] = std::max(0, state.Of(cDef).size);   // Lua: sizeOf[cDef] or "small"
		state.loadSeq[t].push_back(c);
		Publish(*u);
		ApplyCargoSpeed(t);
	}
	HoverHold(t);   // MOV-015 v5: also a non-slot transport's UnitLoaded (its cargo is the engine's transportees)
}

void Carry::Unloaded(int32_t c, int32_t t) {
	state.alloc.erase(c);
	const auto it = state.loadSeq.find(t);
	if (it != state.loadSeq.end()) {
		const auto at = std::find(it->second.begin(), it->second.end(), c);
		if (at != it->second.end()) it->second.erase(at);
	}
	state.lastRelease[t] = gs->GetLuaSimFrame();
	if (const CUnit* u = Unit(t)) Publish(*u);
	ApplyCargoSpeed(t);
	HoverHold(t);   // MOV-015 v5
}

bool Carry::IsCarrier(int32_t c) const {
	const CUnit* u = Unit(c);
	return u != nullptr && state.Of(u->unitDef->id).storage.has_value();
}

float Carry::FreePlaces(int32_t c) const {
	const CUnit* u = Unit(c);
	return state.FreePlaces(c, u != nullptr ? u->unitDef->id : -1);
}

float Carry::LandingRoom(int32_t c, bool countPending) const {
	const CUnit* u = Unit(c);
	if (u == nullptr) return 0;
	const float places = countPending ? state.UnreservedPlaces(c, u->unitDef->id) : state.FreePlaces(c, u->unitDef->id);
	const Exp* exp = Exp::Find();
	return exp != nullptr ? exp->state.FreeAfterBuilds(c, places) : std::max(0.0f, places);
}

float Carry::Interval(const Def& d) const { return d.loadRate && *d.loadRate > 0 ? 1.0f / *d.loadRate : state.navalInterval; }

void Carry::Orbit(int32_t a, float r) { SetMove(a, "supcomOrbitRadius", r); }

void Carry::Store(int32_t c, int32_t a) {
	const CUnit* carrier = Unit(c);
	CUnit* u = Unit(a);
	if (carrier == nullptr || u == nullptr || u == carrier || u->isDead || carrier->isDead || u->team != carrier->team
		|| state.carrierOf.count(a) || state.padOf.count(a) || u->GetTransporter() != nullptr) return;
	Orbit(a, 0);
	state.stored[c].push_back(a);
	state.carrierOf[a] = c;
	state.CancelArrival(a);
	HoverHold(c);   // MOV-015 v5: a carrier holding aircraft holds its hover height
	if (!state.dockOrdered.count(a)) Order(*u, CMD_STOP, {});
	SetHidden(*u, true);
	u->kt1Stored = CY::StorageDisablesCargo(state.Of(carrier->unitDef->id).naval);
	u->allowUseWeapons = false;   // recheck 02-093: a stored aircraft fires nothing (the original disables its weapons)
	u->EnableScriptMoveType();   // its own move type stops while it rides inside
}

int32_t Carry::Release(int32_t c) {
	std::vector<int32_t> list;
	const auto it = state.stored.find(c);
	if (it != state.stored.end()) list = it->second;
	state.stored.erase(c);
	CancelLandings(c);
	state.launching.erase(c);
	for (const int32_t a : list) {
		state.carrierOf.erase(a);
		const bool dock = state.dockOrdered.erase(a) != 0;
		state.CancelRepair(a);
		Show(a);
		if (dock) FinishDock(c, a);
	}
	HoverHold(c);   // MOV-015 v5: nothing stored any more
	return static_cast<int32_t>(list.size());
}

void Carry::CancelLandings(int32_t c) {
	const auto it = state.pending.find(c);
	if (it == state.pending.end()) return;
	const auto list = it->second;
	state.DropPending(c);
	for (const int32_t a : list) {
		if (state.carrierOf.count(a)) continue;
		Orbit(a, 0);
		FinishDock(c, a);
	}
	if (const CUnit* carrier = Unit(c); carrier != nullptr && !carrier->isDead) HoverHold(c);
}

void Carry::Pend(int32_t c, int32_t a, bool dock) {
	const CUnit* carrier = Unit(c);
	const CUnit* aircraft = Unit(a);
	if (!IsCarrier(c) || carrier->isDead || carrier->beingBuilt || aircraft == nullptr || aircraft->isDead || aircraft->beingBuilt
		|| aircraft->team != carrier->team || !aircraft->unitDef->canfly || aircraft->GetTransporter() != nullptr) return;
	if (!state.QueueArrival(c, a, true, dock)) return;
	const Def& d = state.Of(carrier->unitDef->id);
	const bool fresh = state.pending.at(c).size() == 1 && state.StoredCount(c) == 0;
	const int32_t f = gs->GetLuaSimFrame();
	if (fresh) {                                                             // a new load
		state.runStart.erase(c);
		state.runCount[c] = 0;
		if (d.naval && d.loadRate) state.nextNaval[c] = f + CY::FramesOf(Interval(d), FPS);
		if (!d.loadTime.empty()) {
			const float dist = std::sqrt(Sq(aircraft->pos.x - carrier->pos.x) + Sq(aircraft->pos.z - carrier->pos.z)) / MU;
			state.firstDue[c] = f + CY::FramesOf(CY::LoadTimeAt(d.loadTime, dist), FPS);
			state.nextNaval[c] = state.firstDue[c];
		}
	}
	HoverHold(c);   // MOV-015 v5: a pending load is loading (it may idle before the first one arrives)
}

void Carry::Recall(int32_t carrier, const CUnit& a, bool shift) {
	const bool hasOrders = !a.commandAI->commandQue.empty()
		&& (state.Destination(a.id) < 0 || state.loadWaits.count(a.id) != 0);   // already flying in: the move is ours
	Pend(carrier, a.id);
	state.NoteLoad(carrier, a.id, shift, hasOrders);
}

CY::ClassFacts Carry::ClassOf(int32_t tDef, int32_t cDef) const {
	const Def& t = state.Of(tDef);
	const UnitDef* c = unitDefHandler->GetUnitDefByID(cDef);
	CY::ClassFacts f;
	f.platform = t.storage.has_value() || t.padSlots.has_value();
	f.slots = t.hasSlots;
	f.flies = c != nullptr && c->canfly;
	f.docks = state.Of(cDef).canDock;
	return f;
}

std::vector<int32_t> Carry::Boarding(int32_t t, int32_t c) const {
	std::vector<int32_t> out;
	const CUnit* tu = Unit(t);
	if (tu == nullptr) return out;
	const auto Add = [&out, c](int32_t id) {
		if (id != c && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
	};
	for (const Command& q : tu->commandAI->commandQue)
		if ((q.GetID() == CMD_LOAD_UNITS || q.GetID() == Core::Orders::CUSTOM_PICKUP) && q.GetNumParams() == 1) Add(static_cast<int32_t>(q.GetParam(0)));
	for (const CUnit* u : unitHandler.GetUnitsByTeam(tu->team)) {
		const CCommandQueue& queue = u->commandAI->commandQue;
		if (std::any_of(queue.begin(), queue.end(), [t](const Command& q) {
			return q.GetID() == CMD_LOAD_ONTO && q.GetNumParams() == 1 && static_cast<int32_t>(q.GetParam(0)) == t;
		})) Add(u->id);
	}
	return out;
}

bool Carry::DeckShut(const CUnit& platform) { return CY::DeckShut(SupComLayer::Name(platform)); }

// PARITY: faf-re CUnitCarrierRetrieve.cpp (also begun by CUnitCarrierLaunch): a surfacing submarine in the Sub layer gets the Water layer as
// its target and its aircraft wait until it is there. Once an order, so a dive the player orders afterwards stands.
void Carry::RaiseDeck(int32_t carrier) {
	const CUnit* c = Unit(carrier);
	if (c != nullptr && state.Of(c->unitDef->id).naval && DeckShut(*c)) Orders::Internal::SetDive(carrier, false);
}

// false: the order is taken here
bool Carry::AllowCargoOrder(const OrderIn& o) {
	if (o.id == CMD_LOAD_UNITS && state.Of(o.def).hasSlots && !LoadRoom(o)) return false;
	if (!state.Of(o.def).storage) return true;
	if (o.id == CMD_LOAD_UNITS) {                                            // ORD-009 R5: a carrier takes own aircraft
		const CUnit* a = o.params.size() == 1 ? Unit(static_cast<int32_t>(o.params[0])) : nullptr;
		if (a != nullptr && a->team == o.team && a->unitDef->canfly) {
			Recall(o.unit, *a, o.shift);
			RaiseDeck(o.unit);
		}
		return false;
	}
	if (o.id != CMD_UNLOAD_UNITS && o.id != CMD_UNLOAD_UNIT) return true;
	const bool named = o.id == CMD_UNLOAD_UNIT && o.params.size() > 3;
	if (state.StoredCount(o.unit) > 0) {   // R6; SPC-015 v5 R2
		CY::LaunchRequest l;
		if (named) {
			const auto& deck = state.stored.at(o.unit);
			const auto chosen = std::find_if(deck.begin(), deck.end(), [&](int32_t a) { return static_cast<float>(a) == o.params[3]; });
			if (chosen == deck.end()) return false;
			l.aircraft = *chosen;
		}
		l.hasZ = o.params.size() > 2;   // DESIGN: x, y, z
		if (l.hasZ) { l.x = o.params[0]; l.y = o.params[1]; l.z = o.params[2]; }
		state.QueueLaunch(o.unit, l, o.shift, gs->GetLuaSimFrame());
		RaiseDeck(o.unit);
	}
	if (!named) CancelLandings(o.unit);
	return false;
}

// port 13-077 (PARITY:CAiTransportImpl reserves a place for each unit as it is ordered aboard): a load order for one unit is
// checked against the room left after the cargo aboard and the single-unit loads already queued (a fresh, unshifted order
// replaces the queue, so only the cargo aboard counts). A unit that would not fit is refused at once and counted in the
// refusal note, instead of walking to the transport and being turned away there (AllowLoad, DropRefused).
bool Carry::LoadRoom(const OrderIn& o) {
	if (o.params.size() != 1) return true;   // DESIGN: an area load picks its own units (SelectLoad)
	const CUnit* t = Unit(o.unit);
	const CUnit* c = Unit(static_cast<int32_t>(o.params[0]));
	if (t == nullptr || c == nullptr || c->GetTransporter() == t) return true;
	std::vector<int32_t> cands;
	if (o.shift) {
		for (const Command& q : t->commandAI->commandQue) {
			// Pickup replaces a one-unit load with CUSTOM_PICKUP until the rider is in reach.
			if ((q.GetID() != CMD_LOAD_UNITS && q.GetID() != Core::Orders::CUSTOM_PICKUP) || q.GetNumParams() != 1) continue;
			const int32_t id = static_cast<int32_t>(q.GetParam(0));
			if (id == c->id) return true;   // already queued: the queue decides
			const CUnit* x = Unit(id);
			if (x != nullptr && x->GetTransporter() == nullptr && std::find(cands.begin(), cands.end(), id) == cands.end()) cands.push_back(id);
		}
	}
	cands.push_back(c->id);
	std::vector<int32_t> taken, left;
	SelectLoad(o.unit, cands, taken, left);
	if (std::find(left.begin(), left.end(), c->id) == left.end()) return true;
	NoteRefused(o.unit, 1, true);   // DESIGN: one refused unit per order
	return false;
}

// port 13-077: the cargo-side load (LOAD_ONTO) reserves its place: a unit fits only beside the cargo aboard and the
// units already ordered aboard (`pending`, those not yet loaded); else it is refused and counted in the refusal note
bool Carry::Reserve(int32_t t, const std::vector<int32_t>& pending, int32_t c) {
	const CUnit* tu = Unit(t);
	const CUnit* cu = Unit(c);
	if (tu == nullptr || cu == nullptr || !state.Of(tu->unitDef->id).hasSlots) return true;
	if (CommandBarred(*tu, *cu)) return false;
	std::vector<int32_t> sizes;
	for (const int32_t p : pending) {
		const CUnit* x = Unit(p);
		if (x != nullptr && x != cu && x->GetTransporter() == nullptr) sizes.push_back(state.Of(x->unitDef->id).size);
	}
	if (CC::Reserve(View(*tu), sizes, state.Of(cu->unitDef->id).size, state.room)) return true;
	NoteRefused(t, 1, true);   // DESIGN: one refused unit per order
	return false;
}

bool Carry::AllowLoad(int32_t t, int32_t c) {
	const CUnit* tu = Unit(t);
	const CUnit* cu = Unit(c);
	if (tu == nullptr || cu == nullptr || FitsCargo(*tu, *cu)) return true;
	state.refused[t].insert(c);
	return false;
}

namespace {
bool Stowed(const CUnit& u) {   // in some carrier's storage, itself or what carries it
	const CargoDeath* rule = CargoDeath::Find();
	for (const CUnit* t = u.GetTransporter(); t != nullptr; t = t->GetTransporter())
		if (rule != nullptr && rule->Inside(t->id)) return true;
	return false;
}
} // namespace

// REQ CMB-020 v2 R1: a hit on the transport is not its cargo's; an area hit that reaches cargo in the open is (Core/Damage/AreaHit.h); a loaded transport about to die on the ground sets its cargo down first (R3) where
// cargo does not die with it; cargo that dies is ord_cargo_death's
bool Carry::PreDamaged(int32_t id, float damage) {
	CUnit* u = Unit(id);
	if (u == nullptr) return false;
	if (u->GetTransporter() != nullptr && !Core::Damage::CargoTakes(Stowed(*u), Core::Damage::AreaHit::On(id))) return true;
	if (state.carrierOf.find(id) != state.carrierOf.end()) return true;   // recheck 02-093: a stored aircraft takes no damage
	if (u->transportedUnits.empty() || damage < u->health || state.cargoDies) return false;
	if (u->pos.y - CGround::GetHeightReal(u->pos.x, u->pos.z) > FLIGHT_HEIGHT) return false;
	std::vector<CUnit*> aboard;
	for (const CUnit::TransportedUnit& x : u->transportedUnits) aboard.push_back(x.unit);
	for (size_t i = aboard.size(); i > 0; --i) u->DetachUnit(aboard[i - 1]);
	return false;
}

void Carry::CargoDestroyed(int32_t u) {
	const auto c = state.carrierOf.find(u);
	const int32_t carrier = c != state.carrierOf.end() ? c->second : -1;
	state.ForgetCargo(u);
	if (carrier >= 0) HoverHold(carrier);   // MOV-015 v5: a destroyed stored aircraft may be the last
	// recheck 03-105: cargo killed aboard leaves its transport's load (the engine raises no UnitUnloaded for it), and the
	// transport's speed is worked out again from what is left, as the original's detach on death restores it
	std::vector<int32_t> lighter;
	for (auto& [t, seq] : state.loadSeq) {
		const auto at = std::find(seq.begin(), seq.end(), u);
		if (at == seq.end()) continue;
		seq.erase(at);
		lighter.push_back(t);
	}
	if (lighter.empty()) return;
	state.alloc.erase(u);
	for (const int32_t t : lighter) {
		if (const CUnit* tu = Unit(t)) Publish(*tu);
		ApplyCargoSpeed(t);
	}
}

void Carry::Launches(int32_t f) {
	std::vector<int32_t> keys;
	for (const auto& [c, l] : state.launching) keys.push_back(c);
	for (const int32_t c : keys) {
		const auto it = state.launching.find(c);
		if (it == state.launching.end()) continue;
		CUnit* carrier = Unit(c);
		if (carrier == nullptr || carrier->isDead) {
			state.launching.erase(it);
			continue;
		}
		if (state.Of(carrier->unitDef->id).naval && DeckShut(*carrier)) continue;
		const CY::LaunchRequest l = it->second;
		const auto stored = state.stored.find(c);
		const bool dock = stored != state.stored.end() && !stored->second.empty()
			&& state.dockOrdered.count(l.aircraft >= 0 ? l.aircraft : stored->second.front());
		const int32_t a = state.LaunchFront(c, f, state.Of(carrier->unitDef->id).launchInterval, FPS);
		if (a < 0) continue;
		Orbit(a, 0);
		HoverHold(c);   // MOV-015 v5: the last stored aircraft launched
		Show(a);
		if (dock) FinishDock(c, a);
		CUnit* u = Unit(a);
		if (u == nullptr) continue;
		if (l.hasZ) Order(*u, CMD_MOVE, {l.x, l.y, l.z});
		Fling(*carrier, *u);
		Cues::Raise("carrier_launch", c);
		UnitScripts::DeckUsed(c);
	}
}

// 11-046 (CUnitRefuel.cpp): a carrier releases a docked aircraft once its tank is past the gate and it is whole; a dived
// carrier keeps its deck shut, as it keeps aircraft from landing (port 13-013). A load-ordered aircraft has no marker and
// stays until it is launched or unloaded.
void Carry::CarrierUndocks() {
	std::vector<int32_t> keys;
	for (const auto& [c, list] : state.stored) keys.push_back(c);
	for (const int32_t c : keys) {
		const CUnit* carrier = Unit(c);
		if (carrier == nullptr || carrier->isDead) continue;
		const auto it = state.stored.find(c);
		if (it == state.stored.end()) continue;
		const std::vector<int32_t> list = it->second;
		for (const int32_t a : list) {
			CUnit* u = Unit(a);
			// A gift transfers the platform and its cargo in separate calls.
			// Retain those that arrived together and free any left behind.
			if (u == nullptr || u->team != carrier->team) {
				state.Undock(c, a);
				if (u != nullptr) { Show(a); FinishDock(c, a); }
				HoverHold(c);
				continue;
			}
			if (!state.dockOrdered.count(a) || state.launching.count(c) || DeckShut(*carrier)) continue;
			float ratio = 1.0f;   // DESIGN: no tank, no wait
			float fuel = 0;
			if (const float cap = state.Of(u->unitDef->id).fuelCap; cap > 0 && FuelApi::Get(a, fuel)) ratio = fuel / cap;
			if (!CY::ReadyToUndock(ratio, u->health, u->maxHealth)) continue;
			state.Undock(c, a);
			Show(a);
			FinishDock(c, a);
			Fling(*carrier, *u);
			Cues::Raise("carrier_launch", c);
			UnitScripts::DeckUsed(c);
			HoverHold(c);
		}
	}
}

// ORD-011 R5: the last loaded unit first, one per interval from the moment the transport is at the unload point.
// An unload order that names a carried unit (4th parameter, port 11-071) puts down that one only and ends.
void Carry::PaceUnloads(int32_t f) {
	std::vector<int32_t> keys;
	for (const auto& [t, seq] : state.loadSeq) keys.push_back(t);
	for (const int32_t t : keys) {
		CUnit* u = Unit(t);
		const auto seq = state.loadSeq.find(t);
		if (u == nullptr || seq == state.loadSeq.end()) continue;
		const std::optional<float>& iv = state.Of(u->unitDef->id).unloadInterval;
		if (!iv) continue;
		const CCommandQueue& q = u->commandAI->commandQue;
		const bool unload = !q.empty() && UnloadsAt(q.front());
		if (seq->second.empty()) {
			if (unload) Order(*u, CMD_REMOVE, {static_cast<float>(q.front().GetTag())});
			state.unloading.erase(t);
			continue;
		}
		if (!unload || q.front().GetNumParams() < 3) {   // DESIGN: x, y, z
			state.unloading.erase(t);
			continue;
		}
		if (!AtUnloadPoint(*u, q.front(), UNLOAD_REACH * MU)) {
			state.unloading.erase(t);
			continue;
		}
		const int32_t since = state.unloading.emplace(t, f).first->second;
		const auto last = state.lastRelease.find(t);
		const int32_t from = std::max(since, last != state.lastRelease.end() ? last->second : 0);
		if (static_cast<float>(f - from) < *iv * static_cast<float>(FPS) - EPS_FRAME) continue;
		std::optional<int32_t> named;
		const float tag = static_cast<float>(q.front().GetTag());
		const bool areaChild = q.front().IsInternalOrder() && q.size() > 1 && q.at(1).GetID() == CMD_UNLOAD_UNITS;
		if (CC::ExplicitPassenger(q.front().GetID() == CMD_UNLOAD_UNIT, q.front().GetNumParams() > 3, areaChild)) {
			named = static_cast<int32_t>(q.front().GetParam(3));
		}
		const auto next = CC::UnloadTarget(seq->second, named);
		CUnit* c = next ? Unit(*next) : nullptr;
		if (c == nullptr || c->GetTransporter() != u) {
			Order(*u, CMD_REMOVE, {tag});
			continue;
		}
		const auto spot = LandingSpot(state, *c, *u);
		if (!spot || !u->DetachUnit(c)) {
			state.unloading[t] = f;   // retry after the same interval, not every frame
			continue;
		}
		c->ForcedMove(*spot);
		// A paced unload bypasses the stock unload that clears the load's sticky no-land flag.
		if (u->transportedUnits.empty())
			if (CHoverAirMoveType* am = dynamic_cast<CHoverAirMoveType*>(u->moveType))
				am->SetAllowLanding(true);
		state.lastRelease[t] = f;
		if (named) Order(*u, CMD_REMOVE, {tag});
	}
}

void Carry::Ride() {   // stored aircraft ride with the carrier
	for (const auto& [c, list] : state.stored) {
		const CUnit* carrier = Unit(c);
		if (carrier == nullptr) continue;
		const float x = carrier->pos.x, z = carrier->pos.z;
		for (const int32_t a : list) {
			CUnit* u = Unit(a);
			if (u == nullptr) continue;
			u->ForcedMove(float3(x, carrier->pos.y, z));   // recheck 02-014: follows the carrier's height (a ship's deck, a flying carrier), not the ground or seabed under it
			u->SetVelocityAndSpeed(ZeroVector);
		}
	}
}

void Carry::DropRefused() {   // drop the orders for units that do not fit
	std::vector<int32_t> keys;
	for (const auto& [t, set] : state.refused) keys.push_back(t);
	for (const int32_t t : keys) {
		const auto it = state.refused.find(t);
		if (it == state.refused.end()) continue;
		if (CUnit* u = Unit(t)) {
			const std::set<int32_t> set = it->second;
			std::vector<uint32_t> tags;
			for (const Command& c : u->commandAI->commandQue) {
				if ((c.GetID() == CMD_LOAD_UNITS || c.GetID() == Core::Orders::CUSTOM_PICKUP) && c.GetNumParams() == 1
						&& set.count(static_cast<int32_t>(c.GetParam(0))) != 0) tags.push_back(c.GetTag());
			}
			for (const uint32_t tag : tags) Order(*u, CMD_REMOVE, {static_cast<float>(tag)});
			NoteRefused(t, static_cast<int32_t>(tags.size()), true);
			// DS-000257: the cargo's own order goes too, or the unit waits beside the full transport for good
			for (const int32_t c : set) {
				CUnit* cu = Unit(c);
				if (cu == nullptr || cu->GetTransporter() != nullptr) continue;
				std::vector<uint32_t> own;
				for (const Command& q : cu->commandAI->commandQue)
					if (q.GetID() == CMD_LOAD_ONTO && q.GetNumParams() == 1 && static_cast<int32_t>(q.GetParam(0)) == t) own.push_back(q.GetTag());
				for (const uint32_t tag : own) Order(*cu, CMD_REMOVE, {static_cast<float>(tag)});
			}
		}
		state.refused.erase(t);
	}
}

// the first aircraft in reach starts down to the deck (true: one per frame); DeckFrame stores it there
bool Carry::LoadOne(int32_t f, int32_t c, CUnit& carrier, std::vector<int32_t>& list) {
	const Def& d = state.Of(carrier.unitDef->id);
	const bool spaced = d.naval && !d.spacing.empty();
	const auto Get = [c](const std::map<int32_t, int32_t>& m) { const auto it = m.find(c); return it != m.end() ? it->second : 0; };
	int32_t due = Get(state.nextNaval);
	if (spaced) {
		const auto run = state.runStart.find(c);
		due = run != state.runStart.end() ? run->second + CY::FramesOf(CY::SpacingAt(d.spacing, Get(state.runCount) + 1), FPS) : Get(state.firstDue);
	}
	const float cx = carrier.pos.x, cy = carrier.pos.y, cz = carrier.pos.z;
	const int32_t every = Core::Rate::Every(LOOK_S);
	for (size_t i = 0; i < list.size(); ++i) {
		const int32_t a = list[i];
		CUnit* u = Unit(a);
		if (state.HoldsLoad(a, !u->commandAI->commandQue.empty())) continue;   // DS-000091: a queued load
		if (state.landing.count(a)) continue;   // flying down already (or breaking off another landing: next frame)
		const float d2 = Sq(u->pos.x - cx) + Sq(u->pos.z - cz);
		if (f % every == (static_cast<int32_t>(i) + 1) % every) {
			if (state.dockOrdered.count(a))
				u->moveType->StartMoving(carrier.pos, 0, u->moveType->GetMaxSpeed());   // keep the Dock and its follow-ups
			else Order(*u, CMD_MOVE, {cx, cy, cz});
			if (d.naval) {
				const float r = carrier.unitDef->GetModelRadius() + u->unitDef->GetModelRadius() + ORBIT_MARGIN * MU;
				Orbit(a, std::min(r, AIR_REACH * MU * ORBIT_SHARE));
			}
		}
		const float reach = (u->unitDef->canfly ? AIR_REACH : DOCK_REACH) * MU;
		const float flat = std::sqrt(d2);
		const int32_t lead = CY::GlideFrames(flat, u->pos.y - carrier.midPos.y, u->moveType->GetMaxSpeed());
		// port 13-013 (PARITY:CUnitCarrierLand): aircraft hold until a dived carrier surfaces
		if (!CY::DeckStart(flat, reach, d.naval && DeckShut(carrier), d.naval, f, lead, due)) continue;
		const int32_t at = d.naval ? std::max(due, f + lead) : f;   // the frame it is stored: the pace counts from there
		state.landing[a] = c;
		state.settle[a] = at;
		u->EnableScriptMoveType();
		if (spaced) {
			state.runStart.emplace(c, at);
			state.runCount[c] = Get(state.runCount) + 1;
		} else if (d.naval) {
			state.nextNaval[c] = at + CY::FramesOf(Interval(d), FPS);
		}
		return true;
	}
	return false;
}

void Carry::Loads(int32_t f) {
	std::vector<int32_t> keys;
	for (const auto& [c, list] : state.pending) keys.push_back(c);
	for (const int32_t c : keys) {
		const auto it = state.pending.find(c);
		if (it == state.pending.end()) continue;
		CUnit* carrier = Unit(c);
		if (carrier == nullptr || carrier->isDead || carrier->beingBuilt) {
			CancelLandings(c);
			continue;
		}
		std::vector<int32_t>& own = it->second;
		const float room = LandingRoom(c, false);   // these pending arrivals compete for the remaining places
		std::erase_if(own, [this, carrier, c](int32_t a) {
			if (state.carrierOf.count(a) != 0) return true;   // stored elsewhere: the marker stands with its dock
			const CUnit* u = Unit(a);
			if (u != nullptr && !u->isDead && u->team == carrier->team && !state.padOf.count(a) && !u->GetTransporter()
				&& (!state.dockOrdered.count(a) || ActiveDock(c, a))) return false;
			state.dockOrdered.erase(a);
			Orbit(a, 0);
			return true;
		});
		if (static_cast<float>(own.size()) > room) {
			int32_t refused = 0;
			for (size_t i = static_cast<size_t>(room); i < own.size(); ++i)
				if (!state.dockOrdered.erase(own[i])) ++refused;   // automatic docking can retry, warn for plain loads
			NoteRefused(c, refused, true);
			own.resize(static_cast<size_t>(room));   // ORD-011 R1: the first ones that fit
		}
		std::vector<int32_t> list = own;                                       // orders below may come back here: a copy is walked
		LoadOne(f, c, *carrier, list);
		if (list.empty()) state.pending.erase(c);
		else state.pending[c] = std::move(list);
	}
}

void Carry::CargoFrame(int32_t f) {
	CarrierUndocks();   // validate transfers before any launch or ride
	Launches(f);
	PaceUnloads(f);
	Ride();
	Board(f);
	if (f % Core::Rate::Every(LOOK_S) == 0) DropRefused();
	Loads(f);
	HoverRefresh();   // MOV-015 v5: a hover height ends as soon as its books say so, not only on a reported event
}


// A13 13-069: cargo glides from its boarding spot to the attach point instead of snapping. The engine's transportee
// update (CUnit::UpdateTransportees) moves cargo to its piece every frame after this rule runs, so moving it here is
// overwritten (L19166: 0 elmos from the piece at load). Board only starts and ends the glide; UpdateTransportees asks
// GlideAt for the point between.
constexpr float GLIDE_S = 1.0f;   // PARITY:faf-re CUnitCallTransport.cpp:266-298, 339 (MO10): ten ticks from the ground to the attach point

void Carry::Board(int32_t f) {
	boardFrame = f;
	const int32_t frames = std::max(1, Core::Rate::Every(GLIDE_S));
	for (auto it = boarding.begin(); it != boarding.end();) {
		const CUnit* u = CarryWorld::Unit(it->first);
		if (u == nullptr || u->GetTransporter() == nullptr) { it = boarding.erase(it); continue; }
		if (it->second.start < 0) it->second.start = f;
		if (f - it->second.start >= frames) { it = boarding.erase(it); continue; }
		++it;
	}
}

bool Carry::GlideAt(int32_t c, float3& attach) const {
	const auto it = boarding.find(c);
	if (it == boarding.end()) return false;
	// L19220: a cargo loaded since Board last ran (start < 0) stays on its boarding spot; returning false here let the
	// first transportee update snap it to the piece (0 elmos at load) before the glide began
	if (it->second.start < 0) { attach = it->second.from; return true; }
	const float k = static_cast<float>(boardFrame - it->second.start) / std::max(1, Core::Rate::Every(GLIDE_S));
	if (k >= 1.0f) return false;
	attach = it->second.from + (attach - it->second.from) * Core::Carry::BoardEase(k, [](float half) { return math::cos(math::PI * half); });
	return true;
}

namespace CarryGlide {
void At(int32_t unit, float3& attach) {
	if (const Carry* r = Carry::Find()) r->GlideAt(unit, attach);
}
bool LiftActive(int32_t unit, int32_t hostDef) {
	const Carry* r = Carry::Find();
	return r != nullptr && r->LiftActive(unit, hostDef);
}
} // namespace CarryGlide

} // namespace KT1
