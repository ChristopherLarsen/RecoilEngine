/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: OrderRules (version 1). The order rules as rows of command, unit class, condition and action
// (data/kt1/orderrules.json), asked at the replaced gadgets' places (Place below).
//
// Replaces:   ord_orders.lua: AllowCommand, AllowUnitBuildStep, AllowUnitTransportLoad/Unload; ord_refuse.lua;
//             ord_edge; ord_known_target; ord_reclaim_still; ord_transfer; mov_goal_cell; mov_shift_keep;
//             mov_short_order; mov_air_unload_gap; mov_air_idle_water
// Switch:     mod option kt1_orderrules = 0 / 1 / check; unset: the family's kt1_fam_orders
// Config:     data/kt1/orderrules.json (Core/OrderRules/OrderRuleRow.h has the keys, defaults and labels)
// Allow:      AllowCommand, AllowUnitBuildStep, AllowFeatureBuildStep, AllowUnitTransportLoad, AllowUnitTransportUnload
// Phases:     FrameStart 2000 idle aircraft over water, 2400 repeated trims of transferred factories; AfterUnits the
//             events (UnitCreated, UnitDestroyed, UnitUnloaded, UnitGiven)
// Place:      after AtPlace() the chain asks no row; each replaced gadget asks its own group from its own call-in
//             (Ask), so the Lua gadgets that ran before it still do. Without it every row is asked ahead of Lua
// State:      per unit (Core/OrderRules/GuardLogic.h), in the sync checksum when live
// Live:       a group whose rows change Orders' state acts only while system Orders holds that state
// Check:      each group's answer and each rewritten order (OrderRulesAdapter.h has the keys). Compute-only: every
//             engine write asks Check::MayWrite or goes through SimContext
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/OrderRules/OrderRulesSave.h: each held unit's guard record in
//             slot order (reissue bits, reclaim-still, idle-water, unload set-down, transfer trim), the landers and pending
//             trims, and what the game handed once (AtPlace, Passing counts, PickupReach, Value's four guard values).
//             Rebuilt, not saved: the rows, groups and file values (Start, from the data file), air_idle_water (Start,
//             from the mod option), settingIdleMode and the per-step trace `reissued`. Orders saves the values this rule
//             hands it (Accepts, WaypointAdvance, TransportTimes, GoalCell). Check mode refuses a load (its compare state
//             is not saved).
// Lua (synced handles only):
//   Spring.KT1.OrderRules.Handles(gadget)     -> the engine answers that gadget's order calls now (it returns true)
//   Spring.KT1.OrderRules.AtPlace()           -> the rows are asked by Ask from here on, not by the Allow chain
//   Spring.KT1.OrderRules.Ask(gadget, callin, ...) -> the answer of that gadget's rows to a call-in, given its
//     arguments; in check mode the answer is reported for the comparison and decides nothing
//   Spring.KT1.OrderRules.Passing(row, on)    the Lua gives the order row `row` would give: the row lets it through
//   Spring.KT1.OrderRules.Value(name, number) -> a guard value of the running data set, over the file's; also
//   Spring.KT1.OrderRules.Accepts(unitDefID, words) -> a def's accepted-order words of the running data set
//   Spring.KT1.OrderRules.PickupReach(unitDefID, elmos) -> a transport def's pickup reach
//   Spring.KT1.OrderRules.WaypointAdvance(unitDefID, elmos) -> a def's waypoint advance radius (ord_orders.lua wpAdv),
//     for system Orders; taken whatever this rule's switch
//   Spring.KT1.OrderRules.GoalCell(unitID, rest_x, rest_z, x, y, z) -> mov_goal_cell.lua's record of an ordered point, for
//     system Orders' waypoint step; taken whenever the gadget makes it, whatever this rule's switch, except in check mode,
//     where this rule's row records it itself
//   Spring.KT1.OrderRules.TransportTimes(unitDefID, load_s, unload_s, drop_elmos, interval_s) -> a transport def's load
//     and set-down values of the running data set (interval under 0: none), in place of orders.json's
// Doc:        game-build docs/engine/rules/orderrules.md

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "OrderRulesAdapter.h"
#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/OrderRules/OrderRulesSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/float3.h"
#include "System/Log/ILog.h"

