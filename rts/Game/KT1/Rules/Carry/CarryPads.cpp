/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: air pads, their slots, queues and orders, as spc_staging.lua has them.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>

#include "Game/KT1/Rules/Carry/CarryGlide.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Orders/OrderEvents.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"   // KT1 lint: allow sim-draw-include the pad pieces are sim geometry
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/ScriptMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Game/KT1/Core/Common/Rate.h"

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
constexpr float LAND_MIN_SPEED = 30;            // KT1 lint: allow frame-literal a speed. DESIGN (elmos a second: a slowed aircraft still reaches its slot)
constexpr float GOAL_SHARE = 0.5f;              // DESIGN (the move goal's radius, of the dock reach; spc_staging.lua)

float Sq(float x) { return x * x; }
float Dist2(const CUnit& a, const CUnit& b) { return Sq(a.pos.x - b.pos.x) + Sq(a.pos.z - b.pos.z); }
// no order to fly somewhere: it goes through on a pad too, and the aircraft stays there. PARITY: lua/selfdestruct.lua:13-20 and the fire
// state are no commands of the original: they reach a unit whatever it is doing
bool Neutral(int32_t id) {
	return id == CMD_STOP || id == CMD_REMOVE || id == CMD_FIRE_STATE || id == CMD_MOVE_STATE || id == CMD_REPEAT || id == CMD_SELFD
		|| id == Core::Orders::CUSTOM_FIRE_STATE;
}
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
	const bool named = front.GetNumParams() > 0;
	return CY::DockAsksFor(true, named, named ? static_cast<int32_t>(front.GetParam(0)) : pad, pad);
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
	if (u != nullptr && !slots) return LandingRoom(pad, true);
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

// A player may order a distant dock. Low fuel also allows a distant return
// when no local platform has room. Only the damage scan is range limited.
int32_t Carry::FindPad(int32_t a, CY::PadSearch search) const {
	const CUnit* u = Unit(a);
	if (u == nullptr) return -1;   // DESIGN: -1 none
	const float scan = config.patrolDockRadius * MU;   // PARITY:G0-SPC staging scan radius (patrol_dock_radius)
	CY::PadChoice best;
	for (const CUnit* p : unitHandler.GetActiveUnits()) {
		if (p == u || p->team != u->team || !IsPad(p->id)) continue;   // PARITY: own army only
		if (!CY::PlatformFree(p->commandAI->commandQue.size(), p->IsUnderWater(), true)) continue;   // DS-000043: FindPlatform skips a busy one
		const bool room = Fits(p->id, a);
		// Only a staging pad with enough total slots can take a waiting order.
		if (!room && (search != CY::PadSearch::DockOrder || IsCarrier(p->id) || Size(p->id, a) > Capacity(p->id))) continue;
		best.Consider(search, scan, p->id, u->pos.distance2D(p->pos), room);
	}
	return best.unit;
}

// The original's lines "no staging platform" and "platforms busy", for a player's dock order at the moment it is given.
// PARITY:faf-re CCommandLuaFunctionRegistrations.cpp:2830-2888: every finished platform of the army counts, whatever the aircraft's
// size; one under water or with orders is busy, a ground pad has room else, a carrier while it has a free place. Automatic docks stay silent.
void Carry::AnswerDock(int32_t a) const {
	const CUnit* u = Unit(a);
	if (u == nullptr || state.padOf.count(a) || state.carrierOf.count(a)) return;
	CY::PadCensus pads;
	for (const CUnit* p : unitHandler.GetActiveUnits()) {
		if (p == u || p->team != u->team || !IsPad(p->id)) continue;
		pads.Count(CY::PlatformFree(p->commandAI->commandQue.size(), p->IsUnderWater(), true)
			&& (!IsCarrier(p->id) || FreeSlots(p->id) > 0));
	}
	const auto says = pads.Says();
	if (says == CY::PadCensus::Answer::Room) return;
	DisplayEvents::Send(Core::Orders::DockAnswer{a, u->team, u->pos.x, u->pos.y, u->pos.z,
		static_cast<uint8_t>(says == CY::PadCensus::Answer::Busy)});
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
	if (const auto l = state.landing.find(a); l != state.landing.end()) {   // flying down: the reserved slot is freed
		const int32_t pad = l->second;
		state.settle.erase(a);
		state.landing.erase(l);
		state.slotOf.erase(a);
		if (CUnit* u = Unit(a)) u->DisableScriptMoveType();
		state.DropOccupant(pad, a);
		return;
	}
	const auto it = state.padOf.find(a);
	if (it == state.padOf.end()) return;
	const int32_t pad = it->second;
	state.padOf.erase(it);
	state.patrolSince[a] = gs->GetLuaSimFrame();   // the patrol resumes after the pad: a new patrol task in the original
	state.slotOf.erase(a);
	if (CUnit* u = Unit(a)) u->DisableScriptMoveType();                       // it flies again
	state.CancelRepair(a);
	state.DropOccupant(pad, a);
}

