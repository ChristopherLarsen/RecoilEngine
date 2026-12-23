/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: fuel, repair, the empty tank and idle landing, as spc_staging.lua has them.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Projectiles/HitBox.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/HoverAirMoveType.h"
#include "Sim/MoveTypes/StrafeAirMoveType.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/StringHash.h"
#include "System/float4.h"

namespace KT1 {

namespace CY = Core::Carry;
using namespace CarryWorld;

namespace {
constexpr int32_t CMD_DOCK = 39500;             // DESIGN: the custom orders of spc_staging.lua
constexpr float HEAD_REACH = 12;                // PLACEHOLDER (three dock reaches of 4; spc_staging.lua), map units
constexpr float CARRIER_REFUEL_RATE = 30.0f;    // KT1 lint: allow frame-literal DESIGN (T47 2026-11-09; spc_staging.lua): a rate, not frames
constexpr float CARRIER_REPAIR_AMOUNT = 500;    // DESIGN (T47 2026-11-09; spc_staging.lua)
// MOV-PAR M-1 (parity plan 3, replaces MOV-015 v5's 6.4 s): the idle delay before an aircraft lands when its def has no
// air_idle_land_delay, seconds: near the original's 1 s for bombers and gunships and 2 s for fighters
constexpr float AIR_IDLE_LAND_DEFAULT = 1.1f;
constexpr float AIR_IDLE_LAND_FIGHTER = 1.9f;
constexpr float LANDED_HEIGHT = 8;              // DESIGN (elmos; spc_staging.lua IdleLand)
constexpr float QUEUE_LOOK_S = 1.0f / 6;        // DESIGN (spc_staging.lua H.Every(1 / 6))
constexpr float AWAY = 2;                       // DESIGN (elmos beside it; spc_staging.lua UnitDamaged)
constexpr float LEAST_ACCEL = 1e-6f;            // DESIGN (spc_staging.lua Penalise)

// DESIGN: the codes of the fuel rule's events (KT1Fuel.cpp)
enum FuelEvent : int { EMPTY = 1, FUEL_AGAIN = 2, LOW = 3, GAUGE = 4, GONE = 5 };   // DESIGN as above
constexpr size_t EVENT = 3;                     // DESIGN: numbers in a fuel event

// the move type values R10 scales, sorted as the Lua walks them
enum Key : size_t { ACC, DEC, MAX_SPEED, WANTED_SPEED, CLIMB, COMBAT_TURN, RISE_90, RESPONSE, TURN };
constexpr const char* KEYS[CY::MOVE_KEYS] = {"accRate", "decRate", "maxSpeed", "maxWantedSpeed", "supcomClimbRate", "supcomCombatTurnRate",
	"supcomRise90", "supcomSpeedResponse", "turnRate"};

float Factor(size_t k, const CY::Empty& e) {
	switch (k) {
		case MAX_SPEED: case WANTED_SPEED: return e.speed;
		case TURN: case COMBAT_TURN: return e.turn;
		case RISE_90: return 1.0f / std::max(LEAST_ACCEL, e.accel);
		default: return e.accel;
	}
}

// Spring.GetUnitMoveTypeData of those values
CY::MoveValues Values(const CUnit& u, const CY::Def& d) {
	CY::MoveValues v;
	v[MAX_SPEED] = u.moveType->GetMaxSpeed() * GAME_SPEED;
	v[WANTED_SPEED] = u.moveType->GetMaxWantedSpeed() * GAME_SPEED;
	if (const auto* h = dynamic_cast<const CHoverAirMoveType*>(u.moveType)) {
		v[TURN] = h->turnRate;
		v[ACC] = h->accRate;
		v[DEC] = h->decRate;
	}
	if (const auto* s = dynamic_cast<const CSupComAirMoveType*>(u.moveType)) {
		v[RISE_90] = s->GetRise90();
		v[CLIMB] = s->GetClimbRate();
		v[RESPONSE] = s->GetSpeedResponse();
		v[COMBAT_TURN] = s->GetCombatTurnRate();
	}
	if (!v[RISE_90]) v[RISE_90] = d.rise90;
	if (!v[CLIMB]) v[CLIMB] = d.climbRate;
	if (!v[COMBAT_TURN]) v[COMBAT_TURN] = d.combatTurn;
	return v;
}

// MOV-PAR M-1: a fighter has weapons and every one of them may target only air units
bool Fighter(const UnitDef& ud) {
	if (ud.weapons.empty()) return false;
	for (const UnitDefWeapon& w : ud.weapons) {
		const std::vector<std::string> names = CCategoryHandler::Instance()->GetCategoryNames(w.onlyTargetCat);
		if (names.empty()) return false;
		for (const std::string& n : names)
			if (n != "air" && n != "AIR") return false;
	}
	return true;
}

// MOV-PAR M-1: the idle landing delay of an aircraft, seconds: its def's, else the default for its kind
float IdleDelay(const CUnit& u, const CY::Def& d) {
	return d.idleLand.value_or(Fighter(*u.unitDef) ? AIR_IDLE_LAND_FIGHTER : AIR_IDLE_LAND_DEFAULT);
}

bool Landed(const CUnit& u) {
	const auto* a = u.UsingScriptMoveType() ? nullptr : dynamic_cast<const AAirMoveType*>(u.moveType);
	return a != nullptr && a->aircraftState == AAirMoveType::AIRCRAFT_LANDED;
}

// MOV-015 v5: an aircraft's landing-cycle phase from its move type (hovering and crashing count as flying)
CY::AirPhase PhaseOf(const AAirMoveType& a) {
	switch (a.aircraftState) {
		case AAirMoveType::AIRCRAFT_LANDING: return CY::AirPhase::Landing;
		case AAirMoveType::AIRCRAFT_LANDED: return CY::AirPhase::Landed;
		case AAirMoveType::AIRCRAFT_TAKEOFF: return CY::AirPhase::TakeOff;
		default: return CY::AirPhase::Flying;
	}
}


template<class Map> std::vector<int32_t> KeysOf(const Map& m) {
	std::vector<int32_t> keys;
	for (const auto& [k, v] : m) keys.push_back(k);
	return keys;
}

// a request for energy alone
void AskEnergy(int32_t team, float energy, Economy::ConsumerId consumer, uint32_t tag) {
	static const Core::SimHost::EventBatch& NONE = *new Core::SimHost::EventBatch();   // never destroyed (mimalloc at exit)
	const SimContext c{gs->GetLuaSimFrame(), Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), NONE, false};
	Core::Economy::Amounts amount;
	amount.e = energy;
	Economy::Request(c, team, amount, consumer, Core::Economy::NO_UNIT, tag);
}
} // namespace