namespace KT1::OrderRules {
namespace {

using Rows::CallIn;
using Rows::CompiledRow;
using Rows::Condition;

// a row that writes Orders' state when it acts
bool ChangesState(Condition c) {
	switch (c) {
		case Condition::EngineFireState: case Condition::GameFireState: case Condition::SelfDestruct:
		case Condition::CancelsSelfDestruct: case Condition::DiveToggle:
		case Condition::StayInWaterToggle: case Condition::AutoSurface: case Condition::FerryRoute:
		case Condition::EndsFerry: case Condition::GoalCell: case Condition::LivingReclaim:
		case Condition::TransportGate: return true;
		default: return false;
	}
}

const char* Suffix(CallIn callIn) {
	switch (callIn) {
		case CallIn::BuildStep: return ".build";
		case CallIn::FeatureStep: return ".feature";
		case CallIn::TransportLoad: return ".load";
		case CallIn::TransportUnload: return ".unload";
		default: return "";
	}
}

bool Natively(const Group& g, bool check) {
	if (Orders::Internal::State() != nullptr) return true;
	return check ? !g.answersFromState : !g.changesState;
}

// the groups of one call-in in order (`only`: the one group of that gadget): ask(row) false refuses
// KT1 hot
template<class Ask> bool Run(Table& table, CallIn callIn, std::string_view only, int unit, int other, Ask&& ask) {
	const bool check = Check::InCheck(NAME);
	for (const Group& g : table.groups[static_cast<size_t>(callIn)]) {
		if ((!only.empty() && g.gadget != only) || !Natively(g, check)) continue;
		bool allow = true;
		for (const int32_t i : g.rows) {
			const CompiledRow& row = table.compiled[i];
			if (table.Skipped(row, unit)) continue;
			if (!ask(row)) {
				allow = false;
				break;
			}
		}
		if (check) Check::Native(NAME, g.key.c_str(), unit, other, 0, allow ? 1.0f : 0.0f);
		if (!allow) return false;
	}
	return true;
}

} // namespace

void Table::Compile() {
	compiled.clear();
	for (auto& list : groups) list.clear();
	luaPassing.fill(0);
	for (size_t i = 0; i < config.rows.size() && i < Rows::MAX_ROWS; ++i) {
		const Rows::OrderRuleRow& source = config.rows[i];
		CompiledRow row;
		if (!Rows::Compile(source, static_cast<int32_t>(i), row)) {
			LOG_L(L_ERROR, "[KT1] %s: row %s names something unknown: left out", NAME, source.name.c_str());
			continue;
		}
		std::vector<Group>& list = groups[static_cast<size_t>(row.callIn)];
		if (list.empty() || list.back().gadget != source.gadget)
			list.push_back(Group{source.gadget, source.gadget + Suffix(row.callIn), {}, false, false});
		Group& g = list.back();
		g.rows.push_back(static_cast<int32_t>(compiled.size()));
		g.changesState = g.changesState || ChangesState(row.condition);
		g.answersFromState = g.answersFromState || row.condition == Condition::TransportGate;
		compiled.push_back(row);
	}
	if (config.rows.size() > Rows::MAX_ROWS) LOG_L(L_ERROR, "[KT1] %s: more than %d rows", NAME, static_cast<int>(Rows::MAX_ROWS));
}

bool Table::Skipped(const CompiledRow& row, int unit) const {
	return luaPassing[row.source] > 0 || state.Reissuing(unit, row.source);
}

namespace {

constexpr int CALL_ARGS = 3;   // DESIGN: the stack index of Ask's call-in arguments, after the gadget and the call-in

struct Place { const char* pass; const char* gadget; double layer; bool steps; };   // KT1 lint: allow double a Lua gadget layer is a Lua number
constexpr Place PASSES[] = {   // KT1 lint: allow number-label the gadgets' layers
	{"Air idle over water", "mov_air_idle_water", 0, false}, {"Air unload gap", "mov_air_unload_gap", 0, false},   // KT1 lint: allow number-label the gadgets' layers
	{"Short move orders", "mov_short_order", 0, false}, {"Move goal cell", "mov_goal_cell", 1, false},   // KT1 lint: allow number-label the gadgets' layers
	{"Order edge cases", "ord_edge", 1, false}, {"Reclaim while still", "ord_reclaim_still", 5, true},   // KT1 lint: allow number-label the gadgets' layers
	{"Attack on a known target", "ord_known_target", 2, false}, {"Shift points kept", "mov_shift_keep", 1000, false},   // KT1 lint: allow number-label the gadgets' layers
};

class OrderRulesRule : public Rule {
public:
	// the last four: on by default (no), honours the check-mode contract (yes), sees fakes (no), saves its state (LUA-FREE H06)
	// H07: the replaced gadgets' places
	void LuaPasses(std::vector<LuaPass>& out) const override {
		for (const auto& [pass, gadget, layer, steps] : PASSES) {
			if (steps) out.push_back({pass, layer, {"AllowFeatureBuildStep", "AllowUnitBuildStep"}});
			else out.push_back({pass, layer, {"AllowCommand"}});
		}
	}
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override {
		for (const auto& [pass, gadget, layer, steps] : PASSES) {
			if (name != pass || !atPlace) continue;
			const Check::Running running(NAME, Check::InCheck(NAME));   // as the chain runs a validator
			lua_pushboolean(L, AskFromLua(L, gadget, callin, first));
			return 1;
		}
		return 0;
	}
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override {
		if (Check::InCheck(NAME)) return OrderAnswer::Ask;
		if (!atPlace) return OrderAnswer::Nothing;
		for (const auto& [pass, gadget, layer, steps] : PASSES)
			if (name == pass) return AskRow(ask, gadget);
		return OrderAnswer::Nothing;
	}
	OrderAnswer AskRow(const OrderAsk& ask, std::string_view gadget) {
		const CUnit* actor = unitHandler.GetUnit(ask.unit);
		if (actor == nullptr) return OrderAnswer::Nothing;
		const Check::Running running(NAME, false);   // as the chain runs a validator
		return OrderSays(AskOrder(*actor, ask.order, gadget));
	}
	OrderRulesRule() : Rule({NAME, 1, true, "ord_orders.lua: AllowCommand, AllowUnitBuildStep, AllowUnitTransportLoad/Unload; ord_refuse.lua; ord_edge; ord_known_target; ord_reclaim_still; ord_transfer; mov_goal_cell; mov_shift_keep; mov_short_order; mov_air_unload_gap; mov_air_idle_water", false, true, false, Core::Registry::Persist::Saved}) {}

