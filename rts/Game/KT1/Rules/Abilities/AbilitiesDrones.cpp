/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: stations, drones, their carriers and the sacrifice, as spc_abilities.lua has them.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "Game/KT1/Core/Abilities/PodPay.h"
#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"   // KT1 lint: allow sim-draw-include the dock pieces are sim geometry
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/ScriptMoveType.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace {
constexpr float ORBIT = 40;          // DESIGN (spc_abilities.lua DRONE_ORBIT): elmos from the job the drones keep
constexpr float NEAR = 8, TURN = 0.5f, SLACK = 64, STOP_AT = 0.84f, REACH_MU = 3.15f;   // DESIGN (spc_abilities.lua; 10-005 near: 0.8 and 3)
constexpr float WALKING = Core::PerStep::Speed(0.01f, GAME_SPEED);   // DESIGN (spc_abilities.lua): elmos a step of 30 a second above which a target walks
constexpr float OUT_X = 20, OUT_Y = 30;   // DESIGN (spc_abilities.lua SpawnCmdDrone), elmos. KT1 lint: allow frame-literal a distance
constexpr float LOOK_S = 0.5f;       // DESIGN (spc_abilities.lua H.Every(0.5))
constexpr float TICK_S = 0.1f;       // PARITY:faf-re CUnitPodAssist.cpp:338-352: a pod looks for work each tick of the original
constexpr int32_t REFUSE = 2;        // DESIGN: the answer's code

bool Building(const CUnit* u) { return u != nullptr && u->buildProgress < 1; }
// SPC-007: ownership or the unit behind a queued target id can change while the donor approaches.
bool SacrificeSite(const AB::Def& donor, const CUnit* u, const CUnit* site, bool upgrading = false) {
	return !u->isDead && !u->beingBuilt && site != nullptr && !site->isDead && site != u && AB::CanSacrifice(donor, site->allyteam == u->allyteam, site->unitDef->IsAirUnit(), Building(site), upgrading, site->health < site->maxHealth);
}
int32_t OrderOf(AB::AssistKind kind) { return kind == AB::AssistKind::Reclaim ? CMD_RECLAIM : CMD_REPAIR; }

const CFeature* ReclaimFeature(const AB::Work& work) {
	const int32_t id = static_cast<int32_t>(work.target) - static_cast<int32_t>(unitHandler.MaxUnits());
	if (work.id != CMD_RECLAIM || id < 0) return nullptr;
	const CFeature* feature = featureHandler.GetFeature(id);
	return feature != nullptr && !feature->deleteMe && feature->def->reclaimable ? feature : nullptr;
}

AB::PodControl Control(const CCommandQueue& queue, const AB::Work* work) {
	const Command& head = queue.front();
	return AB::PodQueue(work, head.IsInternalOrder(), head.GetNumParams(),
		{head.GetID(), head.GetNumParams() == 1 ? head.GetParam(0) : 0.0f}, queue.size() > 1);
}

bool PlayerControls(CUnit& drone, const AB::Work* work) {
	const auto& queue = Doors::Queue(drone);
	if (queue.empty()) return false;
	const auto control = Control(queue, work);
	if (control == AB::PodControl::WithdrawHead)
		Doors::Order(drone, CMD_REMOVE, {static_cast<float>(queue.front().GetTag())});
	return control != AB::PodControl::Automatic;
}

bool WorkingOn(const CUnit& drone, const AB::Work& work) {
	const auto& queue = Doors::Queue(drone);
	return !queue.empty() && Control(queue, &work) != AB::PodControl::Player;
}

// Withdraw only the station's own order. A player's replacement or queued follow-up stands.
void Withdraw(AB::Station& station) {
	std::map<int32_t, AB::Work> previous;
	previous.swap(station.given);
	for (const auto& [id, work] : previous) {
		CUnit* drone = Doors::Living(id);
		if (drone != nullptr && WorkingOn(*drone, work))
			Doors::Order(*drone, CMD_REMOVE, {static_cast<float>(Doors::Queue(*drone).front().GetTag())});
	}
}
float Count(size_t n) { return static_cast<float>(n); }
// RR-12: a drone with no order flies to a point; on our air type a goal with no order behind it is dropped unless it is kept
void FlyTo(CUnit& drone, float x, float y, float z) {
	Doors::Goal(drone, x, y, z, NEAR);
	if (auto* air = dynamic_cast<CSupComAirMoveType*>(drone.moveType)) air->KeepRuleGoal();   // KT1 lint: allow direct-write as Doors::Goal
}
// V19: dock k (from 1) of a station is its model's piece drone<k>; a model without it, the top of the station
float3 DockPos(const CUnit& station, int32_t k) {
	const std::string name = "drone" + std::to_string(k);
	for (const LocalModelPiece& piece : station.localModel.pieces) {
		if (piece.original->name != name) continue;
		float3 pos, dir;
		piece.GetEmitDirPos(pos, dir);
		return station.GetObjectSpacePos(pos);
	}
	return station.pos + UpVector * station.height;
}
// A docked drone is held by script, as an aircraft on a pad is (Carry::Attach)
void Hold(CUnit& drone) {
	drone.EnableScriptMoveType();                                                   // KT1 lint: allow direct-write as Carry::Attach
	static_cast<CScriptMoveType*>(drone.moveType)->SetNoBlocking(true);
}
void Release(CUnit& drone) {
	drone.DisableScriptMoveType();                                                  // KT1 lint: allow direct-write as Carry::Leave
	drone.neutral = false;
	FlyTo(drone, drone.pos.x, drone.pos.y, drone.pos.z);   // one that never flew takes off, also for work in reach of its dock
}
// a structure's own upgrade, or a command unit's: drones help with both (11-034, SPC-008 v3)
bool UpgradeRuns(const AB::State& state, int32_t id) {
	const auto it = state.units.find(id);
	return (it != state.units.end() && it->second.task && static_cast<AB::Task>(it->second.task->kind) == AB::Task::Install)
		|| (EcoFrameApi::Active() && EcoFrameApi::Upgrading(id));
}
// PARITY:faf-re CUnitPodAssist.cpp:166-172: a whole unit that enhances or loads a missile is helped itself
bool Works(const AB::State& state, int32_t id) { return UpgradeRuns(state, id) || SiloApi::Loading(id); }
} // namespace