float Carry::CarrierRefuel(int32_t c) const {
	const CUnit* u = Unit(c);
	return u != nullptr ? state.Of(u->unitDef->id).refuel.value_or(CARRIER_REFUEL_RATE) : CARRIER_REFUEL_RATE;
}
float Carry::CarrierRepairRate(int32_t c) const {
	const CUnit* u = Unit(c);
	const float r = u != nullptr ? state.Of(u->unitDef->id).repairAmount : 0.0f;
	return r > 0 ? r : CARRIER_REPAIR_AMOUNT;
}

// MOV-015 v5 (AirUnit.lua OnMotionVertEventChange): poll each aircraft's move type and act on the landing-cycle edges the
// Core hands back. Touchdown reverts the collision volume to the def's ground shape (KT1Commander.cpp's quad-field dance);
// leaving the ground restores the def's flying sphere where it has one. Entering the descent only records the stop-loop
// intent: KT1 has no per-unit loop door and no air def defines one, so no sound is added here.
void Carry::LandedFrame() {
	for (const CUnit* active : unitHandler.GetActiveUnits()) {
		if (!active->unitDef->canfly || active->UsingScriptMoveType()) continue;
		const auto* a = dynamic_cast<const AAirMoveType*>(active->moveType);
		if (a == nullptr) continue;
		CUnit* u = Unit(active->id);
		if (u == nullptr) continue;
		const CY::AirEdge edge = state.AirStep(u->id, u->unitDef->id, PhaseOf(*a));
		// DS-000057: a hit_land def's landed box and flight sphere are HitLand's (HIT-LAND); only the phase is tracked here
		if (!KT1::Core::Projectiles::CarrySetsAirShape(u->unitDef->customParams.count("hit_land") != 0)) continue;
		switch (edge.action) {
			case CY::AirAction::StopLoop: break;   // Core only, see above
			case CY::AirAction::Land: {
				quadField.RemoveUnit(u);
				u->collisionVolume = u->unitDef->collisionVolume;   // KT1 lint: allow direct-write the landed shape is the def's ground volume
				u->collisionVolume.InitDefault(float4(u->model != nullptr ? u->model->radius : u->radius, u->model != nullptr ? u->model->height : u->height,
					static_cast<float>(u->xsize * SQUARE_SIZE), static_cast<float>(u->zsize * SQUARE_SIZE)));   // KT1 lint: allow direct-write as Unit.cpp specialises the def's defaults at creation
				quadField.MovedUnit(u);
				break;
			}
			case CY::AirAction::TakeOff:
				if (edge.sphere) {
					quadField.RemoveUnit(u);
					u->collisionVolume.InitSphere(*edge.sphere);   // KT1 lint: allow direct-write the flying shape is the def's sphere
					quadField.MovedUnit(u);
				}
				break;
			case CY::AirAction::None: break;
		}
	}
}

