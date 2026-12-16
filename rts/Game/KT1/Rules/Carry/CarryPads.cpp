/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: air pads, their slots, queues and orders, as spc_staging.lua has them.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>

#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"   // KT1 lint: allow sim-draw-include the pad pieces are sim geometry
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/ScriptMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {

namespace CY = Core::Carry;
using namespace CarryWorld;

namespace {
constexpr int32_t CMD_DOCK = 39500;             // DESIGN: the custom orders of spc_staging.lua
constexpr int32_t CMD_CALL_CARRIER = 39501;     // DESIGN: as above
constexpr float DOCK_REACH = 4;                 // PLACEHOLDER (SPC-009 R1; spc_staging.lua), map units
constexpr float HEAD_REACH = 3;                 // DESIGN (a waiting head hands over at this many dock reaches; spc_staging.lua)
constexpr float PAD_QUEUE_BAND = 150;           // DESIGN spc.pad_queue_band (spc_staging.lua), elmos
constexpr float DOCK_WIDE_AFTER_S = 10;         // PLACEHOLDER (spc_staging.lua)
constexpr float DOCK_WIDE_SECONDS = 1.5f;       // PLACEHOLDER (spc_staging.lua)
constexpr float GOAL_SHARE = 0.5f;              // DESIGN (the move goal's radius, of the dock reach; spc_staging.lua)

float Sq(float x) { return x * x; }
float Dist2(const CUnit& a, const CUnit& b) { return Sq(a.pos.x - b.pos.x) + Sq(a.pos.z - b.pos.z); }
bool Neutral(int32_t id) { return id == CMD_STOP || id == CMD_REMOVE || id == CMD_FIRE_STATE || id == CMD_MOVE_STATE || id == CMD_REPEAT; }
} // namespace

float Carry::Size(int32_t a) const {
	const CUnit* u = Unit(a);
	return u != nullptr ? state.Of(u->unitDef->id).padSize.value_or(1.0f) : 1.0f;
}

float Carry::Size(int32_t pad, int32_t a) const {
	const CUnit* p = Unit(pad);
	const CUnit* u = Unit(a);
	if (p == nullptr || u == nullptr) return Size(a);
	return CY::PadCost(state.Of(p->unitDef->id), state.Of(u->unitDef->id));
}

bool Carry::IsPad(int32_t p) const {
	const CUnit* u = Unit(p);
	if (u == nullptr || u->isDead || u->beingBuilt) return false;
	const Def& d = state.Of(u->unitDef->id);
	return d.padSlots.has_value() || d.storage.has_value();
}

bool Carry::ActiveDock(int32_t pad, int32_t aircraft) const {
	const CUnit* u = Unit(aircraft);
	if (u == nullptr || u->isDead || FrontId(*u) != CMD_DOCK) return false;
	const auto& front = u->commandAI->commandQue.front();
	return front.GetNumParams() == 0 || static_cast<int32_t>(front.GetParam(0)) == pad;
}

// Remove just this Dock. Orders queued behind it belong to the aircraft.
void Carry::FinishDock(int32_t pad, int32_t aircraft) {
	if (!ActiveDock(pad, aircraft)) return;
	CUnit* u = Unit(aircraft);
	const auto tag = u->commandAI->commandQue.front().GetTag();
	state.dockSince.erase(aircraft);
	Order(*u, CMD_REMOVE, {static_cast<float>(tag)});
}

float Carry::Capacity(int32_t pad) const {
	const CUnit* u = Unit(pad);
	if (u == nullptr) return 0;
	const Def& d = state.Of(u->unitDef->id);
	if (d.padSlots) return *d.padSlots;
	return d.storage ? FreePlaces(pad) + static_cast<float>(state.StoredCount(pad)) : 0.0f;
}

float Carry::FreeSlots(int32_t pad) const {
	const CUnit* u = Unit(pad);
	const bool slots = u != nullptr && state.Of(u->unitDef->id).padSlots.has_value();
	if (u != nullptr && !slots) return state.UnreservedPlaces(pad, u->unitDef->id);
	float used = 0;
	const auto it = state.occupants.find(pad);
	if (it != state.occupants.end())
		for (const int32_t a : it->second) used = used + (slots ? Size(pad, a) : 1.0f);
	return Capacity(pad) - used;
}

bool Carry::Fits(int32_t pad, int32_t a) const {
	const CUnit* u = Unit(pad);
	if (u == nullptr || !state.Of(u->unitDef->id).padSlots) return FreeSlots(pad) > 0;
	return FreeSlots(pad) >= Size(pad, a);
}

int32_t Carry::PickWaiting(int32_t pad) const {
	const CUnit* p = Unit(pad);
	const auto it = state.waiting.find(pad);
	if (!IsPad(pad) || it == state.waiting.end()) return -1;   // DESIGN: -1 none
	CY::Waiting best{-1, 0, 0, 0};                              // DESIGN: -1 none
	for (const int32_t a : it->second) {
		const CUnit* u = Unit(a);
		if (u == nullptr || u->team != p->team || !ActiveDock(pad, a) || !Fits(pad, a)
			|| state.padOf.count(a) || state.carrierOf.count(a) || u->GetTransporter() != nullptr) continue;
		CY::Waiting w{a, static_cast<int32_t>(std::floor(std::sqrt(Dist2(*p, *u)) / PAD_QUEUE_BAND)), 1.0f, 1.0f};
		if (u->maxHealth > 0) w.health = u->health / u->maxHealth;
		const float cap = state.Of(u->unitDef->id).fuelCap;
		float fuel = 0;
		if (cap > 0 && FuelApi::Get(a, fuel)) w.fuel = fuel / cap;
		if (best.unit < 0 || CY::Before(w, best)) best = w;
	}
	return best.unit;
}

// PARITY: faf-re Unit::FindPlatform (port-partial-13c3): the original takes the first staging platform of the unit's own
// army, in unit id order, that is finished and alive, within that platform's scan radius, and has room for the unit (a pad
// a free spot that fits it, a carrier free storage). Not the nearest, and no fallback to a full one: none gives -1.
int32_t Carry::NearestPad(int32_t a) const {
	const CUnit* u = Unit(a);
	if (u == nullptr) return -1;   // DESIGN: -1 none
	const float scan = config.patrolDockRadius * MU;   // PARITY:G0-SPC staging scan radius (patrol_dock_radius)
	int32_t first = -1;            // DESIGN: -1 none
	for (const CUnit* p : unitHandler.GetActiveUnits()) {
		if (p == u || p->team != u->team || !IsPad(p->id)) continue;   // PARITY: own army only
		if (first >= 0 && p->id > first) continue;                            // PARITY: entity order, lowest id first
		if (u->pos.distance2D(p->pos) > scan) continue;                       // PARITY: the platform's scan radius
		if (!Fits(p->id, a)) continue;                                        // PARITY: TransportHasSpaceFor / available storage
		first = p->id;
	}
	return first;
}

bool Carry::Needs(int32_t a) const {
	const CUnit* u = Unit(a);
	if (u == nullptr) return false;
	const float cap = state.Of(u->unitDef->id).fuelCap;
	float fuel = 0;
	if (cap > 0 && (FuelApi::Get(a, fuel) ? fuel : cap) < cap - CY::EPS_HEALTH) return true;
	return u->health < u->maxHealth - CY::EPS_HEALTH;
}

void Carry::Leave(int32_t a) {
	const auto it = state.padOf.find(a);
	if (it == state.padOf.end()) return;
	const int32_t pad = it->second;
	state.padOf.erase(it);
	state.slotOf.erase(a);
	if (CUnit* u = Unit(a)) u->DisableScriptMoveType();                       // it flies again
	state.CancelRepair(a);
	state.DropOccupant(pad, a);
}

// docked: parked over the slot; held there until it leaves
void Carry::Attach(int32_t pad, int32_t a) {
	CUnit* p = Unit(pad);
	CUnit* u = Unit(a);
	if (!IsPad(pad) || u == nullptr || p == u || u->isDead || p->team != u->team || u->GetTransporter() != nullptr
		|| state.padOf.count(a) || state.carrierOf.count(a) || !Fits(pad, a)) return;
	state.CancelArrival(a);
	state.occupants[pad].push_back(a);
	state.padOf[a] = pad;
	const int32_t k = state.FreeSlot(pad, a);
	state.slotOf[a] = k;
	// dock_NN first (named pieces, slot k is 1-based), then padK, then the pad centre
	const std::string dock = KT1::Core::UnitScript::DockName(k), name = "pad" + std::to_string(k);
	const LocalModelPiece* piece = nullptr;
	for (const LocalModelPiece& lp : p->localModel.pieces)
		if (lp.original->name == dock) piece = &lp;
	if (piece == nullptr)
		for (const LocalModelPiece& lp : p->localModel.pieces)
			if (lp.original->name == name) piece = &lp;                         // the last of its name, as the Lua's map
	float3 pos(p->pos.x, CGround::GetHeightReal(p->pos.x, p->pos.z), p->pos.z);
	u->EnableScriptMoveType();
	if (piece != nullptr) {
		float3 dir;
		piece->GetEmitDirPos(pos, dir);
		pos = p->GetObjectSpacePos(pos);
	}
	if (u->UsingScriptMoveType()) static_cast<CScriptMoveType*>(u->moveType)->SetPosition(pos);
	const Def& d = state.Of(p->unitDef->id);
	if (d.repairAmount > 0) {                                                 // SPC-012 v5 R5
		state.repairDue.insert(a);
		if (d.repairEnergy > 0) state.extraDue.insert(a);                        // R9: one extra step's draw
	} else if (u->health < u->maxHealth - CY::EPS_HEALTH) {
		SetHealth(*u, u->maxHealth);                                             // REQ SPC-009 R2
	}
}

// the dock order each step; remove: it is done
void Carry::Fallback(const OrderIn& o, bool& remove) {
	remove = true;
	CUnit* u = Unit(o.unit);
	if (u == nullptr || u->isDead) return;
	int32_t pad = o.params.empty() ? state.Destination(o.unit) : static_cast<int32_t>(o.params[0]);
	if (o.params.empty() && pad < 0) pad = NearestPad(o.unit);
	if (!IsPad(pad) || pad == o.unit || Unit(pad)->team != u->team || u->GetTransporter() != nullptr) return;
	const auto at = state.padOf.find(o.unit);
	if (at != state.padOf.end() && at->second == pad) {                       // SPC-012 R4: held until full, R7 then the next order
		if (Needs(o.unit)) { remove = false; return; }
		if (u->commandAI->commandQue.size() > 1 || state.Of(o.def).fuelCap > 0) Leave(o.unit);
		return;
	}
	const auto in = state.carrierOf.find(o.unit);
	if (in != state.carrierOf.end()) { remove = in->second != pad; return; }
	remove = false;
	if (IsCarrier(pad)) { Pend(pad, o.unit, true); return; }    // ORD-009 R5; 11-046: a Dock, not a load
	const CUnit* p = Unit(pad);
	const float d2 = Dist2(*p, *u), reach = DOCK_REACH * MU;
	const auto since = state.dockSince.find(o.unit);
	const bool wide = since != state.dockSince.end() && static_cast<float>(gs->GetLuaSimFrame() - since->second) > DOCK_WIDE_AFTER_S * static_cast<float>(FPS)
		&& Sq(u->unitDef->speed * DOCK_WIDE_SECONDS) >= d2;
	const int32_t first = PickWaiting(pad);
	const bool head = first == o.unit;
	if ((head || first < 0) && Fits(pad, o.unit) && (wide || d2 <= reach * reach || (head && d2 <= Sq(HEAD_REACH * reach)))) {
		Attach(pad, o.unit);
		return;
	}
	state.QueueArrival(pad, o.unit, false, true);    // SPC-012 v13 R1
	u->moveType->StartMoving(p->pos, reach * GOAL_SHARE, u->moveType->GetMaxSpeed());
}

// the nearest own transport with room, not carrying, takes the load order
Carry::Allow Carry::Call(const OrderIn& o) {
	const CUnit* u = Unit(o.unit);
	if (!state.Of(o.def).canCall || u == nullptr) return Allow::Refuse;
	int32_t best = -1;   // DESIGN: -1 none
	float bd = 0;
	for (const CUnit* t : unitHandler.GetUnitsByTeam(o.team)) {
		if (!state.Of(t->unitDef->id).canTransport || !t->commandAI->commandQue.empty() || state.callBusy.count(t->id) != 0 || !FitsCargo(*t, *u)) continue;
		const float d = Dist2(*t, *u);
		if (best < 0 || d < bd) { best = t->id; bd = d; }
	}
	if (best < 0) return Allow::Refuse;
	state.callDue.push_back({best, o.unit});
	state.callBusy.insert(best);
	return Allow::No;
}

Carry::Allow Carry::AllowOrder(const OrderIn& o) {
	if (o.id == CMD_CALL_CARRIER) return Call(o);
	if (o.id == CMD_DOCK && !state.Of(o.def).canDock) return Allow::Refuse;
	if (o.id == CMD_DOCK && !o.params.empty()) {
		const int32_t pad = static_cast<int32_t>(o.params[0]);
		const CUnit* p = Unit(pad);
		if (!IsPad(pad) || pad == o.unit || p->team != o.team) return Allow::Refuse;
		if (state.Of(p->unitDef->id).padSlots && Size(pad, o.unit) > Capacity(pad)) return Allow::Refuse;   // T45: too big for this pad (11-046: the pad's own size first)
	}
	if (const auto at = state.padOf.find(o.unit); at != state.padOf.end() && !Neutral(o.id)) {
		if (o.shift && ActiveDock(at->second, o.unit)) return Allow::Yes;
		if (Needs(o.unit)) return o.shift ? Allow::Yes : Allow::No;
		Leave(o.unit);
	}
	if (o.id == CMD_STOP && !o.shift && IsCarrier(o.unit)) {
		state.launching.erase(o.unit);
		CancelLandings(o.unit);
	}
	// An inbound aircraft's stop or replacement must also end a plain
	// carrier recall, or the next approach scan would overwrite the order.
	if (!o.shift && !state.carrierOf.count(o.unit) && (o.id == CMD_STOP || o.id == CMD_DOCK || (o.player && !Neutral(o.id)))
		&& (!state.pending.empty() || !state.waiting.empty()) && state.Destination(o.unit) >= 0) {
		state.CancelArrival(o.unit);
		Orbit(o.unit, 0);
	}
	if (o.id == CMD_DOCK) state.dockSince[o.unit] = gs->GetLuaSimFrame();
	return Allow::Yes;
}

void Carry::PlatformChanged(int32_t unit) {
	state.launching.erase(unit);
	CancelLandings(unit);
	if (state.dockOrdered.count(unit) && !state.carrierOf.count(unit)) Orbit(unit, 0);
	state.CancelArrival(unit);
	state.CancelRepair(unit);
	Leave(unit);
	if (const auto it = state.occupants.find(unit); it != state.occupants.end()) {
		const auto list = it->second;
		for (const int32_t a : list) {
			Leave(a);
			FinishDock(unit, a);
		}
		state.occupants.erase(unit);
	}
	if (const auto it = state.waiting.find(unit); it != state.waiting.end()) {
		const auto list = it->second;
		state.waiting.erase(it);
		for (const int32_t a : list) FinishDock(unit, a);
	}
}

void Carry::PadsDestroyed(int32_t u) {
	state.idleFallback.erase(u);
	state.emptied.erase(u);
	state.restoring.erase(u);
	state.speedBase.erase(u);
	state.cargoFactor.erase(u);
	state.repairDue.erase(u);
	state.dockSent.erase(u);
	state.airPhase.erase(u);
	state.dockOrdered.erase(u);   // 11-046
	FuelApi::Destroyed(u);
	state.dockSince.erase(u);
	PlatformChanged(u);
}

} // namespace KT1
