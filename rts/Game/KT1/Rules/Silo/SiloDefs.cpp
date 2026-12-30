/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Silo: its config, its defs from the unit defs, and its pass at spc_silo.lua's place among the gadgets.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Relations/RelationsRule.h"
#include "Game/KT1/Rules/Silo/SiloRule.h"
#include "Lua/LuaParser.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace SI = Core::Silo;
using PassDoors::Yes;

namespace {
constexpr int32_t CMD_TACTICAL = 39510, CMD_STRATEGIC = 39511, CMD_BUILD = 39512;   // DESIGN: the custom orders of spc_silo.lua
enum Answer : int32_t { YES, NO, REFUSE_LAUNCH, REFUSE_RANGE, REFUSE_BUILD, STOPPED, SWITCHED };

std::string Lower(std::string s) {
	for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}
std::map<std::string, float> Floats(const LuaTable& t) {
	std::map<std::string, float> out;
	std::vector<std::string> keys;
	if (t.IsValid()) t.GetKeys(keys);
	for (const std::string& k : keys) out[k] = t.GetFloat(k, 0);
	return out;
}
std::optional<float> Of(const std::map<std::string, float>& m, const std::string& key) {
	const auto it = m.find(key);
	return it != m.end() ? std::optional<float>(it->second) : std::nullopt;
}
std::optional<float> First(std::optional<float> a, std::optional<float> b) { return a ? a : b; }
int32_t KindOf(const std::string& s) {
	if (s == "tactical missile") return static_cast<int32_t>(SI::Kind::Tactical);
	if (s == "strategic missile") return static_cast<int32_t>(SI::Kind::Strategic);
	if (s == "missile interceptor") return static_cast<int32_t>(SI::Kind::Interceptor);
	return 3;   // DESIGN: none of them
}
SI::Zone ZoneOf(const UnitDef& ud, const std::string& prefix) {
	using DefParams::Num;
	return {Num(ud, (prefix + "radius").c_str()), Num(ud, (prefix + "damage").c_str()),
		std::max(1, static_cast<int32_t>(std::floor(Num(ud, (prefix + "steps").c_str()).value_or(1.0f)))), Num(ud, (prefix + "spread").c_str()).value_or(0.0f)};
}
const WeaponDef* FirstWeapon(const UnitDef& ud) {
	for (const UnitDefWeapon& w : ud.weapons) if (w.def != nullptr) return w.def;
	return nullptr;
}
// a missile's own flight (MissilePath.h), from the def's params with this prefix; without push and top speed: the shared speed
template<class Source> void ReadFlight(const Source& from, const std::string& prefix, SI::Def& d) {
	const auto own = [&](const char* key) { return DefParams::Num(from, (prefix + key).c_str()); };
	SI::FlightDef& w = d.flight;
	w.accel = own("accel");
	w.top = own("top");
	w.start = own("start").value_or(w.start);
	w.angle = own("angle").value_or(w.angle);
	w.launchTicks = own("launch_ticks").value_or(w.launchTicks);
	w.launchTurn = own("launch_turn").value_or(w.launchTurn);
	w.heightFactor = own("height_factor").value_or(w.heightFactor);
	w.minHeight = own("min_height").value_or(w.minHeight);
	w.boostAngle = own("boost_angle").value_or(w.boostAngle);
	w.launchTicksRange = own("launch_ticks_range").value_or(0);
	w.launchTurnRange = own("launch_turn_range").value_or(0);
	w.heightFactorRange = own("height_factor_range").value_or(0);
	w.minHeightRange = own("min_height_range").value_or(0);
	w.boostAngleRange = own("boost_angle_range").value_or(0);
	w.endSpeed = own("end_speed");
	w.endDistance = own("end_distance");
	w.splitSpeed = own("split_speed");
	w.splitAccel = own("split_accel");
	if (w.Set() && !d.zigMu) d.zigMu = own("weave");
}
SCommandDescription BuildDesc(bool on) {
	SCommandDescription c;
	c.id = CMD_BUILD;
	c.type = CMDTYPE_ICON_MODE;
	c.name = "Build missiles";
	c.action = "silobuild";
	c.tooltip = "Build missiles (SPC-001 R1)";
	c.params = {on ? "1" : "0", "Off", "On"};
	return c;
}
} // namespace