void Abilities::Created(int32_t id, int32_t def) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	if (state.Of(def).reach) {
		state.stationUnits.insert(id);
		Doors::Param(*u, "spc_drone_assist", 1);
	}
	if (state.Of(def).carrier && state.carriers.count(id) == 0) Register(id, def, false);   // a fixture carrier registers itself
}

bool Abilities::SpawnDrone(int32_t id) {
	const UnitDef* def = unitDefHandler->GetUnitDefByID(state.droneDef);
	CUnit* u = Doors::Unit(id);
	if (def == nullptr || u == nullptr) return false;
	// PARITY: TPodTowerUnit.lua:205-222, InitializeTower: a pod is made at its attach point and starts loose; the next Tend
	// docks it, after it has looked for work once
	const float3 at = DockPos(*u, static_cast<int32_t>(state.stations[id].drones.size()) + 1);
	const CUnit* d = Doors::Create(def, at.x, at.y, at.z, 0, u->team);
	if (d == nullptr) return false;
	state.stations[id].drones.push_back(d->id);
	state.droneOwner[d->id] = id;
	Doors::Param(*u, "spc_drones_alive", Count(state.stations[id].drones.size()));
	if (CUnit* du = Doors::Unit(d->id)) {
		Doors::Param(*du, "spc_drone_owner", static_cast<float>(id));   // port 17-131: the panel's select-drones tile finds them by it
		FlyTo(*du, at.x, at.y, at.z);   // takes off, so that work in reach of the tower is not done standing inside it
	}
	Note("no_wreck", {static_cast<float>(d->id)});
	return true;
}

void Abilities::Finished(int32_t id, int32_t def) {
	const int32_t n = state.Of(def).drones;
	if (n <= 0 || state.stations.count(id) > 0) return;
	const bool taken = state.TakeOver(id);   // SPC-016 R5: the old station's drones
	AB::Station& s = state.stations[id];
	s.want = n;
	s.serial = state.nextSerial++;
	if (taken) {
		for (const int32_t d : s.drones) {
			if (CUnit* du = Doors::Unit(d)) Doors::Param(*du, "spc_drone_owner", static_cast<float>(id));   // port 17-131: the new owner
		}
		// PARITY:SPC-016-I the finished upgrade's further drone is there at once, at no cost
		while (static_cast<int32_t>(s.drones.size()) < n && SpawnDrone(id)) {}
	} else {
		for (int32_t k = 0; k < n; ++k) SpawnDrone(id);
	}
	if (CUnit* u = Doors::Unit(id)) Doors::Param(*u, "spc_drones_alive", Count(state.stations[id].drones.size()));
}

void Abilities::HandOver(int32_t u) { state.HandOver(u); }

void Abilities::Given(int32_t id, int32_t team) {   // SPC-016 R5: a captured station's drones change side with it
	// CMD-007 R4: subsequent upgrade requests draw from the unit's current army.
	if (auto upgraded = state.units.find(id); upgraded != state.units.end()) upgraded->second.team = team;
	// A drone given separately must no longer take orders from its old owner.
	// During a whole-group transfer the owner has already changed team here.
	const auto apart = [&](const auto& owners) {
		const auto it = owners.find(id);
		if (it == owners.end()) return false;
		const CUnit* parent = Doors::Living(it->second);
		return parent == nullptr || parent->team != team;
	};
	if (apart(state.droneOwner) || apart(state.cmdDroneOwner)) DroneLost(id, true);
	const auto station = state.stations.find(id);
	const auto carrier = state.carriers.find(id);
	if (station == state.stations.end() && carrier == state.carriers.end()) return;
	const bool isStation = station != state.stations.end();
	const std::vector<int32_t> list = isStation ? station->second.drones : carrier->second.drones;
	for (const int32_t d : list) {
		CUnit* u = Doors::Unit(d);
		if (u != nullptr && u->team != team && !Doors::Give(*u, team)) DroneLost(d, true);
	}
	if (!isStation) return;
	// PARITY:15-037 a transferred engineering station arrives paused, its drones too, so the new owner's
	// economy is not drained by work it did not order; a wait order is the pause (Doors::Paused)
	const auto Pause = [](CUnit* u) { if (u != nullptr && !Doors::Paused(*u)) Doors::Order(*u, CMD_WAIT, {}); };
	Pause(Doors::Living(id));
	for (const int32_t d : list) {
		if (CUnit* drone = Doors::Living(d); drone != nullptr && drone->team == team) Pause(drone);
	}
}

void Abilities::Destroyed(int32_t id) {
	state.sacrificing.erase(id);
	state.stationUnits.erase(id);
	state.assistOff.erase(id);
	state.assistingWork.erase(id);
	DroneLost(id, false);
	CarrierGone(id);
	const auto s = state.stations.find(id);
	if (s == state.stations.end()) return;   // the station's drones go with it
	const std::vector<int32_t> list = s->second.drones;
	state.stations.erase(s);
	for (const int32_t d : list) {
		state.droneOwner.erase(d);
		if (CUnit* u = Doors::Unit(d)) Doors::KillAsHit(*u);   // PARITY: TPodTowerUnit.lua:96-106 kills them; they die where they are
	}
}

// SPC-016 R2 to R4: one missing drone at a time, its cost paid over its work at the station's build rate
void Abilities::Rebuild() {
	for (auto& [id, s] : state.stations) {
		const CUnit* u = Doors::Unit(id);
		if (u == nullptr) continue;
		const std::optional<AB::Kind>& k = state.Of(u->unitDef->id).kind;
		if (!k || !AB::StationRebuilds(static_cast<int32_t>(s.drones.size()) < s.want, u->KT1HeldAboard(), Doors::Paused(*u),
				UpgradeRuns(state, id))) continue;   // a tower upgrading itself builds no pod
		if (!s.job) s.job = 0.0f;
		if (AB::DeliverDrone(s.job, *s.job, [&] { return gs->GetLuaSimFrame() % Core::Rate::Every(LOOK_S) == 0 && SpawnDrone(id); })) continue;
		const float rate = Economy::Rate(Doors::Now(), id, u->unitDef->buildSpeed);
		const float dp = std::min(rate / k->work / FPS, 1 - *s.job - s.pend);   // SIM-RATE-001 R9
		if (!(dp > AB::LEAST)) continue;
		s.pend = s.pend + dp;
		Request({static_cast<int32_t>(AB::AskKind::Station), id, s.serial, 0, dp}, u->team, k->mass * dp, k->energy * dp);
	}
}

