/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: what carriers, transports and air pads hold (spc_cargo.lua, spc_staging.lua): the books, the pure rules on them and their
// save. Float maths in the Lua's order. No engine include.

#ifndef KT1_CORE_CARRY_STATE_H
#define KT1_CORE_CARRY_STATE_H

#include <array>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Cargo/CargoRoom.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Carry {

constexpr uint32_t MIN_SAVE_VERSION = 7;
constexpr uint32_t SAVE_VERSION = 11;       // DESIGN: the save's format (11: State.repairBank; 10: State.loadWaits; 9: State.landing, patrolSince, lowDue, settle; 2: cargo speed: Def.transportReduction, State.cargoCap/speedBase/cargoFactor; 3: landed state: Def.airSphere, State.airPhase; 4: transport hover: Def.transportHoverHeight; 5: Def.launchInterval; 6: State.dockOrdered; 7: Def.padEach; 8: named carrier launches)
constexpr float EPS_HEALTH = 1e-6f;         // DESIGN: the Lua's slack on full health and fuel
constexpr float EPS_PEND = 1e-9f;           // DESIGN: health asked for below this is none
constexpr float UNDOCK_FUEL = 0.992f;       // DESIGN near-parity (11-046): the original's 0.99, strictly greater
constexpr float LANDED_VISION = 0.5f;       // MOV-015: default share, IntelCoverage applies the ruleset's landed_vision

// one aircraft's place in its landing cycle, as the move type reports it each step
enum class AirPhase : uint8_t { Flying, Landing, Landed, TakeOff };
// what an edge between two phases asks the adapter to do, once
enum class AirAction : uint8_t { None, StopLoop, Land, TakeOff };
struct AirEdge {
	AirAction action = AirAction::None;
	std::optional<float> sphere;            // TakeOff only: the def's flying sphere, none: leave the volume as it stands
	float visionShare = 1.0f;               // Land: LANDED_VISION; TakeOff and the rest: whole again
};

// one unit def, as the gadgets read it
struct Def {
	bool hasSlots = false;                    // a transport with room counters
	Cargo::Room slots{};
	std::optional<float> unloadInterval;
	std::optional<float> storage;             // a carrier's places
	bool naval = false;
	std::optional<float> loadRate;
	float launchInterval = 0.2f;              // seconds between launches: the launch task waits one tick and runs on the next (CUnitCarrierLaunch.cpp:271-326)
	int32_t size = Cargo::NO_SIZE;            // as cargo
	std::vector<float> spacing;               // load_spacing, seconds
	std::vector<float> loadTime;              // two points, or none
	std::optional<float> padSlots;
	std::optional<float> refuel;
	float repairAmount = 0, repairEnergy = 0, fuelCap = 0;   // 0: none
	bool canDock = false, canCall = false, canTransport = false, winged = false;
	std::optional<float> padSize;             // slots an aircraft takes on a pad (none: 1)
	std::optional<float> padEach;             // as a pad: the slots every aircraft takes here, whatever its size (carry config pad_size_each; none: the aircraft's padSize)
	std::optional<float> rise90, climbRate, combatTurn, idleLand;
	std::optional<float> airSphere;         // the flying collision sphere radius, elmos (supcom_air_size_sphere, scaled at bake); none: the landed volume stands
	float transportHoverHeight = 0;           // elmos above the reference a loading or loaded transport holds instead of landing; 0: none
	float transportReduction = 0;             // elmos/s off a transport's max speed for one carried unit of this def; 0: none (skipped)
};