	// LUA-FREE H06 part 2: the guard state and what the game handed over (Core/OrderRules/OrderRulesSave.h)
	uint32_t SaveVersion() const override { return Rows::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		const Rows::State& s = table.state;
		// a record whose unit is gone waits only for its UnitDestroyed event (saved by the sim host): not written
		std::vector<char> held(static_cast<size_t>(s.units.index.Capacity()), 0);
		for (const int32_t id : s.units.index.SlotIds()) held[id] = unitHandler.GetUnit(id) != nullptr ? 1 : 0;
		Rows::Handed h;
		h.atPlace = atPlace;
		h.rowCount = static_cast<uint32_t>(table.config.rows.size());
		std::copy(table.luaPassing.begin(), table.luaPassing.end(), h.passing.begin());
		h.pickupReach = table.pickupReach;
		const Rows::GuardValues& v = table.config.values;
		h.shortOrderMu = v.short_order_mu; h.goalCellMu = v.goal_cell_mu; h.restShortMu = v.rest_short_mu;
		h.reclaimLatencyS = v.reclaim_latency_s;
		Rows::Save(s, held, h, out);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		// check mode: the comparison's state is not saved
		if (version != Rows::SAVE_VERSION || SwitchMode() == Mode::Check) return false;
		Rows::Handed h;
		std::vector<int32_t> ids;
		if (!Rows::Load(table.state, h, in, unitDefHandler->NumUnitDefs(), ids)) return false;
		// the Passing counts are by row of the data file: the load needs the same rows
		if (h.rowCount != table.config.rows.size()) return false;
		// the save's units are loaded before this: a held id with no unit is bad data
		for (const int32_t id : ids)
			if (unitHandler.GetUnit(id) == nullptr) return false;
		atPlace = h.atPlace;
		table.luaPassing = h.passing;
		table.pickupReach = std::move(h.pickupReach);
		Rows::GuardValues& v = table.config.values;
		v.short_order_mu = h.shortOrderMu; v.goal_cell_mu = h.goalCellMu; v.rest_short_mu = h.restShortMu;
		v.reclaim_latency_s = h.reclaimLatencyS;
		LOG("[KT1] %s: load: %d unit record(s)", NAME, table.state.units.index.Size());
		return true;
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, table.config);
	}

