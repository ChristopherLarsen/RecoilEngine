/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: what the turn adapter (KT1OrdersTurn.cpp) and its action side (KT1OrdersNative.cpp: on mode, and check
// mode's dry run of the actions) share. Private to the two.

#ifndef KT1_RULES_ORDERS_ADAPTER_H
#define KT1_RULES_ORDERS_ADAPTER_H

#include <memory>
#include <vector>

#include "KT1OrdersAct.h"
#include "KT1OrdersTrack.h"

#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/TurnStep.h"

struct lua_State;

namespace KT1::Orders::Turn {

// what check mode's dry run of one visit would have fed the engine and written
struct ActRecord {
	Core::Orders::UnitId unit = Core::Orders::NO_UNIT;
	std::vector<Core::Orders::OrderIssue> orders;
	int ownKind = 0;
	float ownTarget = 0;
	float guardRepair = -1;
	float guardShield = -1;
	float amoveTag = -1;             // -1: none started
	int ringSettled = -1;            // -1: no ring place
};

struct Adapter {
	bool active = false;             // joins and leaves are collected and the Lua calls answer
	bool check = false;
	bool family = false;             // kt1_fam_orders is on: the game may hand the turn over (Native)
	bool taken = false;              // it has: this engine gives the turn's and the tracking's orders
	bool walking = false;            // between TurnBegin and TurnEnd
	bool initSent = false;           // the first walk carried the init
	std::unique_ptr<Core::Orders::State> state;   // check mode and on mode, from the first use
	Core::Orders::OrdersConfig config;   // the family's config with the Lua's values over it
	Core::Orders::TurnParams params;
	Core::Orders::TurnInput in;      // the walk being collected; units in visit order until TurnEnd
	Core::Orders::TurnOutput out;
	std::vector<Core::Orders::TurnEvent> events;   // since the last walk
	std::vector<Core::Orders::OrderView> queue;    // reused

	// the actions
	float guardRadius = 0;           // OV.ord.guard_radius, map units
	float repairThreshold = 0;       // OV.ord.patrol_repair_threshold
	float massGate = 0;              // OV.ord.patrol_mass_gate; 0: the config's
	float energyGate = 0;            // OV.ord.patrol_energy_gate; 0: the config's
	EngineActPort port;
	Core::Orders::ActScratch scratch;
	std::vector<ActRecord> acts;     // check: one per visit, in visit order
	Track::Values trackValues;       // on mode: as the game handed them
	bool paramsStale = true;         // on mode: values not yet turned into step counts
};

extern Adapter turn;

void EnsureState();
// the def, the queue and the strip's question, from the engine now
void ReadEngine(Core::Orders::TurnUnit& unit);
// on mode, for a record just reset: what the turn will read of them. True: the front order was enough.
bool ReadLive(Core::Orders::TurnUnit& unit);

// ---- KT1OrdersNative.cpp --------------------------------------------------------------------------------------------

// check: the dry run of the actions the unit's turn would take, before the Lua takes them
void DryRun(const Core::Orders::TurnUnit& unit);
void ReportActs();
int LNative(lua_State* L);
int LStep(lua_State* L);
int LState(lua_State* L);
// on mode: a unit made, ordered or gone
void NativeJoin(int unit);
void NativeCreated(int unit, int defID);
void NativeLeave(int unit);
// the step counts from the adapter's values, the def facts left as they are (a loaded game)
void DeriveParams();
// a loaded game, once the state is loaded and the values set: what the take-over registers (KT1OrdersSave.cpp)
void ResumeTakeOver();

} // namespace KT1::Orders::Turn

#endif
