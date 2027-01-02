/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: its config, its per-def data, and its passes among the gadgets (spc_staging.lua's and spc_cargo.lua's places).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Carry/HoverHeight.h"
#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/Carry/CarryApi.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Lua/LuaParser.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/TimeProfiler.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {

namespace CY = Core::Carry;

namespace {
constexpr const char* STAGING = "Air staging";
constexpr const char* CARGO = "Cargo capacity";
constexpr int32_t CMD_DOCK = 39500, CMD_CALL = 39501;   // DESIGN: the game's order ids
constexpr int SHIFT_OPTS = 5;          // DESIGN: AllowCommand's options
constexpr int PLAYER_ARG = 7;          // DESIGN: AllowCommand's playerID (negative: not a player's order, e.g. the rule's own)

std::vector<float> Numbers(const LuaTable& t) {
	std::vector<float> out;
	const int n = t.IsValid() ? t.GetLength() : 0;
	for (int i = 1; i <= n; ++i) out.push_back(t.GetFloat(i, 0));
	return out;
}
void Rows(const std::vector<float>& in, std::array<Core::Cargo::Room, Core::Cargo::CLASSES>& out) {
	size_t i = 0;
	for (Core::Cargo::Room& row : out) {
		for (float& x : row) {
			if (i < in.size()) x = in[i];
			++i;
		}
	}
}
std::map<std::string, std::vector<float>> Lists(const LuaTable& t) {
	std::map<std::string, std::vector<float>> out;
	std::vector<std::string> keys;
	if (t.IsValid()) t.GetKeys(keys);
	for (const std::string& k : keys) out[k] = Numbers(t.SubTable(k));
	return out;
}
std::string Lower(std::string s) {
	for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}
std::vector<float> Of(const std::map<std::string, std::vector<float>>& m, const std::string& code) {
	const auto it = m.find(code);
	return it != m.end() ? it->second : std::vector<float>();
}
float Above0(std::optional<float> v) { return v && *v > 0 ? *v : 0.0f; }
// "t<digit>-air-<letters>...": the letters
std::string AirKind(const std::string& code) {
	constexpr const char* AIR = "-air-";
	if (code.size() < 7 || code[0] != 't' || !std::isdigit(static_cast<unsigned char>(code[1])) || code.compare(2, 5, AIR) != 0) return {};   // DESIGN: the code's parts
	std::string out;
	for (size_t i = 7; i < code.size() && std::isalpha(static_cast<unsigned char>(code[i])); ++i) out += code[i];   // DESIGN: the code's parts
	return out;
}
Carry::OrderIn OrderAt(lua_State* L, int first) {   // u, def, team, cmd, params
	return {lua_toint(L, first), lua_toint(L, first + 1), lua_toint(L, first + 2), lua_toint(L, first + 3), PassDoors::Numbers(L, first + 4), false};   // DESIGN: the call-in's arguments
}
using PassDoors::Shift;
using PassDoors::Yes;
} // namespace

