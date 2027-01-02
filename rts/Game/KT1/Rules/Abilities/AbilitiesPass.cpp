/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: its passes at the places of spc_abilities.lua and unit_cmd_upgrades.lua among the gadgets, the order buttons, and what
// its notes ask (after a call, and after the settlement).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/AI/AiApi.h"
#include "Game/KT1/Rules/Buffs/BuffApply.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

using PassDoors::Yes;

namespace {
constexpr const char* SPECIAL = "Special abilities";
constexpr const char* UPGRADES = "Command unit upgrades";
constexpr const char* SETTLED = "Special abilities settled";
constexpr const char* SLOT_NAMES[] = {"left", "right", "back"};

SCommandDescription Desc(int32_t id, int type, const char* name, const char* action, const char* tooltip) {
	SCommandDescription d;
	d.id = id;
	d.type = type;
	d.name = name;
	d.action = action;
	d.tooltip = tooltip;
	return d;
}
std::vector<std::string> Switch(bool on, const char* offText, const char* onText) { return {on ? "1" : "0", offText, onText}; }

void Strength(CUnit& u, size_t weapon, float damage, float range) {   // SetUnitWeaponDamages, SetUnitWeaponState range; damage below 0: as it is
	Rules::Buffs::Strength(u, weapon, damage, range);   // 06-081: the buff layer keeps it as the base its damage and range buffs stack on
}
void BuildRate(CUnit& u, float rate) {   // SetUnitBuildSpeed
	EcoFrameApi::BuildSpeed(u.id, rate);
	const float speed = INV_GAME_SPEED * std::max(0.0f, rate);
	if (auto* f = dynamic_cast<CFactory*>(&u)) f->buildSpeed = speed;
	else if (auto* b = dynamic_cast<CBuilder*>(&u)) b->buildSpeed = speed;
}
} // namespace

void Abilities::DoEffects(CUnit& u, const std::vector<float>& v) {   // rate, gunDamage, gunRange, shotRange, mass, energy, teleport, approach (11-130)
	enum { ID, RATE, DAMAGE, GUN, SHOT, MASS, ENERGY, TELE, APPROACH };
	float rate = v[RATE], mass = v[MASS], energy = v[ENERGY];
	if (!u.beingBuilt) AiApi::EnhancementRates(u.team, u.unitDef->id, rate, mass, energy);
	BuildRate(u, rate);   // DS-000266: a deputy's too; without a rate upgrade it is the unit's own
	// Deputies retain their own combat stats.
	if (!DefParams::Is(*u.unitDef, "command_unit", "1")) {
		Economy::SetExtra(Doors::Now(), u.id, {mass, energy});
		Doors::EditDescDisabled(u, TELEPORT, v[TELE] == 0.0f);
		return;
	}
	Strength(u, 0, v[DAMAGE], v[GUN]);
	Strength(u, 1, -1.0f, v[SHOT]);        // DESIGN: the damage stays
	const float guns = std::max(v[GUN], v[SHOT]);
	const float approach = v.size() > APPROACH && v[APPROACH] > 0.0f ? v[APPROACH] : guns;   // 11-130: the layer approach governs the stop
	u.maxRange = std::max(0.0f, approach);
	Economy::SetExtra(Doors::Now(), u.id, {mass, energy});
	Doors::EditDescDisabled(u, TELEPORT, v[TELE] == 0.0f);
}