// MOV-015 R3: the fork's idle landing delay, else the engine's idle mode (idleFallback)
bool Carry::IdleLand(int32_t a, float seconds) {
	CUnit* u = Unit(a);
	static constexpr char KEY[] = "supcomIdleLandDelay";
	if (u != nullptr && (dynamic_cast<CHoverAirMoveType*>(u->moveType) != nullptr || dynamic_cast<CStrafeAirMoveType*>(u->moveType) != nullptr)
		&& u->moveType->SetMemberValue(spring::LiteHash(KEY, sizeof(KEY) - 1, 0), &seconds)) return true;
	++state.idleLandFailures;
	state.idleFallback.insert(a);
	if (u == nullptr) return false;
	const bool onGround = u->pos.y - std::max(CGround::GetHeightReal(u->pos.x, u->pos.z), 0.0f) < LANDED_HEIGHT;
	const bool landed = onGround || Landed(*u);
	// DESIGN: -1 never lands idle; MOV-PAR M-1: any delay >= 0 lands (the engine idle mode has no delay)
	if (seconds >= 0 || (seconds == -1.0f && !landed)) Order(*u, CMD_IDLEMODE, {seconds == -1.0f ? 0.0f : 1.0f});
	return false;
}

// MOV-015 v5 R3d: the original's ShouldHoverInsteadOfLand, pushed to the move type as the height to hold in the idle
// lowering. Loading: the front load or unload order, or a carrier's pending list. Loaded: what the cargo books or the
// engine hold aboard (a non-slot transport's transportees, View). No def height, or neither: 0, so it lands as before.
void Carry::HoverHold(int32_t t) {
	CUnit* u = Unit(t);
	if (u == nullptr) return;
	const Def& d = state.Of(u->unitDef->id);
	const int32_t front = FrontId(*u);
	const bool order = front == CMD_LOAD_UNITS || front == CMD_LOAD_ONTO || front == CMD_UNLOAD_UNIT || front == CMD_UNLOAD_UNITS;
	const auto pend = state.pending.find(t);
	const bool loading = order || (pend != state.pending.end() && !pend->second.empty());
	const int32_t loaded = state.StoredCount(t) + static_cast<int32_t>(View(*u).aboard.size());
	const bool hover = CY::HoverInsteadOfLand(d.transportHoverHeight, loading, loaded);
	const bool held = SetMove(t, "supcomTransportHoverHeight", hover ? d.transportHoverHeight : 0.0f);
	if (held && hover) hoverHeld.insert(t);
	else hoverHeld.erase(t);
}

// MOV-015 v5: the hover height follows the books every cargo frame, so a change no event reports ends it at once (the last
// unload order popping after its UnitUnloaded, a launch, a destroyed load); after a load the tracked set is found again
// from the units, a superset of those whose move type still holds a height
void Carry::HoverRefresh() {
	if (hoverRebuild) {
		hoverRebuild = false;
		hoverHeld.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits())
			if (state.Of(u->unitDef->id).transportHoverHeight > 0) hoverHeld.insert(u->id);
	}
	const std::vector<int32_t> ids(hoverHeld.begin(), hoverHeld.end());
	for (const int32_t t : ids) {
		if (Unit(t) == nullptr) hoverHeld.erase(t);
		else HoverHold(t);
	}
}

const char* Carry::MoveKey(size_t k) { return KEYS[k]; }

