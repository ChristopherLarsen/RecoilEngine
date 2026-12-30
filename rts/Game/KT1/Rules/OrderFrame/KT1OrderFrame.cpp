/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: OrderFrame (version 1; LUA-FREE). What the order gadgets held beside the rules Orders, AMove and OrderRules: the running data
// set's values, the take-over of the order turn and its step at the gadget's place, a new unit's order buttons and first fire state.
//
// Replaces:   LuaRules/Gadgets/ord_orders.lua; the values of mov_short_order, mov_goal_cell, ord_edge, ord_reclaim_still and
//             LuaRules/kt1/order_rules.lua (their places are passes of OrderRules)
// Switch:     mod option kt1_orderframe (default on); needs kt1_orders, kt1_amove, kt1_targeting and kt1_orderrules on
// Config:     gamedata/kt1/orderframe.lua
// Timer:      none of its own (KT1::Orders and KT1::AMove time the step)
// Place:      the H07 pass "Orders" at layer 0
// Synced:     yes; keeps nothing (Persist::Stateless): what it hands over the rules save
//
// The turn is taken over at the first call-in, not at Start: a loaded game has it from Orders' save.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <string>
#include <variant>
#include <vector>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/SubDive/DiveState.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Buttons.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/KT1/Rules/OrderRules/OrderRulesAdapter.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/MapDamage.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Log/ILog.h"
#include "System/SupComSimSwitch.h"

namespace KT1 {

namespace {

namespace CO = Core::Orders;
namespace OI = Orders::Internal;

constexpr const char* NAME = "OrderFrame";
constexpr const char* PASS = "Orders";
constexpr const char* ROWS = "ord_orders";
constexpr float RECLAIM_LATENCY_S = 0.1f;   // PARITY (ord_reclaim_still.lua): seconds stopped in reach before work starts (reference fixture: 3 ticks)
constexpr int AMOVE = CO::CUSTOM_AMOVE, DIVE = CO::CUSTOM_DIVE, FIRE = CO::CUSTOM_FIRE_STATE,
	STAY = CO::CUSTOM_STAY_IN_WATER;

CO::FireState FireNamed(const std::string& name) {
	for (int i = 0; i < static_cast<int>(CO::FireState::Count); ++i)
		if (name == CO::FireStateName(static_cast<CO::FireState>(i))) return static_cast<CO::FireState>(i);
	return CO::FireState::Free;
}
std::string Custom(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it != def.customParams.end() ? it->second : std::string();
}
bool Transport(const UnitDef& def) { return def.transportCapacity > 0 || def.IsTransportUnit(); }

class OrderFrame : public Rule {
public:
	OrderFrame() : Rule({NAME, 1, true, "ord_orders; mov_short_order, mov_goal_cell, ord_edge, ord_reclaim_still: values", true, false, false, Core::Registry::Persist::Stateless}) {}