void Abilities::Tend(int32_t f) {
	for (auto& [id, s] : state.stations) {
		const CUnit* u = Doors::Unit(id);
		if (u == nullptr) continue;
		const std::vector<int32_t> list = s.drones;
		for (size_t k = 1; k <= list.size(); ++k) {
			const int32_t did = list[k - 1];
			CUnit* d = Doors::Living(did);
			if (d == nullptr) continue;
			const auto given = s.given.find(did);
			const CCommandQueue& orders = Doors::Queue(*d);
			const bool busy = AB::PodBusy(given != s.given.end(), orders.size(), !orders.empty() && orders.front().GetID() == CMD_WAIT);
			switch (AB::BerthOf(s.docked.count(did) > 0, busy, orders.empty(), d->pos.SqDistance2D(u->pos) <= NEAR * NEAR)) {
				case AB::Berth::Home: FlyTo(*d, u->pos.x, u->pos.y, u->pos.z); break;
				case AB::Berth::Dock: s.docked[did] = s.FreeDock(); Hold(*d); break;   // Berths() brings it down
				case AB::Berth::Launch: s.docked.erase(did); Release(*d); break;
				case AB::Berth::Keep: break;
			}
			// an upgrade it helps leaves it without an order (KeepPodAssignment): it flies there all the same
			if (given == s.given.end() || given->second.id != CMD_REPAIR || !orders.empty()) continue;
			const CUnit* host = Doors::Living(static_cast<int32_t>(given->second.target));
			if (host == nullptr) continue;
			const float a = 2 * math::PI * Count(k) / Count(list.size()) + static_cast<float>(f) / FPS * TURN;   // DESIGN: a whole turn
			FlyTo(*d, host->pos.x + ORBIT * math::cos(a), host->pos.y, host->pos.z + ORBIT * math::sin(a));
		}
	}
}

// V19: a docking drone glides down to its dock and can be targeted until it is on it. The dock is asked every step, so an
// upgraded station takes it to its own
void Abilities::Berths() {
	for (const auto& [id, s] : state.stations) {
		const CUnit* u = Doors::Unit(id);
		if (u == nullptr) continue;
		for (const auto& [did, dock] : s.docked) {
			CUnit* d = Doors::Living(did);
			if (d == nullptr || !d->UsingScriptMoveType()) continue;
			const float3 to = DockPos(*u, dock);
			const auto at = Core::Carry::GlideStep(d->pos.x, d->pos.y, d->pos.z, to.x, to.y, to.z, d->unitDef->speed / FPS);
			static_cast<CScriptMoveType*>(d->moveType)->SetPosition(float3(at.x, at.y, at.z));   // KT1 lint: allow direct-write as Carry::LandingFrame
			d->neutral = at.there;   // KT1 lint: allow direct-write as the docked command pods. PARITY: TPodTowerUnit.lua:156, 183
		}
	}
}

void Abilities::Undock(int32_t drone) {
	const auto owner = state.droneOwner.find(drone);
	if (owner == state.droneOwner.end()) return;
	const auto it = state.stations.find(owner->second);
	CUnit* d = Doors::Unit(drone);
	if (it == state.stations.end() || d == nullptr || it->second.docked.erase(drone) == 0) return;
	Release(*d);
}

// ------------------------------------------------------------------ SPC-016 command-unit carriers
void Abilities::PublishToggle(int32_t id) {
	CUnit* u = Doors::Unit(id);
	const float on = state.carriers[id].toggle ? 1.0f : 0.0f;
	if (u != nullptr) Doors::Param(*u, "spc_drone_rebuild", on);
	Note("toggle", {static_cast<float>(id), on});
}

bool Abilities::Register(int32_t id, int32_t def, bool upgraded) {
	const AB::Def& d = state.Of(def);
	if (!d.carrier) return false;
	const bool fresh = state.carriers.count(id) == 0;
	AB::Carrier& c = state.carriers[id];
	if (fresh) c.serial = state.nextSerial++;
	c.def = def;
	c.kind = d.kind;
	if (upgraded) {
		c.ownRate = true;
		if (d.command && state.values.drone) c.kind = state.values.drone;   // the command unit's drone kind stays CMD-008's
	}
	if (d.toggle) Note("toggle_desc", {static_cast<float>(id)});
	PublishToggle(id);
	return true;
}

bool Abilities::SpawnCmdDrone(int32_t id) {
	const AB::Carrier& c = state.carriers[id];
	const UnitDef* def = unitDefHandler->GetUnitDefByID(state.Of(c.def).unit);
	CUnit* u = Doors::Unit(id);
	if (def == nullptr || u == nullptr) return false;
	const CUnit* d = Doors::Create(def, u->pos.x + OUT_X, u->pos.y + OUT_Y, u->pos.z, 0, u->team);
	if (d == nullptr) return false;
	state.carriers[id].drones.push_back(d->id);
	state.carriers[id].spawned = gs->GetLuaSimFrame();
	state.cmdDroneOwner[d->id] = id;
	if (CUnit* du = Doors::Unit(d->id)) {
		Doors::Param(*du, "spc_drone_owner", static_cast<float>(id));   // port 17-131
		FlyTo(*du, u->pos.x, u->pos.y, u->pos.z);   // PARITY: the pod has no AutoLandTime (UEA0001_unit.bp Air), it is never on the ground
	}
	Note("no_wreck", {static_cast<float>(d->id)});   // R9
	Doors::Param(*u, "spc_drones_alive", Count(state.carriers[id].drones.size()));
	return true;
}