void Carry::LoadConfig(const LuaTable& t) {
	MU = t.GetFloat("elmos_per_mu", 8.0f);   // DESIGN: 1 map unit = 8 elmos
	config = {};
	config.need = Numbers(t.SubTable("need"));
	config.use = Numbers(t.SubTable("use"));
	config.lowFuel = t.GetFloat("low_fuel", 0);
	config.patrolDockHealth = t.GetFloat("patrol_dock_health", 0);
	config.patrolDockRadius = t.GetFloat("patrol_dock_radius", 0);   // map units
	config.repairSteps = t.GetFloat("repair_steps", 1);
	config.empty = {t.GetFloat("speed", 1), t.GetFloat("accel", 1), t.GetFloat("turn", 1)};
	config.slotBig = t.GetFloat("slot_big", 1);
	// PARITY (air audit 2026-12-19): the original's TransportSpeedReduction by tier (0.15, 0.30, 0.60; commanders and
	// others 1.0) and its floor at 30 % of the transport's base speed (cap 0.70 of it)
	config.cargoCap = t.GetFloat("cargo_cap", 0.70f);
	config.cargoT1 = t.GetFloat("cargo_reduction_t1", 0.15f);
	config.cargoT2 = t.GetFloat("cargo_reduction_t2", 0.30f);
	config.cargoT3 = t.GetFloat("cargo_reduction_t3", 0.60f);
	config.cargoCommander = t.GetFloat("cargo_reduction_commander", 1.0f);
	config.cargoOther = t.GetFloat("cargo_reduction_other", 1.0f);
	const LuaTable classes = t.SubTable("size_of_class"), slots = t.SubTable("slot_size"), none = t.SubTable("no_pad_use"), each = t.SubTable("pad_size_each");
	std::vector<int> ids;
	classes.GetKeys(ids);
	for (const int c : ids) config.sizeOfClass[c] = classes.GetInt(c, 0) - 1;   // DESIGN: 1 small, 2 medium, 3 large
	std::vector<std::string> keys;
	slots.GetKeys(keys);
	for (const std::string& k : keys) config.slotSize[k] = slots.GetFloat(k, 1);
	keys.clear();
	none.GetKeys(keys);
	for (const std::string& k : keys) if (none.GetBool(k, false)) config.noPadUse.insert(k);
	keys.clear();
	each.GetKeys(keys);
	for (const std::string& k : keys) config.padEach[k] = each.GetFloat(k, 1);
	config.spacing = Lists(t.SubTable("load_spacing"));
	config.loadTime = Lists(t.SubTable("load_time"));
}
void Carry::ConfigValues(Data::Values& v) const {
	v.Add("elmos_per_mu", MU);
	v.Add("low_fuel", config.lowFuel);
	v.Add("patrol_dock_health", config.patrolDockHealth);
	v.Add("patrol_dock_radius", config.patrolDockRadius);
	v.Add("repair_steps", config.repairSteps);
	v.Add("speed", config.empty.speed);
	v.Add("accel", config.empty.accel);
	v.Add("turn", config.empty.turn);
	v.Add("cargo_cap", config.cargoCap);
	v.Add("cargo_reduction_t1", config.cargoT1);
	v.Add("cargo_reduction_t2", config.cargoT2);
	v.Add("cargo_reduction_t3", config.cargoT3);
	v.Add("cargo_reduction_commander", config.cargoCommander);
	v.Add("cargo_reduction_other", config.cargoOther);
}

