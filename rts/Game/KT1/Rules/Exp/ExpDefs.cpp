/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Exp: its config, its defs from the unit defs, and its pass at spc_exp.lua's place among the gadgets.
#pragma GCC optimize("fp-contract=off")

#include <cctype>
#include <string>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Exp/ExpRule.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Lua/LuaParser.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace EX = Core::Exp;
using PassDoors::Yes;

namespace {
int32_t DefId(const std::string& name) {
	const UnitDef* ud = name.empty() ? nullptr : unitDefHandler->GetUnitDefByName(name);
	return ud != nullptr ? ud->id : 0;
}
std::string Lower(std::string s) {
	for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}
} // namespace

void Exp::LoadConfig(const LuaTable& t) {
	MU = t.GetFloat("elmos_per_mu", 8.0f);   // DESIGN: 1 map unit = 8 elmos
	FPS = Core::Rate::StepsPerSecond();
	const LuaTable list = t.SubTable("remnant");
	std::vector<std::string> codes;
	if (list.IsValid()) list.GetKeys(codes);
	remnants.clear();
	for (const std::string& code : codes) {
		const LuaTable r = list.SubTable(code);
		EX::Remnant& v = remnants[code];
		v = {r.GetFloat("appear_delay", 0), r.GetFloat("wander_range", 0), r.GetFloat("beam_damage", 0), r.GetFloat("beam_rate", 0), r.GetFloat("beam_range", 0), {}, r.GetBool("on_reclaim", false)};
		if (r.KeyExists("lifetime")) v.lifetime = r.GetFloat("lifetime", 0);
	}
}
void Exp::ConfigValues(Data::Values& v) const { v.Add("elmos_per_mu", MU); }

void Exp::BuildDefs() {
	using namespace DefParams;
	state.defs.assign(static_cast<size_t>(unitDefHandler->NumUnitDefs()) + 1, {});
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0 || static_cast<size_t>(ud.id) >= state.defs.size()) continue;
		EX::Def& d = state.defs[static_cast<size_t>(ud.id)];
		d.builder = Is(ud, "spc_unit_builder", "1") || Is(ud, "spc_unit_builder", "true");   // design data bakes flags as "true"
		d.flies = ud.canfly;
		d.pod = DefId(Text(ud, "spc_pod_unit"));
		d.spawn = DefId(Text(ud, "spc_death_spawn"));
		d.egg = DefId(Text(ud, "spc_egg_unit"));
		if (d.spawn == 0) continue;
		const auto it = remnants.find(Lower(Text(ud, "eco_code")));
		EX::Remnant& v = d.remnant;
		if (it != remnants.end()) v = it->second;
		v.delay = Num(ud, "spc_remnant_appear_delay").value_or(v.delay);
		v.wander = Num(ud, "spc_remnant_wander_range").value_or(v.wander);
		v.damage = Num(ud, "spc_remnant_beam_damage").value_or(v.damage);
		v.rate = Num(ud, "spc_remnant_beam_rate").value_or(v.rate);
		v.range = Num(ud, "spc_remnant_beam_range").value_or(v.range);
		if (const auto life = Num(ud, "spc_remnant_lifetime")) v.lifetime = life;
		if (Has(ud, "spc_remnant_on_reclaim")) v.reclaim = !Is(ud, "spc_remnant_on_reclaim", "0");   // v10: none on reclaim unless set
	}
}

void Exp::Flush() {
	const std::vector<Doors::Note> list = std::move(notes);
	notes.clear();
	for (const Doors::Note& n : list) {
		const int32_t id = static_cast<int32_t>(n.values[0]);
		CUnit* u = Doors::Unit(id);
		if (u == nullptr) continue;
		if (n.kind == "remnant") {         // its arrival shows; a unit just made is not selected
			u->noSelect = true;
			Fx::Remnant(id, float3(n.values[1], n.values[2], n.values[3]));   // DESIGN: x, y, z
		} else {
			EcoFrameApi::NoBlast(id, true);
			Doors::Kill(*u, false, true);
		}
	}
}

void Exp::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Experimental builders", 1, {"GameFrame", "AllowCommand", "UnitCreated", "UnitFinished", "UnitPreDamaged", "UnitDestroyed", "UnitGiven"}, {}, {}});   // DESIGN: the gadget layer
}
void Exp::RunPass(const std::string&, int frame) {
	ScopedTimer t(hashString("KT1::Exp"));
	Frame(frame);
	Glow(frame);
	Flush();
}
OrderAnswer Exp::PassAllow(const std::string&, const OrderAsk& ask) { return state.Of(ask.def).builder ? OrderAnswer::Ask : OrderAnswer::Nothing; }
bool Exp::PassBlow(const std::string&, Blow& blow) {   // R7: a remnant cannot be damaged or killed
	if (state.IsRemnant(blow.unit)) blow.damage = blow.push = 0;
	return true;
}
int Exp::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first), def = lua_toint(L, first + 1), team = lua_toint(L, first + 2);
	if (callin == "AllowCommand") {
		if (!state.Of(def).builder) return Yes(L, true);
		return Yes(L, Allow(unit, def, lua_toint(L, first + 3), PassDoors::Numbers(L, first + 4), PassDoors::Shift(L, first + 5)));   // DESIGN: the call-in's arguments
	}
	if (callin == "UnitPreDamaged") {      // R7: a remnant cannot be damaged or killed
		if (!state.IsRemnant(unit)) return 0;
		lua_pushnumber(L, 0);
		lua_pushnumber(L, 0);
		return 2;                          // DESIGN: the values pushed
	}
	if (callin == "UnitCreated" && lua_isnumber(L, first + 3)) Created(unit, def, lua_toint(L, first + 3));   // DESIGN: the call-in's arguments
	if (callin == "UnitGiven") {
		// V19: the product in the making does not change owner (PARITY: lua/SimUtils.lua:380); asked before the books forget it
		if (auto* b = dynamic_cast<CBuilder*>(Doors::Unit(unit)); b != nullptr && b->KT1InsideJob() != nullptr) b->StopBuild();
		LeaveBays(unit);
		state.UnitGone(unit);
		// PARITY:lua/SimUtils.lua:386: an owner change makes a new vehicle, so its factory's rally point is worked out anew
		if (const CUnit* u = Doors::Unit(unit); u != nullptr && !u->beingBuilt) SetHome(unit, def);
	}
	if (callin == "UnitFinished") {
		Finished(unit, def, team);
		Flush();
	}
	if (callin == "UnitDestroyed") {
		const CUnit* u = Doors::Unit(unit);
		// captured, recalled or taken by a script: nobody killed it, so it leaves nothing. PARITY: XSL0401_Script.lua:38-44, :140 (OnReclaimed and the death thread only)
		const bool removed = EcoFrameApi::HasNoBlast(unit) || (u != nullptr && u->removedNotKilled);
		Destroyed(unit, def, team, removed, lua_isnumber(L, first + 6) && lua_toint(L, first + 6) == -CSolidObject::DAMAGE_RECLAIMED);   // DESIGN: the call-in's arguments
		Flush();
	}
	return 0;
}

} // namespace KT1