struct LaunchRequest {
	bool hasZ = false;
	float x = 0, y = 0, z = 0;
	int32_t aircraft = -1;   // 11-071: -1 launches the whole deck in order
};
struct Launching : LaunchRequest {
	int32_t next = 0;
	std::vector<LaunchRequest> queued;
	bool Advance() {
		if (queued.empty()) return false;
		static_cast<LaunchRequest&>(*this) = queued.front();
		queued.erase(queued.begin());
		return true;
	}
};
struct Note { int32_t n = 0, frame = 0; };
// pad slots an aircraft takes: its own code's entry first (the original's TransportClass where it differs from its kind), then its kind ("T3-AIR-BOMB"),
// then its role ("BOMB"), else `big`
inline float PadCost(const std::map<std::string, float>& slots, const std::string& code, const Ident::Unit& is, float big) {
	const std::string role = Ident::RoleText(is);
	for (std::string key : {code, Ident::KindText(is), role.substr(std::min(role.find('-') + 1, role.size()))}) {
		for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));   // the table's keys, as the config reader gives them
		if (const auto it = slots.find(key); it != slots.end()) return it->second;
	}
	return big;
}

struct Ask { int32_t unit = 0; float rate = 0, part = 0, maxHealth = 0; };   // a repair request not yet settled

constexpr size_t MOVE_KEYS = 9;             // DESIGN: the move type values an empty tank scales, in the Lua's sorted order
using MoveValues = std::array<std::optional<float>, MOVE_KEYS>;
struct Empty { float speed = 1, accel = 1, turn = 1; };   // REQ SPC-012 v6 R10

struct State {
	std::vector<Def> defs;                    // by unit def id
	Cargo::RoomModel room;
	Empty empty;
	float navalInterval = 25;                 // PLACEHOLDER (seconds; spc_cargo.lua NAVAL_INTERVAL)
	float lowFuel = 0;
	float repairSteps = 1;
	float cargoCap = 0.68f;                   // DESIGN: summed cargo reductions stop at this share of a transport's max speed
	bool cargoDies = true, autoDock = true, fuelTold = false;   // DESIGN as the Lua's switches
	int32_t idleLandFailures = 0;

	// cargo and carriers
	std::map<int32_t, std::vector<int32_t>> stored, pending, loadSeq;
	std::map<int32_t, int32_t> carrierOf, nextNaval, runStart, runCount, firstDue, lastRelease, unloading, alloc;
	std::map<int32_t, Launching> launching;
	std::map<int32_t, std::set<int32_t>> refused;
	std::map<int32_t, Note> notes;
	std::set<int32_t> dockOrdered;            // 11-046: stored aircraft whose way in was a Dock order, not a load
	// pads
	std::map<int32_t, std::vector<int32_t>> occupants, waiting;
	std::map<int32_t, int32_t> padOf, slotOf, dockSince;
	std::map<int32_t, float> repPend, dockSent;
	std::set<int32_t> repairDue, extraDue, idleFallback, callBusy;
	std::vector<std::array<int32_t, 2>> callDue;
	std::map<int32_t, MoveValues> emptied, restoring;
	std::map<int32_t, std::array<float, 2>> speedBase;   // unaided max/wanted speed (elmos/s), captured at first touch: final speed = base x tank x cargo
	std::map<int32_t, float> cargoFactor;                // the cargo speed multiplier in force, per transport
	std::map<int32_t, Ask> asks;
	std::map<int32_t, float> repairBank;   // granted share kept until a whole step is paid, as the original's economy request
	int32_t nextAsk = 1;
	std::map<int32_t, AirPhase> airPhase;   // each aircraft's last reported phase, for the landing edges
	std::map<int32_t, int32_t> landing;      // V9: an aircraft flying down to its reserved pad slot (slotOf), not yet docked; or down to a carrier's deck (still in pending)
	std::map<int32_t, int32_t> patrolSince;  // V9: the frame its patrol (re)started: the phase of the low-fuel check
	std::set<int32_t> lowDue;                // V9: below the low fuel fraction, not yet sent to a pad
	std::set<int32_t> loadWaits;             // V10 (DS-000091): Shift-loaded aircraft still running their own earlier orders
	std::map<int32_t, int32_t> settle;       // V9: on the slot, the frame it attaches (and starts refuelling); on a deck, the frame it may be stored