CY::Def Carry::DefOf(const UnitDef& ud) const {
	using namespace DefParams;
	CY::Def d;
	const std::string code = Lower(Text(ud, "eco_code"));
	if (const auto c = Num(ud, "carry_class")) {
		const auto it = config.sizeOfClass.find(static_cast<int>(*c));
		if (it != config.sizeOfClass.end()) d.size = it->second;
	}
	const bool transport = Has(ud, "spc_slots_small") || Has(ud, "spc_slots_medium");
	d.hasSlots = transport || Has(ud, "spc_slots_large");
	if (d.hasSlots) {
		d.slots = {Num(ud, "spc_slots_small").value_or(0.0f), Num(ud, "spc_slots_medium").value_or(0.0f), Num(ud, "spc_slots_large").value_or(0.0f)};
		d.unloadInterval = Num(ud, "spc_unload_interval");   // DESIGN: the parity set has none (all riders go in one step)
	}
	if (Has(ud, "spc_carry_storage_slots")) {
		d.storage = Num(ud, "spc_carry_storage_slots");
		d.loadRate = Num(ud, "spc_load_rate");
		d.launchInterval = Num(ud, "spc_launch_interval").value_or(d.launchInterval);
		d.naval = Is(ud, "spc_naval", "1") || (!Is(ud, "eco_mode", "aircraft") && !Is(ud, "spc_naval", "0"));
		d.spacing = Of(config.spacing, code);
		d.loadTime = Of(config.loadTime, code);
		if (d.loadTime.size() < 2) d.loadTime.clear();   // DESIGN: two points
	}
	d.padSlots = Num(ud, "spc_dock_slots");
	if (const auto it = config.padEach.find(code); it != config.padEach.end()) d.padEach = it->second;
	d.refuel = Num(ud, "spc_refuel_rate");
	d.repairAmount = Above0(Num(ud, "spc_dock_repair_amount"));
	d.repairEnergy = Above0(Num(ud, "spc_dock_repair_energy"));
	d.fuelCap = Above0(Num(ud, "spc_fuel_capacity"));
	const std::string accepts = "," + Text(ud, "spc_accepts") + ",";
	d.canTransport = transport;
	d.canDock = accepts.find(",dock,") != std::string::npos && !(transport && Is(ud, "air_transport", "1")) && config.noPadUse.count(code) == 0;
	d.canCall = accepts.find(",call_carrier,") != std::string::npos;
	if (const std::string kind = AirKind(code); !kind.empty()) d.padSize = CY::PadCost(config.slotSize, code, kind, config.slotBig);   // owner 2026-12-19: by the original's size class
	d.winged = Is(ud, "supcom_air_winged", "1");
	d.idleLand = Num(ud, "air_idle_land_delay");
	d.transportHoverHeight = CY::TransportHoverHeightOf(Num(ud, "supcom_air_transport_hover_height"), Num(ud, "supcom_air_load_height"));   // DS-000050
	d.rise90 = Num(ud, "supcom_air_rise_90");
	d.airSphere = Num(ud, "supcom_air_size_sphere");   // MOV-015 v5: the flying sphere's radius, elmos (already scaled at bake)
	d.climbRate = Num(ud, "supcom_air_climb_rate");
	d.combatTurn = Num(ud, "supcom_air_combat_turn_rate");
	{   // the speed this unit takes off a transport that carries it, map units a second in the config and the customparam
		float reduction = 0;
		if (const auto own = Num(ud, "transport_speed_reduction")) reduction = *own;
		else if (Is(ud, "command_unit", "1") || Is(ud, "icon_cmd", "cmd") || Is(ud, "icon_cmd", "support")) reduction = config.cargoCommander;
		else if (Is(ud, "eco_mode", "surface ship") || Is(ud, "eco_mode", "submarine") || ud.floatOnWater || ud.canSubmerge) reduction = config.cargoOther;
		else if (ud.canfly || Is(ud, "eco_mode", "aircraft")) reduction = 0;   // an aircraft carries no default: skipped
		else if (ud.IsImmobileUnit() || ud.IsBuildingUnit() || !ud.canmove) reduction = config.cargoOther;
		else {
			int tier = 0;
			if (code.size() >= 2 && code[0] == 't' && std::isdigit(static_cast<unsigned char>(code[1]))) tier = code[1] - '0';
			else if (const auto t = Num(ud, "eco_tier")) tier = static_cast<int>(*t);
			else if (const auto t = Num(ud, "tier")) tier = static_cast<int>(*t);
			reduction = tier == 1 ? config.cargoT1 : tier == 2 ? config.cargoT2 : tier == 3 ? config.cargoT3 : config.cargoOther;
		}
		d.transportReduction = reduction * (MU > 0 ? MU : 8.0f);   // to elmos a second, the unit of a def's and a move type's max speed
	}
	return d;
}

namespace {
std::vector<float> slows;   // by unit def id: what CarryApi.h answers, rebuilt with the defs
}
float CarryFacts::TransportSlow(int unitDef) {
	return unitDef > 0 && static_cast<size_t>(unitDef) < slows.size() ? slows[static_cast<size_t>(unitDef)] : 0.0f;
}

