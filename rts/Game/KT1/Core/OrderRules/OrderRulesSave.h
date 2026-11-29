/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderRules core: what a saved game keeps of system OrderRules (LUA-FREE H06 part 2). No engine include.
//
// Saved (the engine saves between frames):
//   State    every tracked unit's record in slot order (so a loaded index gives each unit its old slot): the reissue guard
//            bits, ord_reclaim_still's record, mov_air_idle_water's held mode, mov_air_unload_gap's pending set-down,
//            ord_transfer's pending trim; and the two ascending lists (landers, pending trims).
//   Handed   what the game handed over, which a loaded game's Lua does not hand again (its synced code is not run on a
//            load: the saved Lua state is restored instead): AtPlace, the Passing counts by row, PickupReach by def, and
//            the four guard values of Value (short_order_mu, goal_cell_mu, rest_short_mu, reclaim_latency_s).
// Only the ids the caller says are held (a unit holds the id now) are written: a record of a unit that is gone is read
// by nothing but the UnitDestroyed event still waiting in the sim host's saved events, whose Forget then finds nothing.
// Not saved: settingIdleMode (only true inside one SetIdleMode call), the per-step trace `reissued` (emptied at the next
// step's start, read by nothing that reaches the sim). Orders saves what OrderRules hands it (Accepts, WaypointAdvance,
// TransportTimes, GoalCell records) in its own chunk.

#ifndef KT1_CORE_ORDER_RULES_ORDER_RULES_SAVE_H
#define KT1_CORE_ORDER_RULES_ORDER_RULES_SAVE_H

#include <array>
#include <cstdint>
#include <vector>

#include "GuardLogic.h"
#include "OrderRuleRow.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::OrderRules {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what OrderRulesSave writes changes

struct Handed {
	bool atPlace = false;                       // Spring.KT1.OrderRules.AtPlace was called
	uint32_t rowCount = 0;                      // config rows the Passing counts are indexed by (the load needs the same)
	std::array<int32_t, MAX_ROWS> passing{};    // Passing counts by source row
	std::vector<float> pickupReach;             // elmos by unit def id
	float shortOrderMu = 0, goalCellMu = 0, restShortMu = 0, reclaimLatencyS = 0;   // Value's four, as the config holds them
};

// held[id] != 0: the record at id belongs to the unit that holds the id now (held.size(): the index's capacity)
void Save(const State& state, const std::vector<char>& held, const Handed& handed, Registry::Writer& out);
// Needs a State just made by Init with the same unit limit; refuses another, a def list longer than defCount + 1, a
// repeated id, a list id not tracked or out of order, a negative Passing count. heldIds: the tracked ids, ascending,
// for the caller to bind to its units. False (refused): the state is then not to be used.
bool Load(State& state, Handed& handed, Registry::Reader& in, int32_t defCount, std::vector<int32_t>& heldIds);

} // namespace KT1::Core::OrderRules

#endif