// the one saved unaided pair of speeds (max, wanted; elmos a second): captured at the first touch by either the tank
// penalty or a cargo change, from the books' unaided values where there are any, else from the move type as it stands
std::array<float, 2> Carry::SpeedBase(const CUnit& u) {
	const auto it = state.speedBase.find(u.id);
	if (it != state.speedBase.end()) return it->second;
	std::array<float, 2> base{u.moveType->GetMaxSpeed() * GAME_SPEED, u.moveType->GetMaxWantedSpeed() * GAME_SPEED};
	const auto pick = [&base, &u](const std::map<int32_t, CY::MoveValues>& m) {
		const auto at = m.find(u.id);
		if (at == m.end()) return;
		if (at->second[MAX_SPEED]) base[0] = *at->second[MAX_SPEED];
		if (at->second[WANTED_SPEED]) base[1] = *at->second[WANTED_SPEED];
	};
	pick(state.restoring);
	pick(state.emptied);   // the emptied values win, as Restore's pending takes them over the restoring ones
	state.speedBase[u.id] = base;
	return base;
}

void Carry::Penalise(int32_t a) {   // SPC-012 v6 R10
	IdleLand(a, 0);
	CY::MoveValues saved;
	if (const CUnit* u = Unit(a)) {
		const Def& d = state.Of(u->unitDef->id);
		const CY::MoveValues now = Values(*u, d);
		const std::array<float, 2> base = SpeedBase(*u);
		const float cargo = CargoFactorOf(a);
		for (size_t k = 0; k < CY::MOVE_KEYS; ++k) {
			if (!now[k] || (k == RISE_90 && !d.winged) || (k == RESPONSE && d.winged)) continue;
			const bool speed = k == MAX_SPEED || k == WANTED_SPEED;
			const float at = speed ? (k == MAX_SPEED ? base[0] : base[1]) : *now[k];   // the books hold the unaided speed for the two speed keys
			const float f = Factor(k, state.empty) * (speed ? cargo : 1.0f);
			if (SetMove(a, KEYS[k], at * f)) saved[k] = at;   // not taken: nothing to restore
		}
	}
	const auto left = state.restoring.find(a);   // a value still to be put back is the base, not the slowed one
	if (left != state.restoring.end()) {
		for (size_t k = 0; k < CY::MOVE_KEYS; ++k)
			if (saved[k] && left->second[k]) saved[k] = left->second[k];
		state.restoring.erase(left);
	}
	state.emptied[a] = saved;
}

void Carry::Restore(int32_t a) {
	// MOV-PAR M-1: fuel no longer stops idle landing; the aircraft goes back to its own delay (was -1, never lands idle)
	if (const CUnit* u = Unit(a)) IdleLand(a, IdleDelay(*u, state.Of(u->unitDef->id)));
	CY::MoveValues pending;
	const auto r = state.restoring.find(a);
	if (r != state.restoring.end()) pending = r->second;
	const auto e = state.emptied.find(a);
	if (e != state.emptied.end()) {
		for (size_t k = 0; k < CY::MOVE_KEYS; ++k)
			if (e->second[k]) pending[k] = e->second[k];
		state.emptied.erase(e);
	}
	bool left = false;
	for (size_t k = 0; k < CY::MOVE_KEYS; ++k) {
		if (!pending[k]) continue;
		const float at = (k == MAX_SPEED || k == WANTED_SPEED) ? *pending[k] * CargoFactorOf(a) : *pending[k];
		if (SetMove(a, KEYS[k], at)) pending[k].reset();
		else left = true;
	}
	if (left) state.restoring[a] = pending;
	else state.restoring.erase(a);
}

// SPC-012 v9 R8: below the low fraction an aircraft on patrol returns; 11-079: a guarding one too
static KT1::Core::Carry::DockFront DockFrontOf(int32_t id) {
	using KT1::Core::Carry::DockFront;
	if (id == CMD_PATROL) return DockFront::Patrol;
	if (id == CMD_FIGHT) return DockFront::Fight;
	if (id == CMD_GUARD) return DockFront::Guard;
	if (id == CMD_MOVE) return DockFront::Move;
	return DockFront::Other;
}

bool Carry::MayBreakOff(const CUnit& u) const {
	if (u.commandAI == nullptr) return false;
	const auto& queue = u.commandAI->commandQue;
	if (queue.empty()) return false;
	size_t i = 0;
	while (FrontId(u, i) != 0 && FrontId(u, i) != CMD_PATROL) ++i;
	// A guard following a moving unit has an internal MOVE ahead of GUARD.
	return CY::BreaksOffToPad(DockFrontOf(FrontId(u)), FrontId(u, i) != 0, queue.front().IsInternalOrder(), FrontId(u, 1) == CMD_GUARD);
}