	const Def& Of(int32_t def) const;
	int32_t StoredCount(int32_t carrier) const;
	std::vector<int32_t> HiddenUnits() const;   // every stored aircraft, by carrier id: neither drawn nor selectable while inside
	bool Hidden(int32_t unit) const;            // one of them. Rules ask this, never noDraw: drawing writes that flag too, at another time on each PC
	float FreePlaces(int32_t carrier, int32_t carrierDef) const;   // a carrier def's storage less what it stores
	float UnreservedPlaces(int32_t carrier, int32_t carrierDef) const;
	int32_t Destination(int32_t aircraft) const;
	bool Redirected(int32_t aircraft, int32_t platform) const;   // DS-000157: flying down to another platform than this one
	bool Inbound(int32_t carrier, int32_t aircraft) const;   // on its way to this carrier, not yet stored
	bool QueueArrival(int32_t platform, int32_t aircraft, bool carrier, bool dock);
	void CancelArrival(int32_t aircraft);
	// a load order for an aircraft on its way in: a queued one lets the orders it already has run first
	void NoteLoad(int32_t carrier, int32_t aircraft, bool queued, bool hasOrders);
	bool HoldsLoad(int32_t aircraft, bool hasOrders);   // true: its own orders still run; ends the wait once they are done
	void CancelRepair(int32_t aircraft);
	// the front stored aircraft a carrier launches at this frame, if the launch is due; -1: none (SPC-015 v11)
	void QueueLaunch(int32_t carrier, const LaunchRequest& request, bool shift, int32_t frame);
	int32_t LaunchFront(int32_t carrier, int32_t frame, float interval, int32_t stepsPerSecond);
	std::vector<int32_t> Aboard(int32_t transport) const;   // the size classes aboard, in loading order
	bool WaitsAt(int32_t pad, int32_t unit) const;
	void LeaveQueue(int32_t pad, int32_t unit);
	void BeginLanding(int32_t pad, int32_t aircraft);       // out of every queue, its slot reserved, flying down: not docked yet
	int32_t FreeSlot(int32_t pad, int32_t aircraft) const;  // the lowest slot no other occupant has
	void DropStored(int32_t carrier, int32_t aircraft);
	void DropPending(int32_t carrier);                       // 11-046: an inbound list ends without a store; its Dock markers go too
	void Undock(int32_t carrier, int32_t aircraft);          // 11-046: a docked aircraft leaves the carrier's books
	void DropOccupant(int32_t pad, int32_t aircraft);
	void ForgetCargo(int32_t unit);                          // spc_cargo UnitDestroyed
	float RepairPart(int32_t aircraft, float health, float maxHealth, float perFrame) const;
	void CheckPadRepair(int32_t aircraft, float health, float maxHealth);
	void Asked(int32_t aircraft, float amount);
	void Settled(const Ask& ask, int32_t stepsPerSecond);
	// the original repairs only once its energy request is granted in full: 1 when the banked share reaches a whole step, else 0
	float Bank(int32_t aircraft, float share);
	// one step of an aircraft's landing cycle (MOV-015 v5): the edge from its last phase to now, once; the first sighting only sets the phase
	AirEdge AirStep(int32_t unit, int32_t def, AirPhase now);
};

// SPC-012 v13 R1: one waiting aircraft as the queue ranks it
struct Waiting { int32_t unit; int32_t band; float health, fuel; };
bool Before(const Waiting& a, const Waiting& b);
// G0-TRANSPORT-LOAD: seconds after the first store at which aircraft k (1 the first) may be stored
float SpacingAt(const std::vector<float>& spacing, int32_t k);
float LoadTimeAt(const std::vector<float>& points, float distance);   // seconds, distance in map units
int32_t FramesOf(float seconds, int32_t stepsPerSecond);              // Lua math.floor(s * FPS + 0.5)
// the multiplier a load of cargo leaves on a transport's max speed: 1 - min(sum, cap x max) / max, in one speed unit; 1 if max <= 0
float TransportSpeedFactor(float maxSpeed, float sumReduction, float capFraction);
// 03-025/026: after gravity and drag the horizontal step may carry the cargo over
// a different patch of ground. Clip this step to the destination's support height.
struct DropStep {
	float dy;
	bool landed;
};
// The drag of a unit slower than 0.5 a second takes away all its speed (SolidObject GetDragAccelerationVec), so a unit let go
// by a transport that hangs still never began to fall: it stayed under it, its orders with it (L22072). A fall is never
// slower than one step's pull. DESIGN: pull is that step's gravity, at most 0
inline float FallSpeed(float afterDrag, float pull) { return afterDrag < pull ? afterDrag : pull; }
inline DropStep CargoDrop(float y, float vy, float groundAtDestination) {
	const bool landed = y + vy <= groundAtDestination;
	return {landed ? groundAtDestination - y : vy, landed};
}