void Carry::BuildDefs() {
	Rows(config.need, state.room.need);
	Rows(config.use, state.room.use);
	state.lowFuel = config.lowFuel;
	state.repairSteps = config.repairSteps;
	state.empty = config.empty;
	state.cargoCap = config.cargoCap;
	state.defs.assign(static_cast<size_t>(unitDefHandler->NumUnitDefs()) + 1, {});
	slows.assign(state.defs.size(), 0.0f);
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0 || static_cast<size_t>(ud.id) >= state.defs.size()) continue;
		const Core::Carry::Def& d = state.defs[static_cast<size_t>(ud.id)] = DefOf(ud);
		// PARITY:lua ui/game/unitviewDetail.lua:800-806: stated for what a transport carries on land, not the giants
		if (d.size != Core::Cargo::NO_SIZE && !ud.canfly && !ud.IsImmobileUnit() && DefParams::Num(ud, "eco_tier") != 4.0f)
			slows[static_cast<size_t>(ud.id)] = d.transportReduction;
	}
}

void Carry::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({STAGING, -1, {"GameFrame", "UnitDamaged", "UnitCreated", "UnitGiven", "CommandFallback", "AllowCommand", "UnitCommand", "UnitDestroyed"}, {}, {}});   // DESIGN: the gadget layer
	out.push_back({CARGO, -1, {"GameFrame", "UnitLoaded", "UnitUnloaded", "AllowCommand", "AllowUnitTransport", "AllowUnitTransportLoad", "AllowUnitTransportUnload", "UnitPreDamaged", "UnitDestroyed"}, {}, {}});
}
void Carry::RunPass(const std::string& name, int frame) {
	ScopedTimer t(hashString("KT1::Carry"));
	if (name == STAGING) {
		LandedFrame();   // MOV-015 v5: the landed-state edges, each step
		PadsFrame(frame);
	}
	else CargoFrame(frame);
}

void Carry::Buttons(CUnit& u) {
	const Def& d = state.Of(u.unitDef->id);
	SCommandDescription c;
	c.mouseicon = "Guard";
	if (d.canDock) {
		c.id = CMD_DOCK;
		c.type = CMDTYPE_ICON_UNIT;
		c.name = "Dock";
		c.action = "dock";
		c.tooltip = "Dock at an air pad or carrier (SPC-009)";
		Doors::InsertDesc(u, c);
	}
	if (!d.canCall) return;
	c.id = CMD_CALL;
	c.type = CMDTYPE_ICON;
	c.name = "Call transport";
	c.action = "callcarrier";
	c.tooltip = "Call the nearest free transport to load this unit";
	Doors::InsertDesc(u, c);
}

OrderAnswer Carry::PassAllow(const std::string& name, const OrderAsk& ask) {
	if (name != STAGING) return ask.Id() == CMD_LOAD_UNITS || ask.Id() == CMD_UNLOAD_UNITS || ask.Id() == CMD_UNLOAD_UNIT ? OrderAnswer::Ask : OrderAnswer::Nothing;
	const Allow r = AllowOrder({ask.unit, ask.def, ask.team, ask.Id(), ask.params, ask.Shift(), ask.player >= 0});
	CUnit* u = r == Allow::Refuse ? Doors::Unit(ask.unit) : nullptr;
	if (u != nullptr) Doors::Refuse(*u, ask.Id() == CMD_CALL ? "callcarrier" : "dock");
	return OrderSays(r == Allow::Yes);
}
bool Carry::PassHears(const std::string& name, const OrderAsk& order) {
	if (name == STAGING) Ordered(order.unit, order.Id());
	return true;
}