bool Carry::LetGo(int32_t a) {
	const bool parked = state.padOf.count(a) != 0;
	CUnit* u = Unit(a);
	if (u == nullptr || (!parked && !state.landing.count(a))) return false;
	Leave(a);
	auto* air = dynamic_cast<AAirMoveType*>(u->moveType);
	if (air == nullptr) return false;
	if (air->aircraftState == AAirMoveType::AIRCRAFT_LANDED) air->SetState(AAirMoveType::AIRCRAFT_TAKEOFF);   // it came to the pad off the ground
	if (parked) u->SetVelocityAndSpeed(ZeroVector);                          // the speed it flew in with is still on it
	return true;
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
	u->EnableScriptMoveType();
	if (u->UsingScriptMoveType()) static_cast<CScriptMoveType*>(u->moveType)->SetPosition(SlotPos(*p, k));
	const Def& d = state.Of(p->unitDef->id);
	if (d.repairAmount > 0) {                                                 // SPC-012 v5 R5
		state.repairDue.insert(a);
		if (d.repairEnergy > 0) state.extraDue.insert(a);                        // R9: one extra step's draw
	} else if (u->health < u->maxHealth - CY::EPS_HEALTH) {
		SetHealth(*u, u->maxHealth);                                             // REQ SPC-009 R2
	}
}

// the world position of pad slot k: dock_NN first (named pieces, slot k is 1-based), then padK, then the pad centre
float3 Carry::SlotPos(const CUnit& p, int32_t k) const {
	const std::string dock = KT1::Core::UnitScript::DockName(k), name = "pad" + std::to_string(k);
	const LocalModelPiece* piece = nullptr;
	for (const LocalModelPiece& lp : p.localModel.pieces)
		if (lp.original->name == dock) piece = &lp;
	if (piece == nullptr)
		for (const LocalModelPiece& lp : p.localModel.pieces)
			if (lp.original->name == name) piece = &lp;                         // the last of its name, as the Lua's map
	float3 pos(p.pos.x, CGround::GetHeightReal(p.pos.x, p.pos.z), p.pos.z);
	if (piece != nullptr) {
		float3 dir;
		piece->GetEmitDirPos(pos, dir);
		pos = p.GetObjectSpacePos(pos);
	}
	return pos;
}

// KT1 airpad: in reach, the aircraft reserves its slot and flies down to it; it docks (and refuels) only on arrival
// (PARITY:faf-re CUnitCallAirStagingPlatform Starting/Processing; was a snap onto the slot with the fuel at once)
void Carry::Land(int32_t pad, int32_t a) {
	CUnit* u = Unit(a);
	if (u == nullptr || state.landing.count(a) || state.padOf.count(a) || !Fits(pad, a)) return;
	state.BeginLanding(pad, a);
	u->EnableScriptMoveType();
}

void Carry::LandingFrame() {
	std::vector<int32_t> keys;
	for (const auto& l : state.landing) keys.push_back(l.first);
	for (const int32_t a : keys) {
		const int32_t pad = state.landing.at(a);
		if (IsCarrier(pad)) { DeckFrame(pad, a); continue; }
		CUnit* u = Unit(a);
		const CUnit* p = Unit(pad);
		if (u == nullptr || u->isDead || !IsPad(pad) || p == nullptr || p->team != u->team || u->GetTransporter() != nullptr
			|| !ActiveDock(pad, a) || !u->UsingScriptMoveType()) { Leave(a); continue; }
		const float3 to = SlotPos(*p, state.slotOf.at(a));
		const float step = std::max(u->moveType->GetMaxSpeed(), LAND_MIN_SPEED / static_cast<float>(Core::Rate::StepsPerSecond()));   // elmos a frame
		const CY::ApproachPos at = CY::GlideStep(u->pos.x, u->pos.y, u->pos.z, to.x, to.y, to.z, step);
		static_cast<CScriptMoveType*>(u->moveType)->SetPosition(float3(at.x, at.y, at.z));
		if (!at.there) continue;
		const int32_t f = gs->GetLuaSimFrame();
		const auto s = state.settle.try_emplace(a, f + Core::Rate::Steps(CY::SETTLE_S)).first;   // sat on the slot: attach after the settle
		if (f < s->second) continue;
		state.settle.erase(s);
		state.landing.erase(a);
		state.slotOf.erase(a);
		state.DropOccupant(pad, a);
		Attach(pad, a);
	}
}