// R1, R5: the carrier now has n drone upgrades installed
void Abilities::SetUpgrades(int32_t id, int32_t n) {
	const auto it = state.carriers.find(id);
	if (it == state.carriers.end()) return;
	AB::Carrier& c = it->second;
	const int32_t old = state.Want(c);
	c.upgrades = std::max(0, n);
	const int32_t want = state.Want(c);
	while (static_cast<int32_t>(c.drones.size()) > want) {   // R5: the drones of a removed upgrade go
		const int32_t d = c.drones.back();
		c.drones.pop_back();
		state.cmdDroneOwner.erase(d);
		c.given.erase(d);
		c.docked.erase(d);
		if (CUnit* u = Doors::Unit(d)) Doors::KillAsHit(*u);   // PARITY: UEL0001_script.lua:351-356 kills them; they die where they are
	}
	if (static_cast<int32_t>(c.drones.size()) >= want) c.job.reset();
	if (want > old) c.toggle = true;                         // R2: a new drone starts with the toggle on
	for (int32_t k = old; k < want; ++k) SpawnCmdDrone(id);  // R1: a new upgrade's drone at once
	if (CUnit* u = Doors::Unit(id)) Doors::Param(*u, "spc_drones_alive", Count(c.drones.size()));
	PublishToggle(id);
}

void Abilities::SetRebuild(int32_t id, bool on) {
	const auto it = state.carriers.find(id);
	if (it == state.carriers.end() || !state.Of(it->second.def).toggle) return;
	it->second.toggle = on;
	PublishToggle(id);
}

void Abilities::DroneLost(int32_t d, bool surviving, bool retiring) {
	const auto link = state.DetachDrone(d);
	if (!link) return;
	if (surviving) {
		if (CUnit* drone = Doors::Living(d)) {
			Doors::Param(*drone, "spc_drone_owner", static_cast<float>(Doors::NO_UNIT));
			if (link->docked) {
				drone->DisableScriptMoveType();   // KT1 lint: allow direct-write a station's drone given apart leaves its dock; else nothing
				drone->neutral = false;
			}
			if (link->order && WorkingOn(*drone, *link->order))
				Doors::Order(*drone, CMD_REMOVE, {static_cast<float>(Doors::Queue(*drone).front().GetTag())});
		}
	}
	if (retiring) return;
	const int32_t owner = link->owner;
	if (!link->carrier) {
		const auto s = state.stations.find(owner);
		if (s != state.stations.end())
			if (CUnit* u = Doors::Unit(owner)) Doors::Param(*u, "spc_drones_alive", Count(s->second.drones.size()));
		return;
	}
	const auto it = state.carriers.find(owner);
	if (it == state.carriers.end()) return;
	AB::Carrier& c = it->second;
	if (CUnit* u = Doors::Unit(owner)) Doors::Param(*u, "spc_drones_alive", Count(c.drones.size()));
	const AB::Def& def = state.Of(c.def);
	if (!def.toggle || c.toggle || !def.removeUpgrade) return;
	const auto up = state.units.find(owner);                  // R2 remove_upgrade
	if (!c.ownRate) { SetUpgrades(owner, c.upgrades - 1); return; }
	if (up != state.units.end() && state.DropDroneUpgrade(up->second)) {
		PublishSlots(owner, up->second);
		Effects(owner, up->second);
	}
}

void Abilities::CarrierGone(int32_t u) {   // PARITY: UEL0001_script.lua:344, UEL0301_script.lua:132, 196: the pods are in its trash, they go with it
	const auto it = state.carriers.find(u);
	if (it == state.carriers.end()) return;
	const std::vector<int32_t> drones = it->second.drones;
	for (const int32_t d : drones) DroneLost(d, false, true);
	state.carriers.erase(u);
	for (const int32_t d : drones) if (CUnit* x = Doors::Living(d)) Doors::Kill(*x, false, false);
}

// R2, R3: one missing slot at a time per carrier
void Abilities::RebuildCmd() {
	for (auto& [id, c] : state.carriers) {
		const AB::Def& d = state.Of(c.def);
		const CUnit* u = Doors::Living(id);
		if ((d.toggle && !c.toggle) || !c.kind || static_cast<int32_t>(c.drones.size()) >= state.Want(c)
			|| u == nullptr || u->KT1HeldAboard()) continue;   // PARITY:faf-re Unit.cpp:12890: its event is paid while paused too
		if (c.job && AB::DeliverDrone(c.job, c.job->progress, [&] { return gs->GetLuaSimFrame() % Core::Rate::Every(LOOK_S) == 0 && SpawnCmdDrone(id); })) continue;
		if (!c.job || !(c.job->time > 0)) {   // the time is set when the pod starts
			float time = d.fixed;
			if (!d.fixedTime) {
				const auto up = state.units.find(id);
				const float base = !c.ownRate ? u->unitDef->buildSpeed : up != state.units.end() ? up->second.rate : 0.0f;
				const float rate = c.rate ? *c.rate : Economy::Rate(Doors::Now(), id, base);
				if (!(rate > 0)) continue;
				time = c.kind->work / rate;
			}
			if (!c.job) {
				c.job.emplace();
				c.job->serial = state.nextSerial++;
			}
			AB::PodStart(*c.job, time);
		}
		const float dp = AB::PodAsk(*c.job, FPS);
		if (!(dp > AB::LEAST)) continue;
		Request({static_cast<int32_t>(AB::AskKind::Carrier), id, c.serial, c.job->serial, dp}, u->team, c.kind->mass * dp, c.kind->energy * dp);
	}
}

// every step: command pods follow their carriers, station drones come down to their docks
void Abilities::Follow(int32_t f) {
	for (auto& [id, c] : state.carriers) FollowOne(f, id, c);
	Berths();
}