	void Start() override {
		table.Compile();
		table.state.Init(MAX_UNITS);
		RegisterValidators();
		RegisterFrameWork(table);
		RegisterTransportOrders();
		Orders::Internal::ForgetTransportTimes();   // a new game: the data set hands them again
		atPlace = true;                             // LUA-FREE: each group is asked by its pass (PASSES, and OrderFrame's "Orders")
		LOG("[KT1] %s: %d rows", NAME, static_cast<int>(table.compiled.size()));
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Handles", LHandles);
		LuaPushRawNamedCFunc(L, "AtPlace", LAtPlace);
		LuaPushRawNamedCFunc(L, "Ask", LAsk);
		LuaPushRawNamedCFunc(L, "Passing", LPassing);
		LuaPushRawNamedCFunc(L, "Value", LValue);
		LuaPushRawNamedCFunc(L, "Accepts", LAccepts);
		LuaPushRawNamedCFunc(L, "PickupReach", LPickupReach);
		LuaPushRawNamedCFunc(L, "TransportTimes", LTransportTimes);
		LuaPushRawNamedCFunc(L, "GoalCell", LGoalCell);
		LuaPushRawNamedCFunc(L, "WaypointAdvance", LWaypointAdvance);
	}

private:
	void RegisterValidators() {
		AllowChain::ComparedByOwnKeys(NAME);   // Run() compares each row group; all five call-ins here are veto chains
		// every validator answers yes once the rows are asked at their gadgets' places (Ask)
		AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const ::Command& c, int, bool, bool, Faked) {
			return atPlace || AskOrder(*u, c, {});
		});
		AllowChain::AddBuildStep(NAME, 0, [this](const CUnit* builder, const CUnit* u, float part, Faked) {
			return atPlace || Step(CallIn::BuildStep, *builder, u, u->id, part, {});
		});
		AllowChain::AddFeatureBuildStep(NAME, 0, [this](const CUnit* builder, const CFeature* f, float part, Faked) {
			return atPlace || Step(CallIn::FeatureStep, *builder, nullptr, f->id, part, {});
		});
		AllowChain::AddTransportLoad(NAME, 0, [this](const CUnit* t, const CUnit* cargo, const float3& pos, bool allowed, Faked) {
			return atPlace || Transport(CallIn::TransportLoad, *t, *cargo, pos, allowed, {});
		});
		AllowChain::AddTransportUnload(NAME, 0, [this](const CUnit* t, const CUnit* cargo, const float3& pos, bool allowed, Faked) {
			return atPlace || Transport(CallIn::TransportUnload, *t, *cargo, pos, allowed, {});
		});
	}

	// KT1 hot
	bool AskOrder(const CUnit& u, const ::Command& c, std::string_view only) {
		const auto& defs = Orders::Internal::Defs();
		const int def = u.unitDef->id;
		if (def <= 0 || def >= static_cast<int>(defs.size())) return true;
		const CommandAsk ask{u, c, Orders::Internal::KindOf(c.GetID()), defs[def], gs->frameNum};
		if (Rows::RefusesUnbuilt(ask.def, ask.kind, u.beingBuilt, c.IsInternalOrder())) return false;   // 11-125
		return Run(table, CallIn::Command, only, u.id, c.GetID(), [&](const CompiledRow& row) {
			if (Rows::CheckInsertedOrder(row.condition, ask.kind, c.GetNumParams())) {
				// CMD_INSERT parameters are position, order id, options, then order arguments.
				::Command inner(static_cast<int>(c.GetParam(1)), static_cast<unsigned char>(c.GetParam(2)));
				const auto kind = Orders::Internal::KindOf(inner.GetID());
				if (!Rows::Matches(row, kind, ask.def, c.IsInternalOrder() || inner.IsInternalOrder())) return true;
				for (unsigned p = 3; p < c.GetNumParams(); ++p) inner.PushParam(c.GetParam(p));
				return AskCommandRow(table, row, {u, inner, kind, ask.def, ask.frame});
			}
			if (!Rows::Matches(row, ask.kind, ask.def, c.IsInternalOrder())) return true;
			return AskCommandRow(table, row, ask);
		});
	}

	// a build step on `u`, or on a feature (u null); `other` is the unit's or the feature's id
	// KT1 hot
	bool Step(CallIn callIn, const CUnit& builder, const CUnit* u, int other, float part, std::string_view only) {
		return Run(table, callIn, only, builder.id, other, [&](const CompiledRow& row) {
			return AskStepRow(table, row, builder, u, part, gs->frameNum);
		});
	}

	bool Transport(CallIn callIn, const CUnit& t, const CUnit& cargo, const float3& pos, bool allowed, std::string_view only) {
		return Run(table, callIn, only, t.id, cargo.id, [&](const CompiledRow& row) {
			return AskTransportRow(table, row, t, cargo, pos.x, pos.z, allowed, gs->frameNum);
		});
	}

	// one gadget's rows, asked with the call-in's arguments from stack index `first`; a unit or feature that is gone: yes