// DS-000158: one frame of the flight down to a carrier's deck. The aircraft keeps its place in the arrival list until it
// is stored; whatever takes it off that list (another order, a full or lost carrier) lets it fly again here.
void Carry::DeckFrame(int32_t c, int32_t a) {
	CUnit* u = Unit(a);
	const CUnit* carrier = Unit(c);
	if (u == nullptr || u->isDead || carrier == nullptr || carrier->isDead || carrier->team != u->team
		|| u->GetTransporter() != nullptr || !u->UsingScriptMoveType()) { Leave(a); return; }
	const float3 deck = carrier->midPos;
	const float step = std::max(u->moveType->GetMaxSpeed(), LAND_MIN_SPEED / static_cast<float>(Core::Rate::StepsPerSecond()));   // elmos a frame
	const CY::ApproachPos at = CY::GlideStep(u->pos.x, u->pos.y, u->pos.z, deck.x, deck.y, deck.z, step);
	const int32_t f = gs->GetLuaSimFrame();
	const auto due = state.settle.find(a);
	switch (CY::DeckTurn(state.Inbound(c, a), carrier->IsUnderWater(), at.there, f, due != state.settle.end() ? due->second : f)) {
		case CY::DeckStep::BreakOff: Leave(a); return;
		case CY::DeckStep::Descend: break;
		case CY::DeckStep::Store:
			state.settle.erase(a);
			state.landing.erase(a);
			Store(c, a);
			if (!state.carrierOf.count(a)) u->DisableScriptMoveType();
			else {
				Cues::Raise("carrier_land", c);
				UnitScripts::DeckUsed(c);
			}
			return;
	}
	static_cast<CScriptMoveType*>(u->moveType)->SetPosition(float3(at.x, at.y, at.z));
}

// the dock order each step; remove: it is done
void Carry::Fallback(const OrderIn& o, bool& remove) {
	remove = true;
	CUnit* u = Unit(o.unit);
	if (u == nullptr || u->isDead) return;
	int32_t pad = o.params.empty() ? state.Destination(o.unit) : static_cast<int32_t>(o.params[0]);
	if (o.params.empty() && pad < 0) pad = FindPad(o.unit, CY::PadSearch::DockOrder);
	if (!IsPad(pad) || pad == o.unit || Unit(pad)->team != u->team || u->GetTransporter() != nullptr) return;
	// DS-000043 (PARITY:CUnitRefuel::Execute): a platform with an order of its own ends the Dock, landing or docked on a
	// pad included; an aircraft already stored in a carrier stays stored
	if (const CUnit* p = Unit(pad); !state.carrierOf.count(o.unit)
		&& !CY::PlatformFree(p->commandAI->commandQue.size(), p->IsUnderWater(), false)) {
		Leave(o.unit);
		state.CancelArrival(o.unit);
		return;
	}
	if (state.Redirected(o.unit, pad)) Leave(o.unit);   // DS-000157 (PARITY:CUnitRefuel): a Dock on another platform ends this landing
	if (state.landing.count(o.unit)) { remove = false; return; }   // flying down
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
		Land(pad, o.unit);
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
	if (o.id == CMD_DOCK && o.player) AnswerDock(o.unit);
	// DS-000257: the cargo's own load order meets the same checks as a Dock or a carrier's load; refused, the unit keeps its orders
	int32_t recall = -1;   // DESIGN: -1 none
	if (o.id == CMD_LOAD_ONTO && o.params.size() == 1) {
		CUnit* u = Unit(o.unit);
		const CUnit* p = Unit(static_cast<int32_t>(o.params[0]));
		if (u != nullptr && p != nullptr && p != u && p->team == o.team) {
			const Def& d = state.Of(p->unitDef->id);
			CY::Onto way = CY::LoadOnto(ClassOf(p->unitDef->id, o.def), d.storage.has_value());
			if (way == CY::Onto::Land && o.shift && state.padOf.count(o.unit)) way = CY::Onto::Dock;   // held on a pad now: it waits in the queue
			if (way == CY::Onto::Refuse || (way == CY::Onto::Land && !IsPad(p->id))) return Allow::Refuse;
			if (way == CY::Onto::Dock) {
				Order(*u, CMD_DOCK, {static_cast<float>(p->id)}, o.shift ? SHIFT_KEY : 0);
				return Allow::No;
			}
			if (way == CY::Onto::Land) recall = p->id;
		}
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
	if (recall >= 0) {
		Recall(recall, *Unit(o.unit), o.shift);
		return Allow::No;
	}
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
			if (!LetGo(a)) Leave(a);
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
	state.patrolSince.erase(u);
	state.lowDue.erase(u);
	state.settle.erase(u);
	PlatformChanged(u);
}

bool CarryPads::LetGo(int32_t unit) {
	Carry* r = Carry::Find();
	return r != nullptr && r->LetGo(unit);
}

} // namespace KT1