void Silo::ShowSwitch(int32_t id) const {
	const auto it = state.silos.find(id);
	if (it == state.silos.end()) return;
	if (CUnit* u = Doors::Unit(id))
		Doors::EditDescParams(*u, CMD_BUILD, {it->second.automatic ? "1" : "0", "Off", "On"});
}

void Silo::LoadConfig(const LuaTable& t) {
	MU = t.GetFloat("elmos_per_mu", 8.0f);   // DESIGN: 1 map unit = 8 elmos
	FPS = static_cast<float>(Core::Rate::StepsPerSecond());
	const auto n = [&t](const char* key) { return t.GetFloat(key, 0); };
	state.values = {n("tactical_delay"), n("strategic_delay"), n("tactical_speed"), n("strategic_speed"), n("time_factor"), n("spread"), n("margin"),
		n("interceptable_after"), n("hit_radius"), n("accel"), n("speed_max"), n("turn_rate"), n("queued_delay"), n("strategic_lift")};
	firePeriods = Floats(t.SubTable("fire_period"));
	buildTimes = Floats(t.SubTable("build_time"));
	tmdShotSpeed = n("tmd_shot_speed");
}
void Silo::ConfigValues(Data::Values& v) const { v.Add("elmos_per_mu", MU); }

void Silo::SiloDef(const UnitDef& ud, SI::Def& d) const {
	using DefParams::Num;
	const auto n = [&ud](const char* key, float none) { return Num(ud, key).value_or(none); };
	const std::string code = Lower(DefParams::Text(ud, "eco_code"));
	const WeaponDef* weapon = FirstWeapon(ud);
	d.silo = true;
	d.mobile = ud.canmove && ud.speed > 0;
	d.kind = KindOf(DefParams::Text(ud, "spc_silo_kind"));
	d.max = n("spc_silo_storage_max", 1);
	d.start = n("spc_silo_storage_start", 0);
	d.manual = DefParams::Is(ud, "spc_silo_manual", "true");
	d.autoStart = !DefParams::Is(ud, "spc_silo_auto_start", "false");
	d.friendly = !DefParams::Is(ud, "spc_silo_friendly_fire", "false");   // REQ SPC-013 R5: the default for missile weapons is true
	d.rmin = n("spc_silo_range_min", 0);
	d.rmax = n("spc_silo_range_max", 0);
	d.damage = n("spc_silo_damage", 0);
	d.radius = n("spc_silo_damage_radius", 0);
	const WeaponDef* flies = weapon;     // the missile's own weapon, else the first
	std::vector<SI::WeaponKind> kinds;   // DS-000217
	for (const UnitDefWeapon& w : ud.weapons)
		kinds.push_back(w.def == nullptr ? SI::WeaponKind{} : SI::WeaponKind{DefParams::Is(*w.def, "damage_type", "fallout"), DefParams::Is(*w.def, "aims_at", "ground_point")});
	if (const int32_t i = SI::MissileWeapon(kinds, d.kind); i >= 0) {
		flies = ud.weapons[static_cast<size_t>(i)].def;
		d.weaponDef = flies->id;
	}
	if (flies != nullptr) {
		d.prjHealth = Num(*flies, "prj_health").value_or(0);   // 07-026: the launched missile's health; absent = none
		d.prjCap = static_cast<int32_t>(Num(*flies, "prj_shooter_cap").value_or(0));
		d.aimSpread = Num(*flies, "ground_point_spread");
	}
	d.splitDamage = Num(ud, "spc_split_damage");   // 07-078: no params on the def, no split
	d.splitRadius = Num(ud, "spc_split_radius");
	d.zigMu = Num(ud, "zigzag");   // 07-018: like splitDamage, the unit's own, else its first weapon's
	if (!d.zigMu && weapon != nullptr) d.zigMu = Num(*weapon, "zigzag");
	ReadFlight(ud, "spc_silo_flight_", d);
	d.work = n("spc_silo_missile_work", 1);
	d.mass = n("spc_silo_missile_cost_mass", 0);
	d.energy = n("spc_silo_missile_cost_energy", 0);
	d.rate = n("eco_build_rate", 0);
	d.inner = ZoneOf(ud, "spc_silo_ring_inner_");   // REQ CMB-010 v6 R10: no spread: one area hit
	d.outer = ZoneOf(ud, "spc_silo_ring_outer_");
	d.buildTime = First(Num(ud, "spc_silo_build_time"), Of(buildTimes, code));
	// SPC-015 v8 R4 (case L): its own charge, else the first weapon's on a tier 4 launcher (other launchers keep their measured delays)
	d.charge = Num(ud, "spc_silo_charge_time");
	if (!d.charge && Num(ud, "eco_tier") == 4.0f && weapon != nullptr) d.charge = Num(*weapon, "charge_time");   // DESIGN: tier 4
	const std::optional<float> reload = weapon != nullptr ? std::optional<float>(weapon->reload) : std::nullopt;   // REQ SPC-013 v5: 1 / rate_of_fire
	d.firePeriod = First(First(Num(ud, "spc_defence_fire_period"), Of(firePeriods, code)), First(reload, Of(firePeriods, "default"))).value_or(5.0f);   // PLACEHOLDER: where none is given
	d.icpt = {Num(ud, "spc_interceptor_accel"), Num(ud, "spc_interceptor_speed_max"), Num(ud, "spc_interceptor_turn_rate"),   // SPC-003 v3 R5 (G0-PFA)
		!DefParams::Is(ud, "spc_interceptor_leads_target", "false")};
}