	void LoadConfig(const LuaTable& t) override {
		const LuaTable o = t.SubTable("ord");
		turn.guardCheckS = o.GetFloat("guard_check_interval", 0);
		turn.patrolCheckS = o.GetFloat("patrol_check_interval", 0);
		turn.fightCheckS = o.GetFloat("fight_check_interval", 0);
		turn.guardRadius = o.GetFloat("guard_radius", 0);
		turn.repairThreshold = o.GetFloat("patrol_repair_threshold", 0);
		turn.massGate = o.GetFloat("patrol_mass_gate", 0);
		turn.energyGate = o.GetFloat("patrol_energy_gate", 0);
		turn.pursuitMu = o.GetFloat("patrol_pursuit_limit", 0);
		turn.arrivalMu = o.GetFloat("arrival_radius", 0);
		turn.giveUpS = o.GetFloat("give_up_time", 0);
		turn.selfDestructS = o.GetFloat("selfdestruct_delay", 0);
		turn.schedule = turn.skipFarOrderFill = turn.skipFarRefill = turn.fillBudget = true;
		turn.stepAll = false;
		const LuaTable f = t.SubTable("fire");
		structure = FireNamed(f.GetString("structure", "ground"));
		experimental = FireNamed(f.GetString("experimental", "ground"));
		command = FireNamed(f.GetString("command", "ground"));
		other = FireNamed(f.GetString("other", "free"));
		experimentalTier = f.GetFloat("experimental_tier", 0);
		const LuaTable r = t.SubTable("rows");
		rows.shortOrderMu = r.GetFloat("short_order_mu", 0);
		rows.goalCellMu = r.GetFloat("goal_cell_mu", 0);
		rows.restShortMu = r.GetFloat("rest_short_mu", 0);
		const LuaTable w = t.SubTable("waypoint");
		for (int i = 1; i <= w.GetLength(); ++i) waypoint[w.SubTable(i).GetString("name", "")] = w.SubTable(i).GetFloat("advance", 0);
		const LuaTable a = t.SubTable("accepts");
		for (int i = 1; i <= a.GetLength(); ++i) accepts[a.SubTable(i).GetString("code", "")] = a.SubTable(i).GetString("words", "");
		const LuaTable p = t.SubTable("pickup");
		for (int i = 1; i <= p.GetLength(); ++i) pickup[p.SubTable(i).GetString("code", "")] = p.SubTable(i).GetFloat("reach", 0);
		base = Times(t.SubTable("transport_default"), {0, 0, 0, -1});   // DESIGN: no set-down interval
		const LuaTable x = t.SubTable("transport");
		for (int i = 1; i <= x.GetLength(); ++i) times[x.SubTable(i).GetString("code", "")] = Times(x.SubTable(i), base);
	}

	void Start() override {
		turn.routeFollow = SupComSimSwitch::Get("SupComRouteFollow", false);   // the mod option supcomroutefollow
		turn.terrainDeforms = !mapDamage->Disabled();
		rows.reclaimLatencyS = RECLAIM_LATENCY_S;
		OrderRules::HandValues(rows);
		for (unsigned id = 1; id <= unitDefHandler->NumUnitDefs(); ++id) {
			const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
			if (def == nullptr) continue;
			const int d = static_cast<int>(id);
			const std::string code = Custom(*def, "eco_code");
			if (const auto w = waypoint.find(def->name); w != waypoint.end()) OI::HandWaypointAdvance(d, w->second);
			if (def->customParams.count("ord_accepts") == 0)
				if (const auto a = accepts.find(code); a != accepts.end()) OI::HandAccepts(d, a->second);
			if (!Transport(*def)) continue;
			if (const auto p = pickup.find(code.empty() ? def->name : code); p != pickup.end()) OrderRules::HandPickupReach(d, p->second);
			const auto at = times.find(code);
			OI::HandTransportTimes(d, at != times.end() ? at->second : base);
		}
		amove.assign(unitDefHandler->NumUnitDefs() + 1, 0);
		for (unsigned id = 1; id <= unitDefHandler->NumUnitDefs(); ++id) {
			const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
			float range = 0;
			for (unsigned i = 0; i < def->NumWeapons(); ++i) {
				const WeaponDef* wd = def->GetWeapon(i).def;
				if (wd != nullptr && wd->customParams.count("interceptor") == 0) range = std::max(range, wd->range);
			}
			amove[id] = range > 0 && def->canmove && !def->IsFactoryUnit() ? 1 : 0;
		}
	}

