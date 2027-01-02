/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: what a saved game keeps of system Orders (LUA-FREE H06 part 2). No engine include.
//
// Saved between steps (the engine saves between frames, never inside Spring.KT1.Orders.Step):
//   State      every unit's record in slot order (so a loaded index gives every unit its old slot), the turn list in
//              its visit order, the seven ascending lists, both grids cell by cell, the def facts, the failures and the
//              scalars (routeEngine, fillSquaresUsed, settingFire, givingFerryOrder).
//   RuleSave   what the game handed over at its load, which a loaded game's Lua does not hand again (its synced code is
//              not run on a load: the saved Lua state is restored instead): the values of Spring.KT1.Orders.Native, the
//              accepted-order words and waypoint radii per def (OrderRules' Accepts and WaypointAdvance), the transport
//              times per def (OrderRules' TransportTimes) and the guard ring places (RingPlace); and the turn adapter's
//              own: whether the turn is taken over and the values its step counts come from.
// Not saved: State's per-step trace records (turnThisStep, issued, fallbacks: emptied by the next step, read by nothing
// that reaches the sim); what is derived from the values above (rebuilt by the rule's Load); scratch.

#ifndef KT1_CORE_ORDERS_ORDERSSAVE_H
#define KT1_CORE_ORDERS_ORDERSSAVE_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/Orders/CoordinatedAttack.h"
#include "Game/KT1/Core/Orders/OrdersState.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Core/Orders/TurnRun.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Orders {

constexpr uint32_t SAVE_VERSION = 18;   // DESIGN: bump when what OrdersSave writes changes (4: DefFacts.escortHalt; 5: DefFacts.amoveStrip;
                                       // 6: coordinated attacks; 7: a patrol's chosen job, DS-000245;
                                       // 8: PatrolPicks' attack-move leg, ORD-003 R9; 9: GuardWork; 10: RiderOrders; 11: FerryRoute.helper;
                                       // 12: WaypointStep.still is a step, not a count; 13: at the end State.refillTurn, the closed areas and what each move rests on;
                                       // 14: State.fillTurn; 15: State.ferrySpots;
                                       // 16: the routes of a beacon alone and State.ferryMoves; 17: FerryRoute.held;
                                       // 18: ReachStall.standAt and its place, last)
constexpr uint32_t MIN_SAVE_VERSION = 11;   // DESIGN: the oldest version still read; its waypoint steps start their rest clock anew

// Spring.KT1.Orders.Native's values as Orders' shared config took them (Rules/Orders OrdersInternal.h HandedValues)
struct HandedSave {
	float guardCheckS = 0, patrolCheckS = 0, fightCheckS = 0, repairThreshold = 0, arrivalMu = 0, selfDestructS = 0;
	bool stepAll = false;
	float massGate = 0, energyGate = 0, pursuitMu = 0;
};

// the move tracking's values (Rules/Orders KT1OrdersTrack.h Track::Values)
struct TrackValuesSave {
	float arrivalMu = 0, giveUpS = 0;
	bool schedule = true, skipFarOrderFill = true, skipFarRefill = true, fillBudget = true;
	bool routeFollow = true, terrainDeforms = false;
};

struct TransportHand {               // by unit def id: whether the game handed this def's times, and they
	bool handed = false;
	TransportTimes times;
};

struct RingEntry {                   // one guard ring place, by unit
	UnitId unit = NO_UNIT;
	RingView ring;
};

struct RuleSave {
	// handed over by the game
	bool hasHanded = false;          // Native was answered (the shared config holds `handed` over orders.json)
	HandedSave handed;
	std::vector<std::string> accepts;            // by unit def id; empty: none handed
	std::vector<float> advance;                  // by unit def id, elmos; 0: none handed
	std::vector<TransportHand> transport;        // by unit def id
	std::vector<RingEntry> rings;                // ascending unit id
	// the turn adapter
	bool taken = false;              // the engine gives the turn's and the tracking's orders
	bool paramsStale = true;         // the step counts are made again from the values at the next step
	float guardCheckS = 0, patrolCheckS = 0, fightCheckS = 0;   // the adapter's config over orders.json
	float guardRadius = 0, repairThreshold = 0, massGate = 0, energyGate = 0;
	TrackValuesSave track;
	std::vector<LinkedGroup> coordinated;        // the attack orders that wait for each other
	bool hasState = false;           // a State follows the rule's part
};

void SaveRule(const RuleSave& rule, Registry::Writer& out);
// defCount: unit defs (ids 1 .. defCount); maxUnits: the unit limit. Refuses per-def lists longer than the defs, rings
// out of order or out of the unit range.
bool LoadRule(RuleSave& rule, Registry::Reader& in, int32_t defCount, int32_t maxUnits);

void SaveState(const State& state, Registry::Writer& out);
// Needs a State just made by Init with the same unit limit, def count, map and grid cells; refuses another, any
// index, enum or count out of range, and a version outside MIN_SAVE_VERSION .. SAVE_VERSION. The per-step records are emptied.
bool LoadState(State& state, Registry::Reader& in, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::Orders

#endif