namespace {
// CMD-008 v6: the silo an upgrade weapon brings (customParams silo_*, map units). No stock at install, none built until
// asked (the original queues silo work only on the player's build order).
SI::Def WeaponSilo(const UnitDef& ud, const WeaponDef& w) {
	using DefParams::Num;
	const auto n = [&w](const char* key, float none) { return Num(w, key).value_or(none); };
	const auto zone = [&w](const std::string& prefix) {
		return SI::Zone{Num(w, (prefix + "radius").c_str()), Num(w, (prefix + "damage").c_str()),
			std::max(1, static_cast<int32_t>(std::floor(Num(w, (prefix + "steps").c_str()).value_or(1.0f)))), Num(w, (prefix + "spread").c_str()).value_or(0.0f)};
	};
	SI::Def d;
	d.silo = true;
	d.mobile = ud.canmove && ud.speed > 0;
	d.kind = KindOf(DefParams::Text(w, "silo_kind"));
	d.max = n("silo_storage_max", 1);
	d.manual = true;
	d.autoStart = false;
	d.friendly = !DefParams::Is(w, "silo_friendly_fire", "false");
	d.rmin = n("silo_range_min", 0);
	d.rmax = n("silo_range_max", 0);
	d.damage = n("silo_damage", 0);
	d.radius = n("silo_damage_radius", 0);
	d.prjHealth = Num(w, "prj_health").value_or(0);
	d.weaponDef = w.id;
	d.zigMu = Num(w, "zigzag");
	d.aimSpread = Num(w, "ground_point_spread");
	ReadFlight(w, "silo_flight_", d);
	d.work = n("silo_missile_work", 1);
	d.mass = n("silo_missile_cost_mass", 0);
	d.energy = n("silo_missile_cost_energy", 0);
	d.rate = Num(ud, "eco_build_rate").value_or(ud.buildSpeed);   // a commander def carries no eco_build_rate
	d.inner = zone("silo_ring_inner_");
	d.outer = zone("silo_ring_outer_");
	d.firePeriod = w.reload;
	return d;
}
} // namespace