	void LuaPasses(std::vector<LuaPass>& out) const override {
		out.push_back({PASS, 0, {"GameFrame", "UnitCreated", "UnitFinished", "AllowCommand", "AllowUnitBuildStep", "AllowUnitTransportLoad", "AllowUnitTransportUnload"}});
	}
	void RunPass(const std::string&, int) override {
		Take();
		OI::StepTurn();
		OI::StepAutoSurface();
	}
	OrderAnswer PassAllow(const std::string&, const OrderAsk& ask) override {
		Take();
		return OrderRules::AskRow(ask, ROWS);
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		Take();
		if (callin == "UnitCreated") {
			const CUnit* builder = lua_isnumber(L, first + 3) ? Doors::Unit(lua_tointeger(L, first + 3)) : nullptr;   // UnitCreated(unit, def, team, builder)
			if (CUnit* u = Doors::Unit(luaL_checkint(L, first))) Created(*u, builder);
			return 0;
		}
		if (callin == "UnitFinished") {
			CUnit* u = Doors::Unit(luaL_checkint(L, first));
			const auto* mt = u ? dynamic_cast<const CSupComGroundMoveType*>(u->moveType) : nullptr;
			if (mt == nullptr) return 0;
			// 03-122, MOV-011 v5: a built destroyer comes up and a built mobile sonar goes down, by the normal dive order
			// (its time and its button).
			if (mt->IsSubmarine() && KT1::Core::SubDive::TogglesWhenBuilt(Custom(*u->unitDef, "supcom_dive_on_completion") == "1",
					mt->DepthStartFrame(), gs->frameNum))
				OI::SetDive(u->id, !mt->IsSubmergedOrdered());
			// 03-120: only human armies lock by default. Movement refuses the lock on land.
			if (mt->StayInWaterCapable() && MatchEndApi::Human(u->team))
				OI::SetStayInWater(u->id, true);
			return 0;
		}
		lua_pushboolean(L, OrderRules::AskRows(L, ROWS, callin, first));
		return 1;
	}

private:
	static CO::TransportTimes Times(const LuaTable& t, const CO::TransportTimes& none) {
		CO::TransportTimes v;
		v.loadS = t.GetFloat("load_s", none.loadS);
		v.unloadS = t.GetFloat("unload_s", none.unloadS);
		v.dropAccuracy = t.GetFloat("drop_accuracy", none.dropAccuracy);
		v.intervalS = t.GetFloat("interval_s", none.intervalS);
		return v;
	}

	void Take() {
		if (OI::StepTaken() || OI::TakeTurn(turn)) return;
		LOG_L(L_FATAL, "[KT1] kt1_orderframe needs kt1_orders, kt1_amove, kt1_targeting and kt1_orderrules on: no unit order would run");
		std::abort();
	}

	// ORD-010 v5 R1 defaults: ground for structures, experimental units and command units, free for every other unit
	CO::FireState Default(const UnitDef& def) const {
		if (!def.canmove) return structure;
		const std::string tier = Custom(def, "tier");
		if ((tier.empty() ? 1.0f : std::strtof(tier.c_str(), nullptr)) >= experimentalTier) return experimental;
		return Custom(def, "command_unit") == "1" ? command : other;
	}

	// a factory's build takes the factory's fire state (the original's CFactoryBuildTask SetFireState after the unit's
	// own default); an engineer's build keeps its default
	static bool FactoryFire(const CUnit* builder, CO::FireState& fire) {
		if (builder == nullptr || builder->unitDef == nullptr || !builder->unitDef->IsFactoryUnit()) return false;
		const auto it = builder->modParams.find("fire_state");
		if (it == builder->modParams.end()) return false;
		const std::string* name = std::get_if<std::string>(&it->second.value);
		return name != nullptr && CO::ParseFireState(*name, fire);
	}