// R7: a drone with no order of its own takes up the carrier's work, and with none docks on the carrier
void Abilities::FollowOne(int32_t f, int32_t id, AB::Carrier& c) {
	const CUnit* u = Doors::Unit(id);
	if (c.drones.empty() || u == nullptr) return;
	const auto Front = [](const CUnit& x) { const CCommandQueue& q = Doors::Queue(x); return q.empty() ? nullptr : &q.front(); };
	std::optional<AB::Work> work;
	const int32_t b = Doors::Building(*u);
	const Command* first = Front(*u);
	if (b != Doors::NO_UNIT) work = AB::Work{CMD_REPAIR, static_cast<float>(b)};
	else if (first != nullptr && (first->GetID() == CMD_REPAIR || first->GetID() == CMD_RECLAIM) && first->GetNumParams() == 1)
		work = AB::Work{first->GetID(), first->GetParam(0)};
	const auto uit = state.units.find(id);
	if (uit != state.units.end() && uit->second.task && static_cast<AB::Task>(uit->second.task->kind) == AB::Task::Install)
		work = AB::Work{CMD_REPAIR, static_cast<float>(id)};   // 10-004: enhancing, its pods repair it
	const float cx = u->pos.x, cz = u->pos.z;
	const std::vector<int32_t> list = c.drones;
	for (const int32_t d : list) {
		CUnit* x = Doors::Unit(d);
		if (x == nullptr) continue;
		const auto g = c.given.find(d);
		const Command* own = Front(*x);
		if (PlayerControls(*x, g == c.given.end() ? nullptr : &g->second)) {
			c.given.erase(d);                                // R7, R8: its own order stands, at any distance
			c.docked.erase(d);
		} else if (own != nullptr) {
			continue;                                        // its job, kept until it ends, whatever the carrier does by then (PodLooks)
		} else if (work && AB::PodLooks(c.docked.count(d) > 0 && x->neutral ? AB::PodState::Home : AB::PodState::Free, f, Core::Rate::Every(TICK_S))) {
			// PARITY:faf-re CUnitPodAssist.cpp:348-352, 416-418, 551-590; CUnitRepairTask.cpp:545: it follows its host's focus with no
			// added delay. The 4.2 s measured (G0-DRONE v2) are the undocking, the flight and the arm
			c.docked.erase(d);
			c.given[d] = *work;
			Doors::Order(*x, work->id, {work->target}, INTERNAL_ORDER);
		} else {
			if (!work && g != c.given.end()) {
				c.given.erase(g);
				Doors::Order(*x, CMD_STOP, {});
			}
			if (!work) c.docked.insert(d);
		}
		// KT1 port 06-112 (SPC-016 v3 R6): a docked drone cannot be picked as a target; the engine's
		// target search skips neutral units, so the dock state sets the flag and undocking clears it.
		// Docked and neutral: on the carrier; docked alone: still flying to it
		bool carried = c.docked.count(d) > 0 && x->neutral;
		if (c.docked.count(d) > 0 && own == nullptr) {
			const AB::DockAim to = AB::PodDockAim(carried, x->pos.x, x->pos.z, cx, cz, u->speed.x, u->speed.z, Core::Rate::Every(TICK_S), NEAR);
			carried = to.carried;
			// travels with the carrier, at its own height: on the ground it would block it
			if (carried) Doors::PlaceAt(*x, cx, std::max(x->pos.y, CGround::GetHeightReal(cx, cz)), cz);
			FlyTo(*x, to.x, u->pos.y, to.z);
		}
		x->neutral = carried;
	}
}

// ------------------------------------------------------------------ SPC-008 R2: a station assists the nearest ally in reach
void Abilities::Assist(int32_t id, float reach) {
	state.assistingWork.erase(id);
	const CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	const AB::Def& def = state.Of(u->unitDef->id);
	const bool canAssist = def.StationCanAssist(u->unitDef->canAssist, u->unitDef->IsFactoryUnit());
	std::vector<AB::Fact> facts;
	for (const int32_t t : Doors::InCylinder(u->pos.x, u->pos.z, reach + SLACK, Doors::NO_UNIT)) {
		if (t == id) continue;
		const CUnit* x = Doors::Living(t);
		if (x == nullptr || x->GetTransporter() != nullptr) continue;
		const bool helped = canAssist && Works(state, t);
		if (!helped && (Building(x) ? !canAssist : (!u->unitDef->canRepair || !x->unitDef->repairable))) continue;
		const float dx = x->pos.x - u->pos.x, dz = x->pos.z - u->pos.z;
		facts.push_back({x->id, dx * dx + dz * dz, x->radius, x->allyteam == u->allyteam, x->speed.w > WALKING,
			x->buildProgress < 1, x->health < x->maxHealth, false, helped});
	}
	if (u->unitDef->canReclaim) {   // the reclaimable features in reach, as Orders' Wrecks scan lists them
		QuadFieldQuery q;
		quadField.GetFeaturesExact(q, float3(u->pos.x, 0.0f, u->pos.z), reach + SLACK, false);
		for (const CFeature* f : *q.features) {
			if (f->deleteMe || !f->def->reclaimable) continue;
			const float dx = f->pos.x - u->pos.x, dz = f->pos.z - u->pos.z;
			const int32_t target = static_cast<int32_t>(unitHandler.MaxUnits()) + static_cast<int32_t>(f->id);
			facts.push_back({target, dx * dx + dz * dz, f->radius, true, false, false, false, true});
		}
	}
	const std::optional<AB::AssistPick> pick = AB::PickAssist(facts, reach, def.exact);
	if (!pick) return;
	state.assistingWork[id] = AB::Work{OrderOf(pick->kind), static_cast<float>(pick->id)};
}