// the original's ShouldHoverInsteadOfLand: a transport with a hover height hovers while it is loading or holds cargo
// SPC-012 v9 R8, ORD-004 v5 R9, 11-079: which front orders let an aircraft break off to a pad. A patrol (run as an
// internal fight in front of it) only with the patrol still queued; a guard always, the guard kept behind the dock
// (PARITY:faf-re CUnitGuardTask Execute: a guard looks for a refuel or repair platform before anything else)
enum class DockFront : uint8_t { Patrol, Fight, Guard, Other, Move };
bool BreaksOffToPad(DockFront front, bool patrolQueued, bool internal, bool guardNext = false);

// ORD-004 v14 R9 (DS-000011; faf-re CUnitPatrolTask Execute: FindPlatform before FindTarget, Unit::FindPlatform has no
// enemy test): a damaged aircraft that may break off goes to a found pad whether or not an enemy is in sight
inline bool DamagedDocks(bool mayBreakOff, bool padFound, bool /*enemyInSight*/) { return mayBreakOff && padFound; }

enum class PadSearch : uint8_t { DockOrder, LowFuel, Damage };

// The original's patrol task looks for a refuel platform only when it runs: every 7 of its 10 Hz ticks, counted from the
// task's start (PARITY:faf-re CUnitPatrolTask::Execute returns 7; FindPlatform needs NeedRefuelThresholdRatio > fuel)
constexpr float PATROL_CHECK_S = 0.7f;   // 7 ticks of 100 ms
inline bool PatrolCheckDue(int32_t frame, int32_t since) { return frame >= since && (frame - since) % Rate::Every(PATROL_CHECK_S) == 0; }

// One frame of the flight down to a pad slot: at most `step` elmos along the straight line; `there` once it reaches it
// (PARITY:faf-re CUnitCallAirStagingPlatform: Starting moves to the attach bone at its height, Processing attaches after)
struct ApproachPos { float x, y, z; bool there; };
inline ApproachPos ApproachStep(float x, float y, float z, float tx, float ty, float tz, float step) {
	const float dx = tx - x, dy = ty - y, dz = tz - z, d = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (!(step > 0) || d <= step) return {tx, ty, tz, true};
	const float k = step / d;
	return {x + dx * k, y + dy * k, z + dz * k, false};
}

// KT1 airpad, from FAF-air02 (control plane f577-640, p1/p2 f1603-1828): the original flies in level at cruise height,
// starts down when the pad is within GLIDE_START times its height over the slot (0.76 at p1 f1765), glides in on a straight
// line about 1.5 times its cruise step, and refuels some 1 s after it sits on the slot
constexpr float GLIDE_START = 0.8f;
constexpr float GLIDE_SPEED = 1.5f;
constexpr float SETTLE_S = 1.0f;
inline ApproachPos GlideStep(float x, float y, float z, float tx, float ty, float tz, float step) {
	const float dx = tx - x, dz = tz - z, flat = std::sqrt(dx * dx + dz * dz), high = y - ty;
	if (flat > GLIDE_START * std::max(high, 0.0f) && flat > step) {           // level flight toward the pad
		const float k = step / flat;
		return {x + dx * k, y, z + dz * k, false};
	}
	return ApproachStep(x, y, z, tx, ty, tz, step * GLIDE_SPEED);
}