public:
	// KT1 hot
	bool AskFromLua(lua_State* L, std::string_view gadget, std::string_view callIn, int first) {
		const CUnit* actor = unitHandler.GetUnit(luaL_checkint(L, first));
		if (actor == nullptr) return true;
		if (callIn == "AllowCommand") return AskOrder(*actor, PlacedAsk::ReadCommand(L, first), gadget);
		if (callIn == "AllowUnitBuildStep") {
			const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, first + 2));
			return u == nullptr || Step(CallIn::BuildStep, *actor, u, u->id, luaL_checkfloat(L, first + 4), gadget);
		}
		if (callIn == "AllowFeatureBuildStep") {
			const CFeature* f = featureHandler.GetFeature(luaL_checkint(L, first + 2));
			return f == nullptr || Step(CallIn::FeatureStep, *actor, nullptr, f->id, luaL_checkfloat(L, first + 4), gadget);
		}
		const bool load = callIn == "AllowUnitTransportLoad";
		if (!load && callIn != "AllowUnitTransportUnload") luaL_error(L, "OrderRules.Ask: no such call-in");
		const CUnit* cargo = unitHandler.GetUnit(luaL_checkint(L, first + 3));
		if (cargo == nullptr) return true;
		const float3 pos(luaL_checkfloat(L, first + 6), luaL_checkfloat(L, first + 7), luaL_checkfloat(L, first + 8));
		return Transport(load ? CallIn::TransportLoad : CallIn::TransportUnload, *actor, *cargo, pos,
			lua_toboolean(L, first + 9) != 0, gadget);
	}

	Table table;