	void Created(CUnit& u, const CUnit* builder = nullptr) {
		const UnitDef& def = *u.unitDef;
		CO::FireState factory = CO::FireState::Free;
		const CO::FireState fire = CO::BuiltFireState(Default(def), FactoryFire(builder, factory) ? &factory : nullptr);
		const bool button = Buttons::Edit(u, CMD_FIRE_STATE, [](SCommandDescription& d) {
			d.hidden = true;
			d.action = "firestate_engine";   // renamed: the fire-state key reaches the game's button
		});
		if (button) {
			SCommandDescription d = Buttons::Make(FIRE, CMDTYPE_ICON_MODE, "Fire state", "firestate");
			d.tooltip = "Fire state: hold, free or ground (ORD-010)";
			d.params = {std::to_string(static_cast<int>(fire)), "Hold", "Free", "Ground"};
			Buttons::Add(u, std::move(d));
		}
		OI::SetFireState(u.id, fire);
		Buttons::Edit(u, CMD_MOVE_STATE, [](SCommandDescription& d) { d.hidden = true; });   // ORD-010 v6 R1d: no movement stance
		if (amove[def.id] != 0) {            // the attack-move order (hidden: the tile is CMD.FIGHT's)
			SCommandDescription d = Buttons::Make(AMOVE, CMDTYPE_ICON_MAP, "Attack-move", "ord_attack_move");
			d.hidden = true;
			Buttons::Add(u, std::move(d));
		}
		if (def.canGuard && def.canmove && !def.IsImmobileUnit()) {   // the guard of a spot (hidden: the tile is CMD.GUARD's)
			SCommandDescription d = Buttons::Make(CO::CUSTOM_GUARD_GROUND, CMDTYPE_ICON_MAP, "Guard", "ord_guard_ground");
			d.hidden = true;
			Buttons::Add(u, std::move(d));
		}
		if (Custom(def, "supcom_submarine") == "1") {
			SCommandDescription d = Buttons::Make(DIVE, CMDTYPE_ICON_MODE, "Dive", "dive");
			d.tooltip = "Dive or surface (ORD-008)";
			const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
			d.params = {mt && mt->IsSubmergedOrdered() ? "1" : "0", "Surfaced", "Submerged"};
			Buttons::Add(u, std::move(d));
			SCommandDescription a = Buttons::Make(CO::CUSTOM_AUTO_SURFACE, CMDTYPE_ICON_MODE, "Auto-surface", "auto_surface");
			a.tooltip = "Surface to attack what the sub cannot hit from below; off: drop that order (13-006)";
			// port 13-006: the mode a sub starts in is its def's customParams auto_surface_to_attack (absent: off)
			const bool autoOn = Custom(def, "auto_surface_to_attack") == "1";
			a.params = {autoOn ? "1" : "0", "Stay down", "Auto-surface"};
			Buttons::Add(u, std::move(a));
			OI::SetAutoSurface(u.id, autoOn);
		}
		// the button only where the engine can honour it: the move type is capable exactly when both
		// customParams are set, the def has supcom_move, and the water def resolves with the primary footprint
		if (const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
				mt != nullptr && mt->StayInWaterCapable()) {
			SCommandDescription d = Buttons::Make(STAY, CMDTYPE_ICON_MODE, "Stay in water", "stay_in_water");
			d.tooltip = "Stay in water or may go ashore (03-120)";
			// ICON_MODE labels follow the mode index (0: may go ashore, 1: stay in water), as the Dive button's do
			d.params = {mt->IsStayInWater() ? "1" : "0", "May go ashore", "Stay in water"};
			Buttons::Add(u, std::move(d));
		}
	}

	OI::TurnValues turn;
	OrderRules::HandedRows rows;
	CO::FireState structure = CO::FireState::Ground, experimental = CO::FireState::Ground, command = CO::FireState::Ground, other = CO::FireState::Free;
	float experimentalTier = 0;
	std::map<std::string, float> waypoint, pickup;   // elmos, by def name and by transport code
	std::map<std::string, std::string> accepts;      // by code
	std::map<std::string, CO::TransportTimes> times; // by transport code; base: the rest
	CO::TransportTimes base;
	std::vector<char> amove;                         // by def id: attack-moves
};

} // namespace

// ORDER: 4846, no phase: the pass runs at its layer. After every rule it hands values to
KT1_REGISTER_SYSTEM(OrderFrame, 4846, OrderFrame)

} // namespace KT1
