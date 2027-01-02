/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: special abilities and command unit upgrades (spc_abilities.lua, unit_cmd_upgrades.lua): what the rule keeps and the pure
// sums and book-keeping on it. Float maths in the Lua's order. No engine include.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "Game/KT1/Core/Buffs/BuffLayer.h"

namespace KT1::Core::Abilities {

// DESIGN: the save's format (2: torpedo approach, 11-130; preset lists, CMD-007 v3; 3: station given work, 10-004;
// 4: enhancement bones, 10-040; 5: assist work, SPC-008 v2; 6: regen aura and stun pulse roles and the aura buffs, 13-010/
// 13-049/13-094; 7: an upgrade's upkeep and what each unit's upgrades added to the ledger;
// 8: a definition's command unit mark; 9: what a teleport's running tick lacks; 10: an upgrade's own removal work;
// 11: a teleport's place is chosen at its start; 12: an upgrade whose buffs outlast its removal, and each unit's such removals, and
// a station's docked drones; 14: the donors with a sacrifice under way and their waits; 15: the teleport pads).
// A save of 8, the 1228 release's, loads: its running tick starts whole, and every removal takes the shared work.
constexpr uint32_t SAVE_VERSION = 15;
constexpr uint32_t MIN_SAVE_VERSION = 8;
constexpr float LEAST = 1e-12f, DONE = 1e-9f;   // DESIGN: the Lua's least request and slack at completion
constexpr int SLOTS = 3;               // DESIGN: left, right, back (unit_cmd_upgrades.lua)
constexpr int32_t BACK = 2;            // DESIGN: the back slot's place

struct Kind {   // a drone kind's work and costs
	float work = 0, mass = 0, energy = 0;
	template<class A> void Walk(A& a) { a(work, mass, energy); }
};
struct Def {
	std::optional<float> shareM, shareE;   // SPC-007
	std::optional<float> reach;            // SPC-008: an engineering station's assist reach
	bool exact = false;
	std::optional<Kind> kind;              // SPC-016: its drone kind, or the carrier's
	int32_t drones = 0;
	bool carrier = false, toggle = false, removeUpgrade = false, fixedTime = false;   // SPC-016 command-unit carriers
	int32_t count = -1, unit = 0;          // DESIGN: -1 no drone_count; unit: the drone's def
	float fixed = 0, retask = 0;           // retask: the measured 4.2 s until a carrier's drone works. Not a timer: a run case checks it (BP3b)
	int32_t upgrades = 0;                  // 1 + its upgrade set, 0: none
	bool command = false;                  // a faction-specific set still uses Commander rules
	std::vector<int32_t> preset;           // CMD-007 v3: its gate preset's upgrade places, in apply order
	// SPC-008: SanitizeUnitDefs clears canAssist for all factories, including
	// stations with yard maps. Their drones still work through the station.
	bool StationCanAssist(bool canAssist, bool factory) const {
		return reach.has_value() && (canAssist || (factory && drones > 0));
	}
	// SPC-008 v3 R2: a station with drones builds and repairs only through them, each a builder at its own rate; one without works itself
	// (faf-re CUnitPodAssist.cpp:338-347, 492-545, Unit.cpp:12917, 13386: only a POD or STATIONASSISTPOD looks for work)
	bool WorksItself() const { return drones <= 0; }
	bool DroneSwitch() const { return reach.has_value() && drones > 0; }   // DS-000144: a station that works itself has no drones to switch
	template<class A> void Walk(A& a) {
		a(shareM, shareE, reach, exact, kind, drones, carrier, toggle, removeUpgrade, fixedTime, count, unit, fixed, retask, upgrades, command, preset);
	}
};
struct Upgrade {
	int32_t name = 0, slot = 0;            // the name's place in the list, from 1
	bool drone = false;
	float work = 0, mass = 0, energy = 0, healthAdd = 0, regenAdd = 0, damageAdd = 0, massAdd = 0, energyAdd = 0;
	float upkeep = 0;                      // PARITY: energy per second while installed and its toggle is on (stealth, cloak)
	std::optional<float> rate, rangeUp;
	int32_t requires_ = 0;                 // a name's place, 0: none
	std::vector<int32_t> removes;
	std::vector<std::string> showBones, hideBones;   // CMD-008 v5: the model's enhancement pieces
	std::optional<float> removeWork;       // PARITY: the work of its own removal (URL0001_unit.bp:276, 367, 403, 484); none: Values::removeWork
	// PARITY: UAL0301_script.lua ProcessEnhancementStabilitySuppressantRemove fails before it touches the gun: the slot is
	// freed, the buffs stay (UpgradeBuffs)
	bool keepBuffs = false;
	template<class A> void Walk(A& a) {
		a(name, slot, drone, work, mass, energy, healthAdd, regenAdd, damageAdd, massAdd, energyAdd, upkeep, rate, rangeUp, requires_, removes, showBones, hideBones);
		a.Since(10, removeWork);
		a.Since(12, keepBuffs);
	}
};
enum Role : int32_t { ENG2, ENG3, REPAIR, GUN, RES, TELE, DRONE1, DRONE2, TORP, ROLES };   // DESIGN: the command unit's upgrades by name
// DESIGN: kept apart from Values; config roles ROLES+1.. in this order
enum ExtraRole : int32_t { AURA, AURA_ADV, PULSE, EXTRA_ROLES };
struct AuraBuff {   // 13-010/13-049: one ally's regen aura buff (the original's REPLACE buff: the latest stands)
	int32_t until = 0;     // the frame it ends
	float regen = 0;       // hp/s
	float added = 0;       // max health it added
	template<class A> void Walk(A& a) { a(until, regen, added); }
};
struct Values {
	float regen = 0, gunDamage = 0, gunRange = 0, shotRange = 0, torpedoRange = 0, buildRate = 0;
	float removeWork = 0, removeMass = 0, removeEnergy = 0;
	float flat = 0, kE = 0, exponent = 1, capE = 0, delay = 0, kT = 0, capT = 0, arrivalRadius = 0, arrivalDamage = 0;   // CMD-008 v5 R5
	std::array<int32_t, ROLES> roles{};
	std::optional<Kind> drone;             // the command unit's drone kind
	template<class A> void Walk(A& a) {
		a(regen, gunDamage, gunRange, shotRange, torpedoRange, buildRate, removeWork, removeMass, removeEnergy, flat, kE, exponent, capE, delay, kT, capT, arrivalRadius,
			arrivalDamage, roles, drone);
	}
};

struct Work {   // an order: command and target
	int32_t id = 0;
	float target = 0;
	bool operator==(const Work&) const = default;
	template<class A> void Walk(A& a) { a(id, target); }
};
// A replacement can target the very same unit. A follow-up queued behind
// automatic work belongs to the player too, so withdraw only the automatic head.
enum class PodControl { Automatic, Player, WithdrawHead };
inline PodControl PodQueue(const Work* given, bool internal, unsigned params, Work front, bool tail) {
	if (!given || !internal || params != 1 || *given != front) return PodControl::Player;
	return tail ? PodControl::WithdrawHead : PodControl::Automatic;
}

struct Station {
	std::vector<int32_t> drones;
	int32_t want = 0, serial = 0;
	std::optional<float> job;
	float pend = 0;
	std::map<int32_t, Work> given;   // 10-004: work given to each tasked drone, by drone
	std::map<int32_t, int32_t> docked;   // V19: the drones on or coming down to their dock: drone to dock number, from 1
	bool Delegated(Work work) const;
	int32_t FreeDock() const;            // the first dock no drone holds
	template<class A> void Walk(A& a) { a(drones, want, serial, job, pend, given); a.Since(12, docked); }
};
// V19: a station's drone stays in its dock, where nothing can target it, until there is work, and goes back when it has none.
// PARITY: lua/sim/units/uef/TPodTowerUnit.lua:156-202 (SetDoNotTarget while attached); SPC-016 v3 R6, R8
enum class Berth { Keep, Home, Dock, Launch };
// work: what its station gave it (an upgrade it helps leaves no order) or any order but a lone wait, which only pauses it
constexpr bool PodBusy(bool given, size_t orders, bool waits) { return given || orders > (waits ? 1u : 0u); }
constexpr Berth BerthOf(bool docked, bool busy, bool noOrder, bool atHome) {
	if (busy) return docked ? Berth::Launch : Berth::Keep;
	if (docked) return Berth::Keep;
	if (atHome) return Berth::Dock;
	return noOrder ? Berth::Home : Berth::Keep;   // a paused drone stays where it is
}
struct Job {
	float progress = 0, pend = 0;
	int32_t serial = 0;
	float time = 0, rest = 0;   // the rebuild's seconds (0: not started) and what its running tick lacks (PodPay.h)
	template<class A> void Walk(A& a) { a(progress, pend, serial); a.Since(13, time, rest); }
};
// A fully paid job stops spending. Keep it until creation succeeds, including
// across a save at the unit cap. Callers retry blocked deliveries on the next scan.
template<class T, class Spawn>
bool DeliverDrone(std::optional<T>& job, float progress, Spawn spawn) {
	if (!job || progress < 1 - DONE) return false;
	if (spawn()) job.reset();
	return true;
}

struct PodCandidate {   // 10-004: a scanned unit resolved to work, before the nearest is picked
	bool eligible = false;
	float distSq = 0;   // squared distance to the resolved target
	Work work;
	static PodCandidate InReach(float distSq, float reach, float radius, bool exact, Work job) {
		const float r = exact ? reach : reach + radius;
		return {distSq <= r * r, distSq, job};
	}
};
// PARITY:faf-re CUnitPodAssist.cpp:338-352, 416-418, 495; CTaskThread.cpp:431-437: a pod docked with no work looks for some once a
// second, any other pod with none every tick. Home is on its dock. A pod at work is not asked: its job
// is a task on top of the search, and only the top task runs, so it keeps the job until that ends (CTaskThread.cpp:373,
// CUnitRepairTask.cpp:565-590)
enum class PodState : int32_t { Home, Free };
inline bool PodLooks(PodState pod, int32_t step, int32_t tick) {   // tick: the steps of one of the original's ticks, 0.1 s
	return step % (pod == PodState::Home ? 10 * tick : tick) == 0;
}
// PARITY:faf-re CUnitPodAssist.cpp:348-352 and its Starting state: a command pod with no job docks, whether its host walks
// or not, flying to where the host will be in 10 of the original's ticks; on reaching that point it rides the host. A job
// starts the docking over (:463)
struct DockAim { float x, z; bool carried; };
inline DockAim PodDockAim(bool carried, float x, float z, float hostX, float hostZ, float vx, float vz, int32_t tick, float near) {
	const float aimX = hostX + vx * 10 * tick, aimZ = hostZ + vz * 10 * tick;   // v: elmos a step
	const float dx = x - aimX, dz = z - aimZ;
	if (carried || dx * dx + dz * dz <= near * near) return {hostX, hostZ, true};
	return {aimX, aimZ, false};
}
struct PodSkills {
	bool builder, assist, repair, reclaim;
	bool CanTake(bool reclaimOrder, bool site) const {
		return builder && (reclaimOrder ? reclaim : (site ? assist : repair));
	}
};
enum class AssistKind : int32_t { Build = 0, Repair = 1, Reclaim = 2 };   // SPC-008 v2: what a station's scan found
struct Fact {   // SPC-008 v2: one unit or reclaimable feature the scan saw
	int32_t id = 0;
	float distSq = 0, radius = 0;
	bool ally = false, moving = false, building = false, damaged = false, reclaimable = false;
	bool helped = false;   // whole, with an upgrade or a missile in the making
};
struct AssistPick {
	AssistKind kind = AssistKind::Build;
	int32_t id = 0;
	bool operator==(const AssistPick&) const = default;
};
std::optional<AssistPick> PickAssist(const std::vector<Fact>& facts, float reach, bool exact);   // SPC-008 R2: the nearest in reach
struct Carrier {
	int32_t def = 0, upgrades = 0, serial = 0;
	bool toggle = true, ownRate = false;   // ownRate: the upgrades' current rate
	std::vector<int32_t> drones;
	std::optional<Kind> kind;
	std::optional<Job> job;
	std::map<int32_t, Work> given;
	std::set<int32_t> docked;
	std::optional<Work> work;
	int32_t workSince = 0, spawned = 0;    // spawned: the last drone's frame. work and workSince: read by nothing since BP3b, kept for the saves
	std::optional<float> rate;             // a test's
	template<class A> void Walk(A& a) { a(def, upgrades, serial, toggle, ownRate, drones, kind, job, given, docked, work, workSince, spawned, rate); }
};
enum class Task : int32_t { Install = 0, Remove = 1, Teleport = 2 };   // DESIGN: the codes of the Lua doors
struct TaskNow {
	int32_t tag = 0, kind = 0, name = 0, slot = 0, serial = 0;
	float progress = 0, pend = 0, spentM = 0, spentE = 0, work = 0, mass = 0, energy = 0, time = 0, x = 0, z = 0;
	float rest = 0;   // a teleport: the part its running tick still lacks (Economy/TickPay.h)
	bool placed = false;   // a teleport: x, z is the landing chosen at its start, else the asked spot (MO14)
	template<class A> void Walk(A& a) { a(tag, kind, name, slot, serial, progress, pend, spentM, spentE, work, mass, energy, time, x, z); a.Since(9, rest); a.Since(11, placed); }
};
struct Upgraded {
	int32_t team = 0, set = 0;
	std::array<int32_t, SLOTS> slots{};    // a name's place, 0: empty
	std::set<int32_t> installed;
	float bonusHealth = 0, baseRate = 0, rate = 0, approachRange = 0;   // 11-130: the cached layer approach, elmos
	float upkeep = 0;                      // the installed upgrades' upkeep already added to the ledger, energy/s
	bool other = false, carrier = false;
	std::optional<TaskNow> task;
	std::vector<int32_t> presetPending;    // CMD-007 v3: its preset, stashed at UnitFinished for the next frame
	std::set<int32_t> presetDone;          // CMD-007 v3: the upgrades its preset installed
	std::map<int32_t, int32_t> kept;       // keepBuffs upgrades removed from it, by name place: how often. Not carried on capture
	// Reverse construction can send UnitFinished again after the player
	// removed a preset. The unit's persistent marker outlives that removal.
	bool QueuePreset(const Def& def, bool issued) {
		if (issued || def.preset.empty()) return false;
		if (presetDone.empty() && presetPending.empty()) presetPending = def.preset;
		return true;
	}
	template<class A> void Walk(A& a) { a(team, set, slots, installed, bonusHealth, baseRate, rate, approachRange, upkeep, other, carrier, task, presetPending, presetDone); a.Since(12, kept); }
};
// ORD-012 R2: capture preserves installed upgrades and which ones were included in the unit price.
// The successor has its own team, base stats, carrier registration and empty order queue.
struct CarriedUpgrades {
	std::array<int32_t, SLOTS> slots{};
	std::set<int32_t> installed, presetDone;
	std::vector<int32_t> presetPending;
	explicit CarriedUpgrades(const Upgraded& u)
		: slots(u.slots), installed(u.installed), presetDone(u.presetDone), presetPending(u.presetPending) {}
	void Restore(Upgraded& u) const {
		u.slots = slots;
		u.installed = installed;
		u.presetDone = presetDone;
		u.presetPending = presetPending;   // override the fresh UnitFinished preset even when the original removed it
	}
};
enum class AskKind : int32_t { Station = 0, Carrier = 1, Assist = 2, Task = 3, Pad = 4 };   // DESIGN: the save's codes
struct Ask {
	int32_t kind = 0, unit = 0, serial = 0, job = 0;
	float part = 0;
	template<class A> void Walk(A& a) { a(kind, unit, serial, job, part); }
};

struct DetachedDrone {
	int32_t owner = 0;
	bool carrier = false, docked = false;
	std::optional<Work> order;
};

// SPC-007 R1: a donor whose sacrifice order is under way, looked at every step. `at`: the step it lands, 0 before it is in reach
struct SacrificeWait {
	float site = 0, at = 0, seen = 0;
	template<class A> void Walk(A& a) { a(site, at, seen); }
};

// A teleport pad (TeleportPad.h): its disc's radius and top, how far over the top its reach goes (elmos), and its running charge
struct Pad {
	float radius = 0, top = 0, clear = 0;
	std::optional<TaskNow> task;
	template<class A> void Walk(A& a) { a(radius, top, clear, task); }
};

struct State {
	std::vector<Def> defs;                 // by unit def id
	Values values;
	std::vector<std::map<int32_t, Upgrade>> sets;   // by upgrade set, by name place
	std::vector<std::string> names;        // from place 1
	std::set<int32_t> stationUnits, assistOff;
	std::map<int32_t, Work> assistingWork;   // station -> what its drones do
	std::map<int32_t, float> assistPend;
	std::map<int32_t, Station> stations;
	std::map<int32_t, int32_t> droneOwner, cmdDroneOwner;
	std::optional<Station> handing;   // SPC-016 R5: the replaced station, its drones and their work passing to the one being created
	std::map<int32_t, Carrier> carriers;
	std::map<int32_t, Upgraded> units;
	std::map<int32_t, Ask> asks;
	int32_t nextSerial = 1, nextAsk = 1, droneDef = 0;
	std::array<int32_t, EXTRA_ROLES> extraRoles{};   // a name's place by ExtraRole, 0: none
	std::map<int32_t, AuraBuff> auras;               // by buffed unit
	std::map<int32_t, SacrificeWait> sacrificing;    // by donor
	std::map<int32_t, Pad> pads;                     // by unit
	template<class A> void Walk(A& a) {
		a(defs, values, sets, names, stationUnits, assistOff, assistingWork, assistPend, stations, droneOwner, cmdDroneOwner, handing, carriers, units, asks,
			nextSerial, nextAsk, droneDef, extraRoles, auras);
		a.Since(14, sacrificing);
		a.Since(15, pads);
	}
	const Def& Of(int32_t def) const;
	const Upgrade* Find(const Upgraded& u, int32_t name) const;   // nullptr: not its upgrade
	int32_t Want(const Carrier& c) const;
	std::optional<DetachedDrone> DetachDrone(int32_t id);
	void HandOver(int32_t station);       // SPC-016 R5: an upgrade replaces the station
	bool TakeOver(int32_t station);       // the new station takes the drones with their work; false: none are passing
	bool Given(int32_t drone, Work work) const;   // whether its station or carrier has given the drone this work
	bool CanInstall(const Upgraded& u, int32_t name) const;       // CMD-007 R2
	bool Unlocked(const Upgraded& now, int32_t name) const;      // the owner 2027-01-01: what it needs is installed, not merely queued
	bool CanStart(const Upgraded& u, Task kind, int32_t which) const;
	void Project(Upgraded& u, Task kind, int32_t which) const;   // UI-253: apply earlier orders to a copy
	void Install(Upgraded& u, const Upgrade& up) const;
	void Empty(Upgraded& u, const Upgrade& up) const;             // removes it and what goes with it, its slot left as is
	int32_t InstallPreset(Upgraded& u, const Def& def) const;     // CMD-007 v3: all or nothing, prerequisites included; 0: refused
	float RemovalWork(const Upgraded& u, int32_t slot) const;     // the work to empty this slot: its installed upgrade's own, else the shared one
	int32_t DroneUpgrades(const Upgraded& u) const;
	bool DropDroneUpgrade(Upgraded& u) const;
};
int32_t InstallPreset(State& s, Upgraded& u, const Def& def);   // CMD-007 v3: InstallPreset above, by the state

struct BoneCall {   // CMD-008 v5: one model piece's visibility, in the order it is applied
	std::string name;
	bool show = false;
	bool operator==(const BoneCall&) const = default;
};
void BonesOf(const State& s, const Upgraded& u, std::vector<BoneCall>& out);   // unit.lua's ShowEnhancementBones

struct Effects {   // CMD-008 R1 to R4 of the installed set
	float healthAdd = 0, regen = 0, rate = 0, gunDamage = 0, gunRange = 0, shotRange = 0, torpedoRange = 0, mass = 0, energy = 0;
	bool teleport = false, torpedo = false;
	int32_t drones = 0;
};
Effects EffectsOf(const State& s, const Upgraded& u);
float UpkeepOf(const State& s, const Upgraded& u);   // the installed upgrades' energy upkeep, per second
// The buffs on the unit from its set's: the installed upgrades', and what removed keepBuffs ones left (kept). PARITY:lua
// Weapon.AddDamageRadiusMod adds up, so a splash buff counts once a removal and once more while installed; the others
// set a value (ChangeMaxRadius) and count once
void UpgradeBuffs(const std::map<int32_t, std::vector<Buffs::Buff>>& set, const Upgraded& u, std::vector<Buffs::Buff>& out);
// 06-075: a weapon gated by an upgrade name is on while that upgrade is installed; ungated (empty) always on.
// PARITY: lua sim/weapon.lua SetWeaponEnabled (Blueprint.EnabledByEnhancement)
bool GatedOn(const State& s, const Upgraded& u, const std::string& gate);
// CMB-023 R6: whether the unit's gated stun works. `stunning`: the upgrades of its set that switch it on; none: not the set's to say
std::optional<bool> StunGate(const std::set<int32_t>& stunning, const std::set<int32_t>& installed);
float ApproachRange(const Effects& e, bool submerged);   // 11-130: the torpedo's reach submerged with it fitted, else the guns'
// The share of a task's work one sim step asks for. PARITY: EnhanceTask.lua:73-77: installs and removals alike go at the build rate
constexpr float WorkStep(float rate, float work, float stepsPerSecond) { return rate / work / stepsPerSecond; }
// A waiting task can retain progress. An install merely queued behind a
// wait must not activate effects or interrupt the navigator before its turn.
struct TaskPlan { bool cancel, begin, step; };
inline TaskPlan PlanTask(bool active, bool first, bool paused, bool sameTag, bool blocked = false) {
	const bool retained = active && (first || paused) && sameTag;
	const bool ready = first && !blocked;
	// PARITY:faf-re Unit.cpp:12890, CBuildTaskHelper.cpp:314-331: paused, a teleport's event goes on being paid and helpers go
	// on building; only the unit's own rate stops
	return {active && !retained, ready && !retained, ready || (retained && paused && !blocked)};
}

// PARITY:faf-re Sim.cpp:2978-2981 (OR4c, OR4d): while a command unit fits or removes an upgrade, also paused, it refuses
// every player's order that would clear its queue; only Stop does. Orders that never clear a queue (switches, a pause, edits
// of the queue) pass. An upgrade that still waits behind another order protects nothing: no task runs yet.
constexpr bool ClearsQueue(int32_t cmd) {
	constexpr int32_t ENGINE[] = {10, 15, 16, 20, 21, 25, 40, 75, 76, 80, 81, 90, 105, 110, 125, 130};   // DESIGN: the engine's order ids, move to capture
	constexpr int32_t OURS[] = {39260, 39402, 39404, 39406, 39410, 39415, 39500, 39501, 39510, 39511, 39520, 39570};   // DESIGN: Core/Orders/OrderTypes.h and the rules' own ids
	constexpr int32_t UPGRADES = 39200, UPGRADES_END = 39260;   // DESIGN: Abilities::INSTALL up to TELEPORT
	if (cmd < 0 || (cmd > UPGRADES && cmd < UPGRADES_END)) return true;
	for (const int32_t id : ENGINE) if (id == cmd) return true;
	for (const int32_t id : OURS) if (id == cmd) return true;
	return false;
}
// PARITY:lua sim/units/ACUUnit.lua:34-41, sim/Unit.lua:4820-4824 (SetImmobile): a commander at an upgrade or its removal, and any unit
// that charges a teleport, stands fast: no other unit shoves it. A support commander at an upgrade does not
constexpr bool HoldsStill(Task kind, bool commander) { return kind == Task::Teleport || commander; }
inline bool UpgradeHolds(const std::optional<TaskNow>& task, int32_t cmd, bool shift) {
	return task && static_cast<Task>(task->kind) != Task::Teleport && !shift && ClearsQueue(cmd);
}
// V19: an order that sends a docked drone off its dock before the drone takes it: what clears a queue, and an insert into one
constexpr bool LeavesDock(int32_t cmd) { return cmd == 1 || ClearsQueue(cmd); }   // DESIGN: 1 is the engine's insert

// PARITY:faf-re CUnitSacrificeTask.cpp:397-398 returns 10 once in reach, and the thread runs it again after 10 - 1 ticks
// (task/CTaskThread.cpp:368, :435-437): 9 ticks of 0.1 s
constexpr float SACRIFICE_S = 0.9f;

// PARITY:faf-re CUnitSacrificeTask.cpp:397-398, :408-432: in reach, the sacrifice lands `delay` steps later. Asked every step while the
// donor is in reach and free to act: another site, or more than `gap` steps without asking, starts the wait anew
inline bool SacrificeDue(float& site, float& at, float& seen, float target, float step, float delay, float gap) {
	if (site != target || !(at > 0) || step - seen > gap) {
		site = target;
		at = step + delay;
	}
	seen = step;
	return step >= at;
}

// PARITY:faf-re CUnitGuardTask.cpp:1400, CBuildTaskHelper.cpp:252: a guard does not newly pick up a paused enhancer; one
// already helping goes on, and so does a repair order
inline bool HelpJoins(bool paused, bool guards, bool helpedBefore) { return !paused || !guards || helpedBefore; }

// 10-096: the engineering suite's tab: base is 0, ENG2 1, ENG3 2 (the higher suite's tab includes the lower's)
inline int SuiteTab(bool eng2, bool eng3) { return eng3 ? 2 : eng2 ? 1 : 0; }
// 10-096: a build target's tab needs the suite to reach it: 0 always, 1 ENG2, 2 ENG3 (the menu's tabs)
inline bool BuildTabAllowed(int target, int suite) { return target <= suite; }
// 10-096: the suite a command queue reaches from `installed`: an ENG2 install (+1) or ENG3 install (+2) extends it,
// a removal of either (-1) drops it to the base, other orders leave it (unit_cmd_upgrades.lua)
inline int ReachTab(int installed, std::span<const int> steps) {
	int tab = installed < 0 ? 0 : installed > 2 ? 2 : installed;
	for (const int step : steps) {
		if (step < 0) tab = 0;
		else if (step > tab) tab = step > 2 ? 2 : step;
	}
	return tab;
}
// DS-000126: a running (unpaused) command-unit upgrade takes it too; so does a finished unit short of its full health
// (PARITY:IAiCommandDispatchImpl.cpp:705-707, OR9d)
bool CanSacrifice(const Def& donor, bool allied, bool air, bool underConstruction, bool upgrading = false, bool damaged = false);
// PARITY: a deputy sacrifices only while the upgrade that grants the order (its def's gate) is installed; no gate: always
bool SacrificeOpen(const State& s, int32_t unit, const std::string& gate);
float Sacrificed(   // SPC-007 R2, R3: the site's built fraction after the sacrifice
	float build, float costM, float costE, float shareM, float shareE, float siteM, float siteE);
std::optional<Work> NearestPodWork(std::span<const PodCandidate> candidates);   // 10-004: the nearest eligible work, else none
std::optional<Kind> StationKind(   // SPC-016: a station's drone kind, its own else the drone def's
	const std::optional<Kind>& configured, const std::optional<Kind>& droneDef);
// 11-034: a scanned unit a station drone repairs itself: under construction, damaged, or mid-upgrade (the repair
// speeds the upgrade). PARITY:faf-re CUnitPodAssist (the assist target resolve)
bool RepairedItself(bool underConstruction, bool damaged, bool upgrading);
// The native repair command can complete synchronously on a full-health
// commander. Its ongoing upgrade still uses the pod's assigned build rate.
inline bool KeepPodAssignment(bool working, bool idle, bool repairing, bool upgrading) {
	return working || (idle && repairing && upgrading);
}

} // namespace KT1::Core::Abilities