void Abilities::Do(const Doors::Note& n) {
	using Core::Fx::TeleportKind;
	const std::vector<float>& v = n.values;
	const int32_t id = static_cast<int32_t>(v[0]);
	if (n.kind == "no_wreck") { Wrecks::NoWreck(Doors::Now(), id); return; }
	if (n.kind == "teleport_start") { Fx::Teleport(TeleportKind::Start, id, v[1], v[2], v[3], v[4], v[5]); return; }   // DESIGN: from, to, value
	if (n.kind == "teleport_jump") { Fx::Teleport(TeleportKind::Jump, id, v[1], v[2], v[3], v[4], v[5]); return; }     // DESIGN: from, to, value
	if (n.kind == "teleport_cancel") { Fx::Teleport(TeleportKind::Cancel, id, 0, 0, 0, 0, 0); return; }
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	if (n.kind == "toggle") Doors::EditDescParams(*u, REBUILD, Switch(v[1] != 0, "Rebuild off", "Rebuild on"));
	if (n.kind == "assist") Doors::EditDescParams(*u, ASSIST, Switch(v[1] != 0, "Auto-assist off", "Auto-assist on"));
	if (n.kind == "effects") DoEffects(*u, v);
	if (n.kind != "toggle_desc" || Doors::HasDesc(*u, REBUILD)) return;
	SCommandDescription d = Desc(REBUILD, CMDTYPE_ICON_MODE, "Drone rebuild", "drone_rebuild", "Rebuild lost drones (SPC-016)");
	d.params = Switch(true, "Rebuild off", "Rebuild on");
	Doors::InsertDesc(*u, std::move(d));
}

void Abilities::Flush() {
	while (!notes.empty()) {
		const std::vector<Doors::Note> list = std::move(notes);
		notes.clear();
		for (const Doors::Note& n : list) Do(n);
	}
}

void Abilities::LuaPasses(std::vector<LuaPass>& out) const {   // DESIGN: the layers are the gadgets'
	out.push_back({SPECIAL, 5, {"GameFrame", "UnitCreated", "UnitFinished", "UnitGiven", "UnitDestroyed", "AllowCommand", "CommandFallback"}, {}, {}});   // DESIGN: the gadget layer
	out.push_back({UPGRADES, 0, {"GameFrame", "UnitCreated", "UnitFinished", "UnitDestroyed", "AllowCommand", "AllowUnitCreation", "CommandFallback"}, {}, {}});
	out.push_back({SETTLED, 1000.5, {}, {}, {}});   // DESIGN: after the settlement's layer, 1000: what the settled requests completed
}
void Abilities::RunPass(const std::string& name, int frame) {
	ScopedTimer t(hashString("KT1::Abilities"));
	if (name == SPECIAL) Frame(frame);
	if (name == UPGRADES) { UpgradesFrame(frame, fixed); PadsFrame(fixed); AurasFrame(frame); Rules::Buffs::Frame(frame); }
	Flush();
}

bool Abilities::SacrificeOpen(const CUnit& u) const {
	return Core::Abilities::SacrificeOpen(state, u.id, DefParams::Text(*u.unitDef, "spc_sacrifice_enhancement"));
}

void Abilities::SpecialButtons(CUnit& u) const {
	const UnitDef& ud = *u.unitDef;
	if (DefParams::Has(ud, "spc_sacrifice_mass_share")) {
		SCommandDescription d = Desc(SACRIFICE, CMDTYPE_ICON_UNIT, "Sacrifice", "sacrifice", "Sacrifice into a construction site (SPC-007)");
		d.mouseicon = "Repair";
		Doors::InsertDesc(u, std::move(d));
	}
	if (state.Of(ud.id).DroneSwitch()) {
		SCommandDescription d = Desc(ASSIST, CMDTYPE_ICON_MODE, "Drone auto-assist", "drone_assist", "Drones assist construction nearby on their own");
		d.params = Switch(true, "Auto-assist off", "Auto-assist on");
		Doors::InsertDesc(u, std::move(d));
	}
	if (const std::string* toggles = DefParams::Find(ud, "spc_toggles")) Doors::Param(u, "spc_toggles", *toggles);
}

void Abilities::Sacrifice(int32_t unit, float site, bool walk, bool& remove) {
	float before = 0, after = 0;
	CUnit* u = Doors::Living(unit);
	if (!Fallback(unit, site, walk, remove, before, after)) return;
	// Finishing the site runs callbacks that may already have removed the donor.
	if (u == nullptr || Doors::Living(unit) != u) return;
	Wrecks::NoWreck(Doors::Now(), unit);   // R1
	EcoFrameApi::NoBlast(unit, true);
	Fx::Sacrifice(unit, static_cast<int32_t>(site), u->pos, before, after);   // look only
	Doors::Kill(*u, false, true);
}