void Silo::BuildDefs() {
	using DefParams::Num;
	using DefParams::Text;
	state.defs.assign(static_cast<size_t>(unitDefHandler->NumUnitDefs()) + 1, {});
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0 || static_cast<size_t>(ud.id) >= state.defs.size()) continue;
		SI::Def& d = state.defs[static_cast<size_t>(ud.id)];
		if (DefParams::Has(ud, "spc_silo_kind")) SiloDef(ud, d);
		if (DefParams::Has(ud, "spc_redirect_range")) {   // REQ SPC-011: unit pack fields redirect_*
			std::string kinds = Text(ud, "spc_redirect_kinds");
			if (!DefParams::Has(ud, "spc_redirect_kinds")) kinds = "tactical";
			const bool both = kinds == "both" || kinds == "tactical,strategic";
			d.redirectRange = Num(ud, "spc_redirect_range");
			d.redirectPeriod = DefParams::Has(ud, "spc_redirect_period") ? Num(ud, "spc_redirect_period").value_or(0.0f) : 10.0f;   // PLACEHOLDER: the gadget's
			d.redirectOffset = Num(ud, "spc_redirect_offset").value_or(0.0f);
			d.redirectTactical = both || kinds == "tactical";
			d.redirectStrategic = both || kinds == "strategic";
		}
		const std::optional<float> own = Of(firePeriods, Lower(Text(ud, "eco_code")));
		for (const UnitDefWeapon& w : ud.weapons) {   // tactical missile defence weapons (CMB-015): the pack's target class
			if (w.def == nullptr || Text(*w.def, "targets").find("incoming rocket") == std::string::npos) continue;
			std::optional<float> speed;
			if (!DefParams::Has(*w.def, "beam_interval")) speed = Num(*w.def, "speed");   // map units per second (weapon_def.lua)
			if (!speed || !(*speed > 0)) speed = tmdShotSpeed;
			const float period = First(First(own, Num(*w.def, "fire_period")), w.def->reload).value();
			d.abmRange = w.def->range;
			d.abmPeriod = std::max(1, static_cast<int32_t>(std::floor(period * FPS + 0.5f)));   // DESIGN: to the nearest step
			d.abmSpeed = *speed * MU / FPS;   // elmos per step
			d.abmDamage = w.def->damages.Get(0);   // 07-026: each of its hits takes this off a missile's health
		}
	}
	firstUpgradeDef = static_cast<int32_t>(state.defs.size());
	upgradeSilos.clear();
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0 || ud.id >= firstUpgradeDef || state.defs[static_cast<size_t>(ud.id)].silo) continue;
		for (const UnitDefWeapon& w : ud.weapons) {
			if (w.def == nullptr || !DefParams::Has(*w.def, "silo_kind") || !DefParams::Has(*w.def, "enhancement")) continue;
			upgradeSilos[{ud.id, w.def->id}] = static_cast<int32_t>(state.defs.size());
			state.defs.push_back(WeaponSilo(ud, *w.def));
		}
	}
	DefsRead();
}

void Silo::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Missile silos", 5, {"GameFrame", "UnitCreated", "UnitDestroyed", "AllowCommand", "CommandFallback"}, {}, {}});   // DESIGN: the gadget layer
}
OrderAnswer Silo::PassAllow(const std::string&, const OrderAsk& ask) {
	const int32_t cmd = ask.Id();
	return cmd == CMD_TACTICAL || cmd == CMD_STRATEGIC || cmd == CMD_BUILD || cmd == CMD_STOP ? OrderAnswer::Ask : OrderAnswer::Nothing;
}
void Silo::RunPass(const std::string&, int frame) {
	ScopedTimer t(hashString("KT1::Silo"));
	Frame(frame);
}