// DS-000158 (PARITY:faf-re CUnitCarrierLand::Execute): an aircraft in reach of its carrier flies down to the deck and is
// stored only there; the approach holds while a dived carrier has its deck shut, and ends with its place on the deck.
// GlideFrames: about how long GlideStep takes, so that a paced carrier's aircraft touches down as its turn comes.
inline int32_t GlideFrames(float flat, float high, float step) {
	if (!(step > 0)) return 0;
	high = std::max(high, 0.0f);
	const float down = std::min(flat, GLIDE_START * high);
	return static_cast<int32_t>((flat - down) / step + std::sqrt(down * down + high * high) / (step * GLIDE_SPEED));
}
inline bool DeckStart(float flat, float reach, bool shut, bool paced, int32_t frame, int32_t lead, int32_t due) {
	return flat <= reach && !shut && (!paced || frame + lead >= due);
}
// DS-000157: whether the front Dock asks for `platform` (it names it, or names none). A landing goes on only while it does;
// a Dock queued behind the front one changes nothing.
inline bool DockAsksFor(bool frontIsDock, bool named, int32_t target, int32_t platform) {
	return frontIsDock && (!named || target == platform);
}
// A platform's deck is shut while it is in a submerged layer: from the end of its dive until it is up again (SupComLayer::Name). Not by
// its height: a long carrier's radius reaches out of the water. PARITY: faf-re CUnitCarrierLand.cpp:187, CUnitRefuel.cpp:387, Unit.cpp:14774
inline bool DeckShut(std::string_view layer) { return layer == "sub" || layer == "seabed"; }
enum class DeckStep : uint8_t { BreakOff, Descend, Store };
inline DeckStep DeckTurn(bool inbound, bool shut, bool there, int32_t frame, int32_t due) {
	if (!inbound || shut) return DeckStep::BreakOff;
	return there && frame >= due ? DeckStep::Store : DeckStep::Descend;
}

// SPC-012 R2/R8 and ORD-004 R9. Candidates are live own platforms able
// to take the aircraft's size. A busy pad may accept an explicit wait.
struct PadChoice {
	int32_t unit = -1;
	float distance = 0;
	bool available = false;

	void Consider(PadSearch search, float scan, int32_t id, float range, bool room);
};

// What a player's dock order is told: the platforms are the army's own, finished and large enough for the aircraft;
// open: one that would take it now.
struct PadCensus {
	enum class Answer : uint8_t { Room, None, Busy };
	bool any = false, room = false;
	void Count(bool open) {
		any = true;
		room = room || open;
	}
	Answer Says() const { return room ? Answer::Room : any ? Answer::Busy : Answer::None; }
};

bool HoverInsteadOfLand(float hoverHeight, bool loading, int32_t loaded);
// the idle lowering's target height: never below the transport hover height
float IdleTargetHeight(float height, float hoverHeight);

// 11-046 (CUnitRefuel.cpp): a docked aircraft may leave once its tank is strictly past UNDOCK_FUEL and it is whole; the
// health gate is categorical, as the original's == (>= with FAF patch #169)
bool ReadyToUndock(float fuelRatio, float health, float maxHealth);

// DS-000043 (faf-re Unit::FindPlatform, CUnitRefuel::Execute): a platform takes or keeps a Dock only while idle, no order
// of its own queued; a new dock (scan) also skips a submerged one. A moving carrier or mobile pad is passed over.
bool PlatformFree(size_t queued, bool submerged, bool scan);

// The slots an aircraft takes on a pad: the pad's own per-aircraft size when it has one (the original's staging cruiser
// takes any aircraft class in its one slot, 11-046), else the aircraft's padSize, else 1.
float PadCost(const Def& pad, const Def& aircraft);
void Save(const State& s, Registry::Writer& w);
bool Load(State& s, size_t maxUnits, Registry::Reader& r, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::Carry

#endif
