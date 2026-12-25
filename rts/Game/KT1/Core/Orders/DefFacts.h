/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: what the family knows of a unit def. The adapter reads it once per def at Start (State::defs, indexed
// by unit def id); Orders, AMove and OrderRules all read it. No engine include.

#ifndef KT1_CORE_ORDERS_DEF_FACTS_H
#define KT1_CORE_ORDERS_DEF_FACTS_H

#include <cstdint>
#include <string_view>

#include "OrderTypes.h"

namespace KT1::Core::Orders {

struct FireConfig;   // OrdersConfig.h

enum class DefFlag : uint32_t {
	CanMove,
	CanFly,
	Building,          // UnitDef isBuilding
	Factory,           // isFactory
	FactoryOrPlant,    // isFactory or customParams plant "1" (the guard chain's end)
	Repairs,           // canRepair with a repair or build speed over 0
	IsBuilder,         // isBuilder
	Assists,           // build speed over 0 and (isBuilder or canAssist): the Lua's isBuilderDef
	Reclaims,          // canReclaim is not false and build speed over 0
	CanReclaim,        // canReclaim (ord_edge area reclaim)
	CommandUnit,       // customParams command_unit "1"
	Reclaimable,       // customParams eco_reclaimable is not "0" (ECO-019 v2 R1)
	Submarine,         // customParams supcom_submarine "1"
	StartsSubmerged,   // customParams supcom_start_submerged "1"
	Transport,         // isTransport or transportCapacity over 0
	OwnMove,           // customParams supcom_move "1": the fork's ground move type
	AirLoadHeight,     // customParams supcom_air_load_height is set
	UnloadAll,         // customParams supcom_unload_all "1"
	Naval,             // the ship speed-mod class or move family "ship"
	IndirectFire,      // a weapon with customParams arc "high"
	IdleLands,         // customParams supcom_air "1" with supcom_air_idle_land_delay
	HasAccepts,        // an accepted-order set from the pack (orders.accepts or customParams ord_accepts)
	HasSpecAccepts,    // customParams spc_accepts is set
	StayInWater,       // customParams supcom_stay_in_water "1"
	PointerOnly,       // every non-interceptor weapon deals 0 damage (a harmless pointer: its range is not reach)
	LandAntiAir,       // customParams frm_antiair "1" on a unit that is not an aircraft (11-003: its strip is the lower factor)
	QueueUnbuilt,      // customParams ord_queue_unbuilt "1": takes orders while being built (11-125)
	Captures,          // canCapture with a build speed over 0 (a guard joins its guarded unit's capture)
	Engineer,          // a mobile builder, not a factory: the original's ENGINEER category, ACU and SACU included
	UnloadPaced,       // customParams spc_unload_interval over 0: riders go one at a time, that far apart (DESIGN)
	PatrolHelper,      // looks for work along a patrol or attack-move: the def takes a player's reclaim order (OR9a)
	Chief,             // a commander or support commander, by its target class: no such work on a plain attack-move
};
constexpr uint32_t BitOf(DefFlag flag) { return uint32_t(1) << static_cast<unsigned>(flag); }

// the words of an accepted-order set
enum class AcceptWord : uint8_t {
	Move, Attack, Patrol, Guard, FireState, Reclaim, Repair, Capture, Pause, SelfDestruct, AttackMove,
	Count
};
constexpr uint32_t BitOf(AcceptWord word) { return uint32_t(1) << static_cast<unsigned>(word); }

// "attack,attack_move,guard,...": the words' bits; a word the family does not check is left out
uint32_t ParseAccepts(std::string_view commaList);
bool AcceptWordOf(CommandKind kind, AcceptWord& word);   // false: no accepted-order set names this kind

struct DefFacts {
	float reach = 0;              // the longest non-interceptor weapon range, elmos; 0: unarmed
	float escortHalt = 0;         // PointerOnly: an enemy this close (elmos) halts an attack-move; 0: none
	float amoveStrip = 0;         // 11-003: customParams ord_guard_scan (map units) as elmos: the attack-move strip as set; 0: derived
	float amoveLeash = -1;        // PARITY:MOVE-ATK-3: customParams guard_return_radius (map units) as elmos, the original's
	                              // GuardReturnRadius: how far an attack-move chases from where it left; 0: no chase; below 0: unset, the global leash
	float primaryRange = 0;       // weapon 1's range, elmos; 0: no weapon (the attack-move strip is a factor of it)
	float vision = 0;             // elmos: customParams int_vision (map units) or sightDistance
	float guardReturn = 0;        // elmos: a guard farther than this from its charge drops its target (guard_return_radius)
	float guardScan = 0;          // elmos: how far a guard of this def looks for enemies (11-078, GuardScanRadiusMu)
	float buildReach = 0;         // buildDistance, elmos
	float speed = 0;              // UnitDef speed, elmos per second
	float halfX = 0;              // half footprint, elmos
	float halfZ = 0;
	float waypointAdvance = 0;    // waypoint advance radius, elmos; 0: none (the arrival radius)
	float scanPeriodS = 0;        // the first scanned weapon's interval, seconds; 0: none
	float landShortGap = 0;       // customParams air_land_short_gap, elmos (a transport with cargo room); 0: none
	float cargoShortGap = 0;      // customParams air_cargo_short_gap, elmos
	int32_t tier = 1;             // customParams tier; DESIGN: 1 when absent
	int32_t transportRow = -1;    // row of TransportConfig::codes for the def's eco code; -1: none
	uint32_t accepts = 0;         // AcceptWord bits, meaningful with HasAccepts
	uint32_t specAccepts = 0;     // AcceptWord bits, meaningful with HasSpecAccepts
	uint32_t flags = 0;           // DefFlag bits
	float coverRadius = 0, coverHeight = 0;  // dedicated mobile shield, elmos

	bool Has(DefFlag flag) const { return (flags & BitOf(flag)) != 0; }
	void Set(DefFlag flag, bool on) { flags = on ? (flags | BitOf(flag)) : (flags & ~BitOf(flag)); }
	bool Armed() const { return reach > 0 && !Has(DefFlag::PointerOnly); }
	bool Air() const { return Has(DefFlag::CanFly); }
	bool GroundMover() const { return Has(DefFlag::CanMove) && !Has(DefFlag::CanFly); }
};

// 11-078: a def's guard scan radius, map units. A handed value (customParams guard_scan_radius) is used as it is;
// otherwise structures look nowhere, mobile builders a fixed short way, armed units a share of their first weapon's
// range (less for a land unit whose first weapon only shoots air), capped by tier and floored to whole map units.
// PARITY:fa-lua lua/system/blueprints-units.lua (the guard scan default).
struct GuardScanFacts {
	bool handed = false;          // the def names its own radius
	float handedMu = 0;
	bool structure = false;
	bool mobileBuilder = false;
	bool armed = false;           // a first weapon that deals damage
	bool antiAir = false;         // that weapon cannot shoot the ground
	bool land = false;            // a ground mover that is not naval
	bool naval = false;
	bool experimental = false;
	int32_t tier = 1;
	float primaryRangeMu = 0;
};
float GuardScanRadiusMu(const GuardScanFacts& f);
// the original's default return radius, map units; a def's guard_return_radius replaces it
constexpr float GUARD_RETURN_MU = 50.0f;
// a guard this far from its charge gives up its target and goes back (0: no leash)
inline bool BeyondLeash(float gap, float leash) { return leash > 0 && gap > leash; }
// RR-21, PARITY:faf-re CAcquireTargetTask.cpp:248-256: a patrolling unit's chase ends when it is farther than its own return
// radius from where it left its route (`gap`). A set 0 never chases: it ends once the target is out of reach. Below 0: no rule
inline bool ChaseOver(float gap, float leash, float targetGap, float reach) {
	return leash == 0 ? targetGap > reach : leash > 0 && gap > leash;
}
// how far to the side of its route a patrol takes an enemy. PARITY:faf-re CUnitPatrolTask.cpp:735-811, 493-520: the search box round the
// leg reaches the unit's own GuardScanRadius to each side. `limit`: the shared limit, for a unit without a scan radius; 0: none
inline float PatrolAside(float limit, float scan) { return limit > 0 && scan > 0 ? scan : limit; }
// DS-000023: the short engineer scan goes by the original's ENGINEER category (our target class "maker": engineers,
// drones, command and deputy command units), not by any build rate; an armed assault ship with a build rate is not one.
// PARITY:fa-lua lua/system/blueprints-units.lua (isEngineer = CategoriesHash.ENGINEER)
bool EngineerClass(std::string_view targetClasses);
// whether a comma-separated target_classes list names a class exactly
bool HasClass(std::string_view targetClasses, std::string_view name);

// DS-000031: a mobile unit is naval when its move class is a ship's or it carries the "seafarer" class, our stand-in
// for the NAVAL category; a hover-primary amphibious ship (t2_nav_dest_x) is naval, as the original
// PARITY:fa-lua lua/system/blueprints-units.lua (isNaval = CategoriesHash.NAVAL)
constexpr bool NavalBody(bool shipMove, bool seafarer) { return shipMove || seafarer; }

// ORD-010 v6 R1: a new unit's fire state (cannot move; then experimental tier; then command unit; then any other)
FireState DefaultFireState(const DefFacts& def, const FireConfig& config);
// audit-fire-states: an upgraded unit keeps the old unit's fire state (the original's CUnitUpgradeTask); with none known, its own
inline FireState UpgradedFireState(FireState own, const FireState* old) { return old != nullptr ? *old : own; }
// a new unit's fire state: the factory's when a factory built it (the original's CFactoryBuildTask), else its own default
inline FireState BuiltFireState(FireState own, const FireState* factory) { return factory != nullptr ? *factory : own; }

} // namespace KT1::Core::Orders

#endif