// 10-004 (SPC-008 v2): a station drone with no order of its own takes the nearest work in reach. A unit under
// construction or damaged is repaired itself; a finished healthy unit's own work is taken up instead (its build
// focus, else its front repair/reclaim); a unit already being reclaimed is left alone. With none in reach it reclaims
// the station's own reclaim pick (SPC-008 v2): one rule and one given map order every station drone.
void Abilities::StationDrones(int32_t f, int32_t id, float reach) {
	const auto sit = state.stations.find(id);
	if (sit == state.stations.end()) return;
	AB::Station& s = sit->second;
	const auto Front = [](const CUnit& x) { const CCommandQueue& q = Doors::Queue(x); return q.empty() ? nullptr : &q.front(); };
	std::optional<AB::Work> reclaim;   // SPC-008 v2: the station's own reclaim pick, for a drone with no ally work
	const CUnit* station = Doors::Unit(id);
	if (station == nullptr) return;
	const bool automatic = !state.assistOff.count(id);
	std::optional<AB::Work> manual;
	const int32_t stationFocus = Doors::Building(*station);
	if (stationFocus != Doors::NO_UNIT) manual = AB::Work{CMD_REPAIR, static_cast<float>(stationFocus)};
	else if (const Command* front = Front(*station); front != nullptr && front->GetNumParams() == 1
		&& (front->GetID() == CMD_REPAIR || front->GetID() == CMD_RECLAIM))
		manual = AB::Work{front->GetID(), front->GetParam(0)};
	else if (automatic && UpgradeRuns(state, id)) manual = AB::Work{CMD_REPAIR, static_cast<float>(id)};   // SPC-008 v3: its own upgrade first, the job nearest to a pod at its tower
	const auto w = state.assistingWork.find(id);
	if (w != state.assistingWork.end() && w->second.id == CMD_RECLAIM && station->unitDef->canReclaim) reclaim = w->second;
	const std::vector<int32_t> list = s.drones;
	for (const int32_t d : list) {
		CUnit* x = Doors::Living(d);
		if (x == nullptr || !x->unitDef->IsBuilderUnit()) { s.given.erase(d); continue; }
		const UnitDef& def = *x->unitDef;
		const AB::PodSkills skills{def.IsBuilderUnit(), def.canAssist, def.canRepair, def.canReclaim};
		const auto g = s.given.find(d);
		const Command* own = Front(*x);
		const bool busy = own != nullptr || Doors::Building(*x) != Doors::NO_UNIT || (g != s.given.end() && g->second.id == CMD_REPAIR
			&& Works(state, static_cast<int32_t>(g->second.target)));   // an upgrade it helps leaves it without an order
		const AB::PodState pod = g == s.given.end() && s.docked.count(d) > 0 && x->neutral ? AB::PodState::Home : AB::PodState::Free;
		if (!busy && !AB::PodLooks(pod, f, Core::Rate::Every(TICK_S))) continue;
		if (PlayerControls(*x, g == s.given.end() ? nullptr : &g->second)) {
			s.given.erase(d);   // its own order stands
			continue;
		}
		if (busy) continue;   // it keeps its job until the job ends (PodLooks)
		const std::vector<int32_t> around = automatic && !manual
			? Doors::InCylinder(x->pos.x, x->pos.z, reach + SLACK, Doors::NO_UNIT) : std::vector<int32_t>{};
		std::set<int32_t> reclaiming;
		for (const int32_t t : around) {
			if (t == d) continue;
			const CUnit* y = Doors::Living(t);
			if (y == nullptr || y->allyteam != x->allyteam) continue;
			const Command* f = Front(*y);
			if (f != nullptr && f->GetID() == CMD_RECLAIM && f->GetNumParams() == 1) reclaiming.insert(static_cast<int32_t>(f->GetParam(0)));
		}
		std::vector<AB::PodCandidate> candidates;
		for (const int32_t t : around) {
			const CUnit* y = Doors::Living(t);
			if (t == d || y == nullptr || y->allyteam != x->allyteam || y->speed.w > WALKING || reclaiming.count(t) > 0) continue;
			std::optional<AB::Work> work;
			if (AB::RepairedItself(Building(y), y->health < y->maxHealth, Works(state, t))) {   // 11-034: an upgrade is helped too
				work = AB::Work{CMD_REPAIR, static_cast<float>(t)};
			} else {
				const int32_t focus = Doors::Building(*y);
				const Command* f = Front(*y);
				if (focus != Doors::NO_UNIT) work = AB::Work{CMD_REPAIR, static_cast<float>(focus)};
				else if (f != nullptr && (f->GetID() == CMD_REPAIR || f->GetID() == CMD_RECLAIM) && f->GetNumParams() == 1) work = AB::Work{f->GetID(), f->GetParam(0)};
			}
			if (!work) continue;
			const CFeature* feature = ReclaimFeature(*work);
			const CUnit* target = feature == nullptr ? Doors::Living(static_cast<int32_t>(work->target)) : nullptr;
			if (feature == nullptr && target == nullptr) continue;
			if (!skills.CanTake(work->id == CMD_RECLAIM, Building(target))) continue;
			if (work->id == CMD_REPAIR && (target->allyteam != x->allyteam || reclaiming.count(target->id))) continue;
			const float distSq = x->pos.SqDistance2D(feature != nullptr ? feature->pos : target->pos);
			const float radius = feature != nullptr ? feature->radius : target->radius;
			candidates.push_back(AB::PodCandidate::InReach(distSq, reach, radius, state.Of(station->unitDef->id).exact, *work));
		}
		std::optional<AB::Work> picked = manual ? manual : AB::NearestPodWork(candidates);
		if (!picked && automatic) picked = reclaim;
		if (picked && !skills.CanTake(picked->id == CMD_RECLAIM,
			picked->id == CMD_REPAIR && Building(Doors::Unit(static_cast<int32_t>(picked->target))))) picked.reset();
		if (picked) {
			const bool repair = picked->id == CMD_REPAIR;
			const CUnit* host = repair ? Doors::Living(static_cast<int32_t>(picked->target)) : nullptr;
			const bool upgrading = host != nullptr && Works(state, host->id);
			// a healthy unit's upgrade leaves nothing to repair: the work stands without an order, which would end at once again
			const bool standing = own != nullptr || (upgrading && !Building(host) && host->health >= host->maxHealth);
			if (standing && g != s.given.end() && g->second == *picked) continue;
			s.given.erase(d);
			Doors::Order(*x, picked->id, {picked->target}, INTERNAL_ORDER);
			if (AB::KeepPodAssignment(WorkingOn(*x, *picked), Doors::Queue(*x).empty(), repair, upgrading))
				s.given[d] = *picked;
		} else if (g != s.given.end()) {
			s.given.erase(g);
			if (own != nullptr) Doors::Order(*x, CMD_REMOVE, {static_cast<float>(own->GetTag())});
		}
	}
}

