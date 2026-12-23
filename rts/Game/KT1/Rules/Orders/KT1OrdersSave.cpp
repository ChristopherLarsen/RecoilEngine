/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: system Orders' part of a saved game (LUA-FREE H06 part 2; KT1OrdersTurn.h Save and Load). Core:
// Core/Orders/OrdersSave.h, which lists what is kept.
//
// A loaded game's synced Lua is the saved Lua state, restored: its load code does not run again, so nothing it handed
// over at load (Spring.KT1.Orders.Native, OrderRules' Accepts, WaypointAdvance and TransportTimes, RingPlace) is handed
// again, and ord_orders.lua remembers that the engine took its passes over (RS.ON). The chunk carries all of it.
//
// Load runs after Orders' config load (SetUp: the adapters started for the run's switches, the shared data reset) and
// its Start, before the first step. What is rebuilt and not saved, and why it is the same:
//   turn.config       orders.json (read again) with the saved intervals over it, as LNative's first take-over copied it
//   the shared config orders.json with the saved Native values over it (HandValues, as LNative)
//   step counts       DeriveParams from those values, as the last Derive made them (or Derive at the next step when the
//                     save had them stale)
//   the def facts     Internal::Defs() from the unit defs and the saved hand-overs; State::defs is the save's
//   the tracking run  made again from the saved values at its next pass (Track::SetValues), from the same config and defs
//   the waypoint step's values: RegisterQueueHandling, from the shared config
//   AMove's values    AMove::ConfigChanged, as LNative
// Check mode is refused: its comparison state (the Lua's own walk, the tracking's own state) is not saved.

#include <memory>

#include "KT1OrdersAdapter.h"
#include "KT1OrdersTurn.h"
#include "OrdersInternal.h"

#include "Game/KT1/Core/Orders/OrdersSave.h"
#include "Game/KT1/Rules/AMove/AMoveApi.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

namespace KT1::Orders::Turn {

namespace CO = Core::Orders;

void Save(Core::Registry::Writer& out) {
	CO::RuleSave k;
	Internal::SaveShared(k);
	Internal::SaveTransportTimes(k);
	SaveRings(k.rings);
	Internal::SaveCoordinated(k);
	k.taken = turn.taken;
	k.paramsStale = turn.paramsStale;
	k.guardCheckS = turn.config.guard.check_s;
	k.patrolCheckS = turn.config.patrol.patrol_check_s;
	k.fightCheckS = turn.config.patrol.fight_check_s;
	k.guardRadius = turn.guardRadius;
	k.repairThreshold = turn.repairThreshold;
	k.massGate = turn.massGate;
	k.energyGate = turn.energyGate;
	const Track::Values& v = turn.trackValues;
	k.track = {v.arrivalMu, v.giveUpS, v.schedule, v.skipFarOrderFill, v.skipFarRefill, v.fillBudget, v.routeFollow,
	           v.terrainDeforms};
	k.hasState = turn.taken && turn.state != nullptr;
	CO::SaveRule(k, out);
	if (k.hasState) CO::SaveState(*turn.state, out);
}

bool Load(Core::Registry::Reader& in, uint32_t version) {
	if (version < CO::MIN_SAVE_VERSION || version > CO::SAVE_VERSION) return false;
	if (turn.check || turn.taken || turn.state != nullptr) return false;   // check mode, or not a fresh run
	CO::RuleSave k;
	if (!CO::LoadRule(k, in, unitDefHandler->NumUnitDefs(), unitHandler.MaxUnits())) return false;
	// the take-over keeps its state from the first moment (LNative); this run must be able to take over (the save keeps
	// the switches it was made with)
	if (k.taken != k.hasState || (k.taken && !turn.family)) return false;
	if (k.taken) {
		turn.config = Internal::Config();   // before LoadShared puts the Native values over the shared config
		turn.config.guard.check_s = k.guardCheckS;
		turn.config.patrol.patrol_check_s = k.patrolCheckS;
		turn.config.patrol.fight_check_s = k.fightCheckS;
	}
	Internal::LoadShared(k);
	Internal::LoadTransportTimes(k);
	LoadRings(k.rings);
	Internal::LoadCoordinated(k);
	turn.guardRadius = k.guardRadius;
	turn.repairThreshold = k.repairThreshold;
	turn.massGate = k.massGate;
	turn.energyGate = k.energyGate;
	const CO::TrackValuesSave& t = k.track;
	turn.trackValues = {t.arrivalMu, t.giveUpS, t.schedule, t.skipFarOrderFill, t.skipFarRefill, t.fillBudget,
	                    t.routeFollow, t.terrainDeforms};
	turn.paramsStale = k.paramsStale;
	if (!k.taken) return true;   // the Lua keeps its passes: nothing of the turn's runs

	Track::SetValues(turn.trackValues);
	AMove::ConfigChanged();
	turn.taken = true;
	EnsureState();   // sized by this run, as LNative's take-over sized it
	if (turn.state == nullptr || !CO::LoadState(*turn.state, in, version)) {
		turn.taken = false;
		turn.state.reset();
		return false;
	}
	if (!turn.paramsStale) DeriveParams();
	ResumeTakeOver();
	LOG("[KT1] Orders: load: %d unit record(s), %d in the turn", turn.state->units.index.Size(), turn.state->turn.Size());
	return true;
}

} // namespace KT1::Orders::Turn