void Silo::DropButtons(CUnit& u) {
	for (size_t i = u.commandAI->GetPossibleCommands().size(); i-- > 0;) {
		const int id = u.commandAI->GetPossibleCommands()[i]->id;
		if (id == CMD_TACTICAL || id == CMD_STRATEGIC || id == CMD_BUILD) u.commandAI->RemoveCommandDescription(static_cast<unsigned>(i));   // KT1 lint: allow direct-write the rule has no check mode
	}
}

void Silo::Buttons(CUnit& u, const SI::Def& d) {
	if (const auto kind = SI::ManualKind(d)) {
		const bool tactical = *kind == SI::Kind::Tactical;
		SCommandDescription c;
		c.id = tactical ? CMD_TACTICAL : CMD_STRATEGIC;
		// 17-231: capture the clicked ground position before a queued order
		// can follow a moving entity. Tactical retains SPC-013 R4.
		c.type = tactical ? CMDTYPE_ICON_UNIT_OR_MAP : CMDTYPE_ICON_MAP;
		c.name = tactical ? "Launch tactical missile" : "Launch strategic missile";
		c.action = tactical ? "missilelaunch" : "strategiclaunch";
		c.mouseicon = "Attack";
		c.tooltip = c.name + " (SPC-001)";
		Doors::InsertDesc(u, c);
	}
	Doors::InsertDesc(u, BuildDesc(true));
}

void Silo::Ping(const Launched& o) {
	Relations* r = o.ping ? Relations::Find() : nullptr;
	if (r != nullptr) r->LaunchPing(o.team, o.x, o.z, gs->GetLuaSimFrame());
}
void Silo::Refused(int32_t unit, int32_t answer) {
	CUnit* u = Doors::Unit(unit);
	if (u == nullptr) return;
	if (answer == REFUSE_LAUNCH) Doors::Refuse(*u, "launch");
	if (answer == REFUSE_RANGE) Doors::Refuse(*u, "launch_range");
	if (answer == REFUSE_BUILD) Doors::Refuse(*u, "silobuild");
}

bool Silo::PassGone(const std::string& name, const UnitGone& gone) {
	Destroyed(gone.unit);
	return true;
}

int Silo::PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first), def = lua_toint(L, first + 1), cmd = lua_toint(L, first + 3);   // DESIGN: the call-in's arguments
	if (callin == "UnitCreated") {
		CUnit* u = Created(unit, def) ? Doors::Unit(unit) : nullptr;
		if (u == nullptr) return 0;
		Buttons(*u, state.Of(def));
		Publish(unit);
	} else if (callin == "UnitDestroyed") {
		Destroyed(unit);
	} else if (callin == "AllowCommand") {
		if (cmd != CMD_TACTICAL && cmd != CMD_STRATEGIC && cmd != CMD_BUILD && cmd != CMD_STOP) return Yes(L, true);
		Launched o;
		const int32_t a = Allow(unit, def, cmd, PassDoors::Numbers(L, first + 4), PassDoors::Shift(L, first + 5), o);   // DESIGN: the call-in's arguments
		Ping(o);
		Refused(unit, a);
		if (a == STOPPED || a == SWITCHED) {
			ShowSwitch(unit);
			Publish(unit);   // the queued count
		}
		return Yes(L, a == YES || a == STOPPED);
	} else if (callin == "CommandFallback") {
		if (cmd != CMD_TACTICAL && cmd != CMD_STRATEGIC) return Yes(L, false);
		Launched o;
		bool remove = false;
		int32_t refuse = 0;
		const auto it = state.silos.find(unit);
		const bool wasPaused = it != state.silos.end() && !it->second.automatic;
		Fallback(unit, cmd, PassDoors::Numbers(L, first + 4), lua_toint(L, first + 6), remove, refuse, o);   // DESIGN: the call-in's arguments
		// A queued order without stock can restart previously paused work.
		if (wasPaused && it->second.automatic) ShowSwitch(unit);
		Ping(o);
		Refused(unit, refuse);
		return Yes(L, true) + Yes(L, remove);
	}
	return 0;
}

} // namespace KT1