void Carry::LowDock(int32_t a, int32_t pad) {
	CUnit* u = Unit(a);
	if (u == nullptr || u->isDead || !state.Of(u->unitDef->id).canDock || u->GetTransporter() != nullptr
		|| state.carrierOf.count(a) || state.padOf.count(a) || !MayBreakOff(*u)) return;
	if (pad < 0) pad = FindPad(a, CY::PadSearch::LowFuel);
	if (pad >= 0) Order(*u, CMD_INSERT, {0.0f, static_cast<float>(CMD_DOCK), 0.0f, static_cast<float>(pad)}, ALT_KEY);   // the patrol or guard stays behind it
}

// ORD-004 v14 R9 (DS-000011): a badly damaged aircraft on patrol (11-079: or guard) goes to a pad near enough; an enemy in
// sight does not stop it (the pad check comes before the enemy check, as faf-re CUnitPatrolTask/Unit::FindPlatform)
void Carry::DamagedDock() {
	if (!state.autoDock || !(config.patrolDockHealth > 0)) return;
	std::vector<int32_t> hurt;   // collected first: the order changes nothing in the list walked, but may later
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (!u->unitDef->canfly || u->beingBuilt || u->health > config.patrolDockHealth * u->maxHealth) continue;
		if (!state.Of(u->unitDef->id).canDock || state.padOf.count(u->id) != 0 || state.carrierOf.count(u->id) != 0) continue;
		if (!MayBreakOff(*u)) continue;   // a patrol runs as an internal FIGHT in front of it; 11-079: a guard too
		hurt.push_back(u->id);
	}
	for (const int32_t a : hurt) {
		const int32_t pad = FindPad(a, CY::PadSearch::Damage);
		if (CY::DamagedDocks(true, pad >= 0, false)) LowDock(a, pad);
	}
}

void Carry::FuelStep() {
	std::map<int32_t, float> now;
	for (const auto& [a, pad] : state.padOf) {
		const CUnit* p = Unit(pad);
		now[a] = p != nullptr ? state.Of(p->unitDef->id).refuel.value_or(0.0f) : 0.0f;   // R5: the pad multiplier
	}
	for (const auto& [a, c] : state.carrierOf) now.emplace(a, CarrierRefuel(c));
	for (const auto& [a, m] : now) {
		const auto it = state.dockSent.find(a);
		if (it != state.dockSent.end() && it->second == m) continue;
		FuelApi::Dock(a, m);
		// PARITY: lua/sim/units/AirUnit.lua:78-79 (OnStartRefueling; faf-re CUnitMotion.cpp:4737-4740: once a stay, with room in the tank)
		if (it == state.dockSent.end() && m > 0.0f && FuelApi::Short(a) && !Cues::Opted(a, "snd_refuel", "0")) Cues::Raise("refuel", a);
		state.dockSent[a] = m;
	}
	std::erase_if(state.dockSent, [&now](const auto& x) {
		if (now.count(x.first) != 0) return false;
		if (Unit(x.first) != nullptr) FuelApi::Dock(x.first, -1.0f);   // DESIGN: below 0 not docked
		return true;
	});
	FuelApi::Run();
	FuelEvents();
}

void Carry::FuelEvents() {
	const std::vector<float> ev = FuelApi::TakeEvents();
	for (size_t i = 0; i + EVENT <= ev.size(); i += EVENT) {
		const int32_t a = static_cast<int32_t>(ev[i + 1]);
		switch (static_cast<int>(ev[i])) {
			case GAUGE: if (CUnit* u = Unit(a)) Param(*u, "spc_fuel", ev[i + 2], false); break;   // DESIGN: kind, unit, value
			case EMPTY: if (state.emptied.count(a) == 0) Penalise(a); break;
			case FUEL_AGAIN: if (state.emptied.count(a) != 0) Restore(a); break;
			case LOW: if (state.autoDock && state.padOf.count(a) == 0) state.lowDue.insert(a); break;   // sent on the patrol's check
			case GONE: state.emptied.erase(a); state.repairDue.erase(a); break;
			default: break;
		}
	}
}