int Carry::StagingCallIn(const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first);
	if (callin == "UnitDamaged") {
		const float damage = lua_tofloat(L, first + 3);   // DESIGN: the call-in's arguments
		if (damage > 0) Damaged(unit, damage);
	} else if (callin == "UnitCreated") {
		Created(unit, lua_toint(L, first + 1));
		if (CUnit* u = Doors::Unit(unit)) Buttons(*u);
	} else if (callin == "UnitGiven") {
		PlatformChanged(unit);
	} else if (callin == "UnitCommand") {
		Ordered(unit, lua_toint(L, first + 3));           // DESIGN: the call-in's arguments
	} else if (callin == "UnitDestroyed") {
		PadsDestroyed(unit);
	} else if (callin == "CommandFallback") {
		const OrderIn o = OrderAt(L, first);
		if (o.id != CMD_DOCK) return Yes(L, false);
		bool remove = false;
		Fallback(o, remove);
		return Yes(L, true) + Yes(L, remove);
	} else if (callin == "AllowCommand") {
		OrderIn o = OrderAt(L, first);
		o.shift = Shift(L, first + SHIFT_OPTS);
		o.player = lua_toint(L, first + PLAYER_ARG) >= 0;
		const Allow r = AllowOrder(o);
		CUnit* u = r == Allow::Refuse ? Doors::Unit(unit) : nullptr;
		if (u != nullptr) Doors::Refuse(*u, o.id == CMD_CALL ? "callcarrier" : "dock");
		return Yes(L, r == Allow::Yes);
	}
	return 0;
}

void Carry::CarrierGone(int32_t unit) {
	CargoDeath* death = state.StoredCount(unit) > 0 ? CargoDeath::Find() : nullptr;   // ORD-014 v3 R4
	if (death != nullptr) {
		death->RemoveStored(unit);
		death->Flush();
	}
	CargoDestroyed(unit);
}

int Carry::CargoCallIn(const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first);
	if (callin == "UnitLoaded") {
		Loaded(unit, lua_toint(L, first + 1), lua_toint(L, first + 3));   // DESIGN: the call-in's arguments
	} else if (callin == "UnitUnloaded") {
		Unloaded(unit, lua_toint(L, first + 3));                          // DESIGN: the call-in's arguments
	} else if (callin == "AllowCommand") {
		const int32_t cmd = lua_toint(L, first + 3);                      // DESIGN: the call-in's arguments
		const bool cargo = cmd == CMD_LOAD_UNITS || cmd == CMD_UNLOAD_UNITS || cmd == CMD_UNLOAD_UNIT;
		if (!cargo) return Yes(L, true);
		OrderIn o = OrderAt(L, first);
		o.shift = Shift(L, first + SHIFT_OPTS);
		return Yes(L, AllowCargoOrder(o));
	} else if (callin == "AllowUnitTransport") {
		return Yes(L, TakesClass(lua_toint(L, first + 1), lua_toint(L, first + 4)));   // DESIGN: the call-in's arguments
	} else if (callin == "AllowUnitTransportLoad") {
		return Yes(L, AllowLoad(unit, lua_toint(L, first + 3)));          // DESIGN: the call-in's arguments
	} else if (callin == "AllowUnitTransportUnload") {
		const Def& d = state.Of(lua_toint(L, first + 1));
		return Yes(L, !(d.hasSlots && d.unloadInterval));
	} else if (callin == "UnitPreDamaged") {
		const float damage = lua_tofloat(L, first + 3);                   // DESIGN: the call-in's arguments
		lua_pushnumber(L, PreDamaged(unit, damage) ? 0.0f : damage);
		return 1;
	} else if (callin == "UnitDestroyed") {
		CarrierGone(unit);
	}
	return 0;
}

bool Carry::PassGone(const std::string& name, const UnitGone& gone) {
	if (name == STAGING) PadsDestroyed(gone.unit);
	else CarrierGone(gone.unit);
	return true;
}

bool Carry::PassBlow(const std::string& name, Blow& blow) {
	if (name == STAGING) return false;
	if (PreDamaged(blow.unit, blow.damage)) blow.damage = 0.0f;
	return true;
}
bool Carry::PassHit(const std::string& name, const Blow& hit) {
	if (name != STAGING) return false;
	if (hit.damage > 0) Damaged(hit.unit, hit.damage);
	return true;
}

int Carry::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	return name == STAGING ? StagingCallIn(callin, L, first) : CargoCallIn(callin, L, first);
}

} // namespace KT1