int Abilities::SpecialCallIn(const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first), def = lua_toint(L, first + 1), cmd = lua_toint(L, first + 3);   // DESIGN: the call-in's arguments
	if (callin == "AllowCommand") {
		if (cmd != SACRIFICE && cmd != REBUILD && cmd != ASSIST) return Yes(L, true);
		const int32_t r = Allow(unit, def, cmd, PassDoors::Numbers(L, first + 4));   // DESIGN: the call-in's arguments
		Flush();
		CUnit* u = r == 2 ? Doors::Unit(unit) : nullptr;   // DESIGN: refused, with the reason
		if (u != nullptr) Doors::Refuse(*u, cmd == SACRIFICE ? "sacrifice" : cmd == REBUILD ? "drone_rebuild" : "drone_assist");
		return Yes(L, r == 0);
	}
	if (callin == "CommandFallback") {
		if (cmd != SACRIFICE) return Yes(L, false);
		const std::vector<float> params = PassDoors::Numbers(L, first + 4);          // DESIGN: the call-in's arguments
		bool remove = true;
		state.sacrificing.try_emplace(unit);                                         // from here on looked at every step
		Sacrifice(unit, params.empty() ? -1.0f : params[0], true, remove);           // DESIGN: -1 no target
		if (remove) state.sacrificing.erase(unit);
		return Yes(L, true) + Yes(L, remove);
	}
	if (callin == "UnitCreated") {
		if (CUnit* u = Doors::Unit(unit)) {
			SpecialButtons(*u);
			Doors::EditDescDisabled(*u, SACRIFICE, !SacrificeOpen(*u));
		}
		Created(unit, def);
	}
	if (callin == "UnitFinished") Finished(unit, def);
	if (callin == "UnitGiven") Given(unit, lua_toint(L, first + 2));
	if (callin == "UnitDestroyed") Destroyed(unit);
	Flush();
	return 0;
}

void Abilities::UpgradeButtons(CUnit& u, int32_t set) {
	for (size_t i = 0; i < state.names.size(); ++i) {
		const int32_t place = static_cast<int32_t>(i) + 1;
		const auto tip = tips[static_cast<size_t>(set)].find(place);
		if (tip == tips[static_cast<size_t>(set)].end() || Banned(state.names[i])) continue;   // a banned one is not offered
		std::string action = "cmd_upgrade_" + state.names[i];
		for (char& c : action) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		Doors::InsertDesc(u, Desc(INSTALL + place, CMDTYPE_ICON, state.names[i].c_str(), action.c_str(), tip->second.c_str()));
	}
	for (int32_t k = 0; k < Core::Abilities::SLOTS; ++k) {
		const std::string slot = SLOT_NAMES[k];
		Doors::InsertDesc(u, Desc(REMOVE + k + 1, CMDTYPE_ICON, ("Remove " + slot).c_str(), ("cmd_upgrade_remove_" + slot).c_str(), ("Remove the upgrade in the " + slot + " slot").c_str()));
	}
	const auto tele = state.values.roles[Core::Abilities::TELE];
	if (!DefParams::Is(*u.unitDef, "command_unit", "1") && (tele == 0 || !tips[static_cast<size_t>(set)].count(tele))) return;
	SCommandDescription d = Desc(TELEPORT, CMDTYPE_ICON_MAP, "Teleport", "cmd_teleport", "Teleport (needs the TELE upgrade)");
	d.disabled = true;
	Doors::InsertDesc(u, std::move(d));
}

const char* Abilities::UpgradeReason(int32_t cmd) const {   // nullptr: none of its orders
	if (cmd == TELEPORT) return "cmd_teleport";
	if (cmd > INSTALL && cmd <= INSTALL + static_cast<int32_t>(state.names.size())) return "cmd_upgrade";
	return cmd > REMOVE && cmd <= REMOVE + Core::Abilities::SLOTS ? "cmd_upgrade_remove" : nullptr;
}