void Carry::Apply(const CY::Ask& ask, float share) {
	state.Settled(ask, FPS);
	CUnit* u = Unit(ask.unit);
	if (u == nullptr || u->isDead) return;
	SetHealth(*u, std::min(ask.maxHealth, u->health + ask.rate * ask.part * share / static_cast<float>(FPS)));
}

void Carry::Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
	Carry& r = *static_cast<Carry*>(self);
	const auto it = r.state.asks.find(static_cast<int32_t>(tag));
	if (it == r.state.asks.end()) {
		// Tag zero is the attach draw. Other missing requests were canceled on release or loss.
		if (tag != 0) Economy::Running()->Done(false);
		return;
	}
	const CY::Ask ask = it->second;
	r.state.asks.erase(it);
	r.Apply(ask, r.state.Bank(ask.unit, share));   // a short grant stalls the step until it is paid in full, as the original
}

// health at `rate` a second for `energy` a second (0: free); a shortage scales it by the share (SPC-012 R9, SPC-015 R2a)
void Carry::Repair(int32_t a, int32_t team, float rate, float energy, float health, float maxHealth) {
	const float sps = static_cast<float>(FPS);
	CY::Ask ask{a, rate, 1.0f, maxHealth};
	if (energy > 0) ask.part = state.RepairPart(a, health, maxHealth, rate / sps);
	if (ask.part <= 0) return;
	if (!(energy > 0)) { Apply(ask, 1.0f); return; }
	state.Asked(a, rate * ask.part / sps);
	const int32_t tag = state.nextAsk++;
	state.asks[tag] = ask;
	AskEnergy(team, energy * ask.part / sps, consumer, static_cast<uint32_t>(tag));
}

void Carry::RepairStored() {   // SPC-015 v7 R2a: a carrier services what it holds as a pad does
	for (const auto& [c, list] : state.stored) {
		const CUnit* carrier = Unit(c);
		if (carrier == nullptr) continue;
		const float amount = CarrierRepairRate(c), energy = state.Of(carrier->unitDef->id).repairEnergy;
		for (const int32_t a : list) {
			const CUnit* u = Unit(a);
			if (u == nullptr || u->team != carrier->team || u->buildProgress < 1 || !(u->health < u->maxHealth - CY::EPS_HEALTH)) continue;
			Repair(a, carrier->team, amount, energy, u->health, u->maxHealth);
		}
	}
}

void Carry::RepairDocked() {   // SPC-012 R5, R9
	const std::vector<int32_t> due(state.repairDue.begin(), state.repairDue.end());
	for (const int32_t a : due) {
		const CUnit* u = Unit(a);
		const auto at = state.padOf.find(a);
		if (u == nullptr || at == state.padOf.end()) {
			state.repairDue.erase(a);
			continue;
		}
		if (u->beingBuilt) continue;                                            // a carrier holds its fighter from the first frame
		const CUnit* pad = Unit(at->second);
		const Def& d = state.Of(pad != nullptr ? pad->unitDef->id : -1);        // DESIGN: -1 no def
		if (d.repairEnergy > 0 && state.extraDue.erase(a) != 0) AskEnergy(u->team, d.repairEnergy / state.repairSteps, consumer, 0);   // the attach step's extra draw
		if (u->health < u->maxHealth - CY::EPS_HEALTH) Repair(a, u->team, d.repairAmount > 0 ? d.repairAmount : u->maxHealth, d.repairEnergy, u->health, u->maxHealth);
		else state.repairDue.erase(a);
	}
}

void Carry::ServeQueues() {   // SPC-012 R1: a freed slot goes to the first waiting aircraft at once
	for (const int32_t pad : KeysOf(state.waiting)) {
		const int32_t head = PickWaiting(pad);
		if (head < 0 || !Fits(pad, head)) continue;
		const float3 d = Unit(pad)->pos - Unit(head)->pos;
		const float reach = HEAD_REACH * MU;
		if (d.x * d.x + d.z * d.z > reach * reach) continue;
		Land(pad, head);   // DS-000090: it reserves the slot, glides down and settles; the refuel starts only then
	}
}