private:
	// the running rule for a synced caller, else nullptr
	static OrderRulesRule* Self(lua_State* L) {
		OrderRulesRule* r = static_cast<OrderRulesRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static int LHandles(lua_State* L) {
		const std::string gadget = luaL_checkstring(L, 1);
		const OrderRulesRule* r = Self(L);
		bool handles = false;
		if (r != nullptr && r->SwitchMode() == Mode::On) {
			// ord_transfer has no row: its work sets the fire state, which is Orders'
			handles = gadget == "ord_transfer" && Orders::Internal::State() != nullptr;
			for (const auto& list : r->table.groups) {
				for (const Group& g : list) handles = handles || (g.gadget == gadget && Natively(g, false));
			}
		}
		lua_pushboolean(L, handles);
		return 1;
	}

	static int LAtPlace(lua_State* L) {
		if (OrderRulesRule* r = Self(L); r != nullptr) r->atPlace = true;
		return 0;
	}

	static int LAsk(lua_State* L) {
		const std::string_view gadget = luaL_checkstring(L, 1);
		const std::string_view callIn = luaL_checkstring(L, 2);
		bool allow = true;
		if (OrderRulesRule* r = Self(L); r != nullptr && r->atPlace && !gadget.empty()) {
			const Check::Running running(NAME, Check::InCheck(NAME));   // as the chain runs a validator
			allow = r->AskFromLua(L, gadget, callIn, CALL_ARGS);
		}
		lua_pushboolean(L, allow);
		return 1;
	}

	static int LPassing(lua_State* L) {
		const std::string name = luaL_checkstring(L, 1);
		const bool on = lua_toboolean(L, 2);
		OrderRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		for (const CompiledRow& row : r->table.compiled) {
			if (r->table.config.rows[row.source].name != name) continue;
			int32_t& count = r->table.luaPassing[row.source];
			count = on ? count + 1 : (count > 0 ? count - 1 : 0);
		}
		return 0;
	}

	static int LValue(lua_State* L) {
		const std::string name = luaL_checkstring(L, 1);
		const float value = luaL_checkfloat(L, 2);
		OrderRulesRule* r = Self(L);
		bool taken = r != nullptr;
		if (taken) {
			Rows::GuardValues& v = r->table.config.values;
			if (name == "short_order_mu") v.short_order_mu = value;
			else if (name == "goal_cell_mu") v.goal_cell_mu = value;
			else if (name == "rest_short_mu") v.rest_short_mu = value;
			else if (name == "reclaim_latency_s") v.reclaim_latency_s = value;
			else taken = false;
		}
		lua_pushboolean(L, taken);
		return 1;
	}

	static int LAccepts(lua_State* L) {
		const int def = luaL_checkint(L, 1);
		const char* words = luaL_checkstring(L, 2);
		lua_pushboolean(L, Self(L) != nullptr && Orders::Internal::HandAccepts(def, words));
		return 1;
	}

	// taken whatever this rule's switch: system Orders' waypoint step reads it, also in check mode
	static int LWaypointAdvance(lua_State* L) {
		const int def = luaL_checkint(L, 1);
		const float elmos = luaL_checkfloat(L, 2);
		lua_pushboolean(L, CLuaHandle::GetHandleSynced(L) && Orders::Internal::HandWaypointAdvance(def, elmos));
		return 1;
	}

	static int LGoalCell(lua_State* L) {
		const OrderRulesRule* r = static_cast<const OrderRulesRule*>(Registry::Get().Find(NAME));
		if (r == nullptr || r->SwitchMode() == Mode::Check || !CLuaHandle::GetHandleSynced(L)) return 0;
		Core::Orders::State* state = Orders::Internal::State();
		const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
		if (state == nullptr || u == nullptr) return 0;
		Core::Orders::GoalCellRecord record;
		record.restX = luaL_checkfloat(L, 2);
		record.restZ = luaL_checkfloat(L, 3);
		record.x = luaL_checkfloat(L, 4);
		record.y = luaL_checkfloat(L, 5);
		record.z = luaL_checkfloat(L, 6);
		const auto slot = state->Track(u->id, u->unitDef->id);
		if (slot != Core::DenseIndex::NONE)
			Core::Orders::AddGoalCell(state->goalCells[slot], record, r->table.config.values.goal_records);
		return 0;
	}

	static int LTransportTimes(lua_State* L) {
		const int def = luaL_checkint(L, 1);
		Core::Orders::TransportTimes times;
		times.loadS = luaL_checkfloat(L, 2);
		times.unloadS = luaL_checkfloat(L, 3);
		times.dropAccuracy = luaL_checkfloat(L, 4);
		times.intervalS = luaL_checkfloat(L, 5);
		const bool taken = Self(L) != nullptr && def > 0 && def <= static_cast<int>(unitDefHandler->NumUnitDefs());
		if (taken) Orders::Internal::HandTransportTimes(def, times);
		lua_pushboolean(L, taken);
		return 1;
	}

	static int LPickupReach(lua_State* L) {
		const int def = luaL_checkint(L, 1);
		const float elmos = luaL_checkfloat(L, 2);
		OrderRulesRule* r = Self(L);
		const bool taken = r != nullptr && def > 0 && def <= static_cast<int>(unitDefHandler->NumUnitDefs());
		if (taken) {
			std::vector<float>& reach = r->table.pickupReach;
			if (def >= static_cast<int>(reach.size())) reach.resize(def + 1, 0.0f);
			reach[def] = elmos;
		}
		lua_pushboolean(L, taken);
		return 1;
	}

	bool atPlace = false;   // the game asks each gadget's rows itself; a new game has a new rule
};