// Recheck the last scan at settlement. A player order, lost drone, moving
// target, or ownership change can intervene before the station actually works.
std::vector<AbilitiesApi::StationJob> AbilitiesApi::StationJobs() {
	std::vector<StationJob> jobs;
	const Abilities* rule = Abilities::Find();
	if (rule == nullptr) return jobs;
	const AB::State& state = rule->state;
	for (const auto& [id, work] : state.assistingWork) {
		const CUnit* u = Doors::Living(id);
		if (u == nullptr || u->beingBuilt || state.assistOff.count(id) || u->GetTransporter() != nullptr
			|| Doors::Paused(*u) || !Doors::Queue(*u).empty() || Doors::Building(*u) != Doors::NO_UNIT) continue;
		const AB::Def& def = state.Of(u->unitDef->id);
		if (!def.reach || !def.WorksItself()) continue;
		const auto inReach = [&](const auto& target) {
			const float r = *def.reach + (def.exact ? 0.0f : target.radius);
			return u->pos.SqDistance2D(target.pos) <= r * r;
		};
		if (work.id == CMD_RECLAIM) {
			const CFeature* feature = ReclaimFeature(work);
			if (feature != nullptr && u->unitDef->canReclaim && inReach(*feature))
				jobs.push_back({id, feature->id, true});
		} else if (work.id == CMD_REPAIR) {
			const CUnit* target = Doors::Living(static_cast<int32_t>(work.target));
			if (target == nullptr || target == u || target->allyteam != u->allyteam
				|| target->speed.w > WALKING || target->GetTransporter() != nullptr || !inReach(*target)) continue;
			if (Building(target) ? !def.StationCanAssist(u->unitDef->canAssist, u->unitDef->IsFactoryUnit())
				: (!u->unitDef->canRepair || !target->unitDef->repairable || target->health >= target->maxHealth)) continue;
			jobs.push_back({id, target->id, false});
		}
	}
	return jobs;
}

// a station that works itself helps this whole unit's upgrade or missile now
bool Abilities::StationHelps(int32_t station, int32_t unit) const {
	const auto w = state.assistingWork.find(station);
	if (w == state.assistingWork.end() || !(w->second == AB::Work{CMD_REPAIR, static_cast<float>(unit)})) return false;
	const CUnit* u = Doors::Living(station);
	const CUnit* x = Doors::Living(unit);
	if (u == nullptr || x == nullptr || u == x || u->beingBuilt || x->beingBuilt || state.assistOff.count(station) || u->GetTransporter() != nullptr
		|| x->GetTransporter() != nullptr || Doors::Paused(*u) || !Doors::Queue(*u).empty() || Doors::Building(*u) != Doors::NO_UNIT) return false;
	const AB::Def& def = state.Of(u->unitDef->id);
	if (!def.reach || !def.WorksItself() || !def.StationCanAssist(u->unitDef->canAssist, u->unitDef->IsFactoryUnit())) return false;
	if (x->allyteam != u->allyteam || x->health < x->maxHealth || x->speed.w > WALKING || !Works(state, unit)) return false;
	const float r = *def.reach + (def.exact ? 0.0f : x->radius);
	return u->pos.SqDistance2D(x->pos) <= r * r;
}

void Abilities::AssistWork() {   // compatibility path when the construction economy is still driven by Lua
	const std::map<int32_t, AB::Work> list = state.assistingWork;
	for (const auto& [id, work] : list) {
		const CUnit* u = Doors::Unit(id);
		if (work.id == CMD_RECLAIM) {   // SPC-008 v2: the drones reclaim on their own
			if (u == nullptr) state.assistingWork.erase(id);
			continue;
		}
		const int32_t t = static_cast<int32_t>(work.target);
		const CUnit* x = Doors::Unit(t);
		if (u == nullptr || x == nullptr || (x->buildProgress >= 1 && x->health >= x->maxHealth)) { state.assistingWork.erase(id); continue; }
		if (u->isDead || x->isDead || x->allyteam != u->allyteam || u->KT1HeldAboard() || Doors::Paused(*u)
			|| Doors::Building(*u) != Doors::NO_UNIT || !Doors::Queue(*u).empty()) continue;
		const UnitDef& ud = *x->unitDef;
		if (!state.Of(u->unitDef->id).WorksItself()) continue;
		const auto p = state.assistPend.find(t);
		const float pend = p != state.assistPend.end() ? p->second : 0.0f;
		const float left = x->buildProgress < 1 ? 1 - x->buildProgress : 1 - x->health / x->maxHealth;   // SPC-008 v2: a complete unit repairs by missing health
		const float rate = Economy::Rate(Doors::Now(), id, u->unitDef->buildSpeed);
		const float part = std::min(rate / std::max(1.0f, ud.buildTime) / FPS, left - pend);
		if (!(part > AB::LEAST)) continue;
		state.assistPend[t] = pend + part;
		Request({static_cast<int32_t>(AB::AskKind::Assist), t, 0, 0, part}, u->team, ud.cost.metal * part, ud.cost.energy * part);
	}
}

// SPC-007 R1: the engine asks for the order only each SlowUpdate; the reach and the wait are looked at every step. An order that cannot go on
// is left to the engine's next look, which ends it
void Abilities::SacrificeFrame() {
	std::vector<int32_t> list;
	for (const auto& [id, wait] : state.sacrificing) list.push_back(id);
	for (const int32_t id : list) {
		const CUnit* u = Doors::Living(id);
		const CCommandQueue* q = u != nullptr ? &Doors::Queue(*u) : nullptr;
		if (q == nullptr || q->empty() || q->front().GetID() != SACRIFICE || q->front().GetNumParams() == 0) {
			state.sacrificing.erase(id);
			continue;
		}
		bool remove = true;
		Sacrifice(id, q->front().GetParam(0), false, remove);
	}
}