void Carry::PadsFrame(int32_t f) {
	for (const int32_t a : KeysOf(state.restoring)) {
		if (Unit(a) != nullptr) Restore(a);
		else state.restoring.erase(a);
	}
	while (!state.callDue.empty()) {
		const std::array<int32_t, 2> c = state.callDue.back();
		state.callDue.pop_back();
		state.callBusy.erase(c[0]);
		CUnit* t = Unit(c[0]);
		if (t != nullptr && Unit(c[1]) != nullptr) Order(*t, CMD_LOAD_UNITS, {static_cast<float>(c[1])});
	}
	if (f % Core::Rate::Every(QUEUE_LOOK_S) == 0) DamagedDock();
	for (const int32_t pad : KeysOf(state.waiting)) {
		auto& w = state.waiting.at(pad);
		std::erase_if(w, [this, pad](int32_t a) {
			return !IsPad(pad) || !ActiveDock(pad, a) || Unit(a)->team != Unit(pad)->team;
		});
		if (w.empty()) state.waiting.erase(pad);
	}
	for (const int32_t a : KeysOf(state.padOf)) {
		const int32_t pad = state.padOf.at(a);
		const CUnit* u = Unit(a);
		if (!IsPad(pad) || u == nullptr || u->team != Unit(pad)->team ||
			(!ActiveDock(pad, a) && !Needs(a) && (state.Of(u->unitDef->id).fuelCap > 0 || FrontId(*u) != 0))) Leave(a);
		else state.CheckPadRepair(a, u->health, u->maxHealth);
	}
	LandingFrame();
	LowDueFrame(f);
	ServeQueues();
	FuelStep();
	RepairStored();
	RepairDocked();
}

void Carry::Created(int32_t u, int32_t def) {
	const Def& d = state.Of(def);
	const CUnit* unit = Unit(u);
	if (unit == nullptr) return;
	if (d.fuelCap > 0) {
		FuelApi::Created(u);                                                    // a reused id starts fresh
		FuelApi::Set(u, d.fuelCap);                                             // SPC-012 R3: a new aircraft starts full
	}
	// MOV-PAR M-1: every aircraft lands when idle, fuelled or not (was -1, never, for fuelled ones: MOV-015 v5 R3)
	if (unit->unitDef->canfly) {
		IdleLand(u, IdleDelay(*unit, d));                                       // R3b
		HoverHold(u);                                                           // MOV-015 v5 R3d
	}
}

// MOV-015 v5 R3c: a landed aircraft that takes damage leaves the ground as an order would take it
void Carry::Damaged(int32_t id, float damage) {
	CUnit* u = Unit(id);
	if (!(damage > 0) || u == nullptr || !u->unitDef->canfly || state.padOf.count(id) != 0 || u->GetTransporter() != nullptr) return;
	if (!Landed(*u) || u->beingBuilt || state.carrierOf.count(id) != 0) return;
	Order(*u, CMD_MOVE, {u->pos.x + AWAY, u->pos.y, u->pos.z});
}

// MOV-015 v5 R3c: an order to a fuelled fallback aircraft restored its fly-when-idle mode. MOV-PAR M-1: fuelled aircraft
// land when idle too, so an order changes nothing now
// the patrol's start is the phase of its low-fuel check (a new patrol task in the original)
void Carry::Ordered(int32_t unit, int32_t cmd) {
	if (cmd == CMD_PATROL) state.patrolSince[unit] = gs->GetLuaSimFrame();
}

// below the low fraction the aircraft breaks off only when the original's patrol task would look (CUnitPatrolTask
// Execute, every 7 ticks): the return lands between about 0.193 and 0.187 of a 0.2 line, not on the first sample below
void Carry::LowDueFrame(int32_t f) {
	for (const int32_t a : std::vector<int32_t>(state.lowDue.begin(), state.lowDue.end())) {
		const CUnit* u = Unit(a);
		float fuel = 0;
		const float cap = u != nullptr ? state.Of(u->unitDef->id).fuelCap : 0.0f;
		if (u == nullptr || u->isDead || !state.autoDock || state.padOf.count(a) || state.landing.count(a) || state.carrierOf.count(a)
			|| !(cap > 0) || !FuelApi::Get(a, fuel) || fuel >= state.lowFuel * cap) { state.lowDue.erase(a); continue; }
		const auto since = state.patrolSince.find(a);
		if (!CY::PatrolCheckDue(f, since != state.patrolSince.end() ? since->second : 0)) continue;
		LowDock(a);
		if (FrontId(*u) == CMD_DOCK) state.lowDue.erase(a);
	}
}

} // namespace KT1