OrderRulesRule* Live() {
	OrderRulesRule* r = static_cast<OrderRulesRule*>(Registry::Get().Find(NAME));
	return (r != nullptr && r->SwitchMode() == Rule::Mode::On) ? r : nullptr;
}

} // namespace

bool AskRows(lua_State* L, std::string_view gadget, std::string_view callIn, int first) {
	OrderRulesRule* r = Live();
	if (r == nullptr) return true;
	const Check::Running running(NAME, false);
	return r->AskFromLua(L, gadget, callIn, first);
}

OrderAnswer AskRow(const OrderAsk& ask, std::string_view gadget) {
	OrderRulesRule* r = Live();
	return r == nullptr ? OrderAnswer::Nothing : r->AskRow(ask, gadget);
}

void HandValues(const HandedRows& v) {
	OrderRulesRule* r = Live();
	if (r == nullptr) return;
	Rows::GuardValues& g = r->table.config.values;
	g.short_order_mu = v.shortOrderMu;
	g.goal_cell_mu = v.goalCellMu;
	g.rest_short_mu = v.restShortMu;
	g.reclaim_latency_s = v.reclaimLatencyS;
}

void HandPickupReach(int unitDefId, float elmos) {
	OrderRulesRule* r = Live();
	if (r == nullptr || unitDefId <= 0 || unitDefId > static_cast<int>(unitDefHandler->NumUnitDefs())) return;
	std::vector<float>& reach = r->table.pickupReach;
	if (unitDefId >= static_cast<int>(reach.size())) reach.resize(unitDefId + 1, 0.0f);
	reach[unitDefId] = elmos;
}

} // namespace KT1::OrderRules

namespace KT1 {

KT1_REGISTER_SYSTEM(OrderRules, 2200, OrderRules::OrderRulesRule)

} // namespace KT1