int Abilities::UpgradeCallIn(const std::string& callin, lua_State* L, int first) {
	if (callin == "AllowUnitCreation") {
		// Recheck at the actual start. A queued prerequisite may have been
		// removed, or CMD_INSERT may have put a build ahead of its install.
		if (!lua_isnumber(L, first + 1) || BuildCommandAllowed(lua_toint(L, first + 1), lua_toint(L, first), false))
			return Yes(L, true);
		Yes(L, false);
		Yes(L, true);   // drop the invalid order
		return 2;
	}
	const int32_t unit = lua_toint(L, first), def = lua_toint(L, first + 1), cmd = lua_toint(L, first + 3);   // DESIGN: the call-in's arguments
	if (callin == "AllowCommand") {
		if (cmd < 0) return Yes(L, BuildCommandAllowed(unit, -cmd, PassDoors::Shift(L, first + 5)));   // 10-096: a build target's tab
		const char* reason = UpgradeReason(cmd);
		if (reason == nullptr) return Yes(L, true);
		const int32_t r = cmd == TELEPORT && state.pads.contains(unit) ? 0 : AllowUpgrade(unit, cmd, PassDoors::Shift(L, first + 5));   // DESIGN: options table
		CUnit* u = r == 2 ? Doors::Unit(unit) : nullptr;   // DESIGN: refused, with the reason
		if (u != nullptr) Doors::Refuse(*u, reason);
		return Yes(L, r == 0);
	}
	if (callin == "CommandFallback") return Yes(L, UpgradeReason(cmd) != nullptr && (state.units.count(unit) != 0 || (cmd == TELEPORT && state.pads.contains(unit)))) + Yes(L, false);
	if (callin == "UnitDestroyed") UpgradeDestroyed(unit);
	if (callin == "UnitFinished") {   // CMD-007 v3: its preset waits for the next upgrades frame
		const auto it = state.units.find(unit);
		if (it == state.units.end() || def < 0 || static_cast<size_t>(def) >= state.defs.size()) return 0;
		const auto& source = state.defs[static_cast<size_t>(def)];
		if (source.preset.empty()) return 0;
		CUnit* u = Doors::Living(unit);
		if (u && it->second.QueuePreset(source, Doors::ParamOf(*u, "cmd_preset_issued", 0) != 0))
			Doors::Param(*u, "cmd_preset_issued", 1);
		return 0;
	}
	if (const CUnit* u = callin == "UnitCreated" ? Doors::Unit(unit) : nullptr) PadCreated(unit, *u->unitDef);
	if (callin != "UnitCreated" || state.defs.size() <= static_cast<size_t>(def) || state.defs[static_cast<size_t>(def)].upgrades == 0) return 0;
	const int32_t set = state.defs[static_cast<size_t>(def)].upgrades - 1;
	UpgradeCreated(unit, def, lua_toint(L, first + 2));
	Flush();
	if (CUnit* u = Doors::Unit(unit); u != nullptr && static_cast<size_t>(set) < tips.size()) UpgradeButtons(*u, set);
	return 0;
}

OrderAnswer Abilities::PassAllow(const std::string& name, const OrderAsk& ask) {
	const int32_t cmd = ask.Id();
	const bool ours = name == SPECIAL ? cmd == SACRIFICE || cmd == REBUILD || cmd == ASSIST : cmd < 0 || UpgradeReason(cmd) != nullptr;
	return ours ? OrderAnswer::Ask : OrderAnswer::Nothing;
}

bool Abilities::PassGone(const std::string& name, const UnitGone& gone) {
	if (name == UPGRADES) UpgradeDestroyed(gone.unit);
	else Destroyed(gone.unit);
	Flush();
	return true;
}

int Abilities::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	return name == UPGRADES ? UpgradeCallIn(callin, L, first) : SpecialCallIn(callin, L, first);
}

} // namespace KT1