void Abilities::Frame(int32_t f) {
	SacrificeFrame();
	if (f % Core::Rate::Every(TICK_S) == 0) {
		const std::vector<int32_t> list(state.stationUnits.begin(), state.stationUnits.end());
		for (const int32_t id : list) {
			const CUnit* u = Doors::Unit(id);
			const std::optional<float> reach = u != nullptr ? state.Of(u->unitDef->id).reach : std::nullopt;
			if (reach && !u->beingBuilt) {
				if (u->KT1HeldAboard() || Doors::Paused(*u)) {   // RR-6: a stunned station works on
					state.assistingWork.erase(id);
					if (auto it = state.stations.find(id); it != state.stations.end()) Withdraw(it->second);
					continue;
				}
				if (!state.assistOff.count(id) && Doors::Queue(*u).empty()) Assist(id, *reach);
				else state.assistingWork.erase(id);
				StationDrones(f, id, *reach);
			}
		}
		if (f % Core::Rate::Every(LOOK_S) == 0) Tend(f);
	}
	Rebuild();
	RebuildCmd();
	Follow(f);
	if (!EcoFrameApi::Active()) AssistWork();
}

// ------------------------------------------------------------------ orders
int32_t Abilities::Allow(int32_t id, int32_t def, int32_t cmd, const std::vector<float>& p) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return 0;
	const bool on = !p.empty() && p[0] != 0;
	if (cmd == ASSIST) {
		if (!state.Of(def).reach) return REFUSE;
		if (on) state.assistOff.erase(id);
		else {
			state.assistOff.insert(id);
			state.assistingWork.erase(id);
			if (auto it = state.stations.find(id); it != state.stations.end()) Withdraw(it->second);
		}
		Doors::Param(*u, "spc_drone_assist", on ? 1.0f : 0.0f);
		Note("assist", {static_cast<float>(id), on ? 1.0f : 0.0f});
		return 1;
	}
	if (cmd == REBUILD) {
		const auto it = state.carriers.find(id);
		if (it == state.carriers.end() || !state.Of(it->second.def).toggle) return REFUSE;
		SetRebuild(id, on);
		return 1;
	}
	if (cmd != SACRIFICE) return 0;
	const AB::Def& d = state.Of(def);
	const CUnit* site = p.empty() ? nullptr : Doors::Unit(static_cast<int32_t>(p[0]));
	return SacrificeOpen(*u) && SacrificeSite(d, u, site, Installing(site)) ? 0 : REFUSE;
}

// DS-000126: the site is a command unit running (not paused) an install.
bool Abilities::Installing(const CUnit* site) const {
	if (site == nullptr) return false;
	const auto it = state.units.find(site->id);
	if (it == state.units.end() || !it->second.task || static_cast<AB::Task>(it->second.task->kind) != AB::Task::Install) return false;
	const CCommandQueue& q = Doors::Queue(*site);
	return q.empty() || q.front().GetID() != CMD_WAIT;
}

bool Abilities::Fallback(int32_t id, float target, bool walk, bool& remove, float& before, float& after) {
	remove = true;
	CUnit* u = Doors::Unit(id);
	CUnit* site = Doors::Unit(static_cast<int32_t>(target));
	if (u == nullptr) return false;
	const AB::Def& d = state.Of(u->unitDef->id);
	if (!SacrificeOpen(*u) || !SacrificeSite(d, u, site, Installing(site))) return false;   // the upgrade may be gone on arrival
	if (u->IsStunned() || u->GetTransporter() != nullptr) { remove = false; return false; }
	const float reach = u->unitDef->buildDistance > 0 ? u->unitDef->buildDistance : REACH_MU * MU;
	const float mine = u->unitDef->kt1ReachSide, theirs = site->unitDef->kt1ReachSide;
	const float r = reach + mine + theirs;
	if (!Core::Reach::Reaches(u->pos.x - site->pos.x, u->pos.z - site->pos.z, mine, theirs, reach)) {
		if (walk) Doors::Goal(*u, site->pos.x, site->pos.y, site->pos.z, r * STOP_AT);   // not each step: a goal is a new path
		remove = false;
		return false;
	}
	AB::SacrificeWait& wait = state.sacrificing[id];
	const int32_t delay = Core::Rate::Every(AB::SACRIFICE_S);
	const bool due = AB::SacrificeDue(wait.site, wait.at, wait.seen, target, static_cast<float>(gs->GetLuaSimFrame()), static_cast<float>(delay),
		static_cast<float>(std::max(delay, 2 * UNIT_SLOWUPDATE_RATE) + 1));   // DESIGN: a stun this short does not start it anew
	if (!due) { remove = false; return false; }
	const auto& a = u->unitDef->cost;
	const auto& b = site->unitDef->cost;
	const float am = a.metal + Doors::ParamOf(*u, "cmd_value_mass", 0), ae = a.energy + Doors::ParamOf(*u, "cmd_value_energy", 0);   // PARITY: port 10-093
	if (Installing(site)) {   // DS-000126: the donation goes into the running upgrade's progress (capped at 1; the original's WorkProgress)
		Upgraded& s = state.units.at(site->id);
		TaskNow& t = *s.task;
		before = t.progress;
		after = AB::Sacrificed(before, am, ae, d.shareM.value_or(0.0f), d.shareE.value_or(0.0f), t.mass, t.energy);
		if (!(after > before)) return false;
		t.progress = after;
		Doors::Param(*site, "cmd_upgrade_progress", after);
		if (after >= 1 - AB::DONE) Complete(site->id, s);
		return true;
	}
	if (!Building(site)) {   // OR9d: a finished unit gains the share of its full health. PARITY:Unit.cpp:14510-14526
		const float gain = AB::Sacrificed(0, am, ae, d.shareM.value_or(0.0f), d.shareE.value_or(0.0f), b.metal, b.energy);
		if (!(gain > 0)) return false;
		before = site->health / site->maxHealth;
		after = std::min(1.0f, before + gain);
		Doors::HealthAndBuild(*site, std::min(site->maxHealth, site->health + gain * site->maxHealth), site->buildProgress);
		return true;
	}
	before = site->buildProgress;
	after = AB::Sacrificed(before, am, ae, d.shareM.value_or(0.0f), d.shareE.value_or(0.0f), b.metal, b.energy);
	if (!(after > before)) return false;
	Doors::HealthAndBuild(*site, std::min(site->maxHealth, site->health + (after - before) * site->maxHealth), after);
	return true;
}

} // namespace KT1
