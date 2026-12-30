/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AirAttack: its defs from the unit defs, and its passes among the gadgets.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Rules/AirAttack/AirAttackRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Orders/AttackReach.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SpringMath.h"
#include "System/SupComSimSwitch.h"
#include "System/TimeProfiler.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {

namespace AA = Core::AirAttack;

namespace {
constexpr const char* CIRCLING = "Gunship circling";
constexpr const char* PASSES = "Air attack passes";
constexpr int FROM_LUA = 9;            // DESIGN: UnitCommand's argument

float GroundRange(const UnitDef& ud) {
	float range = Orders::GuidanceReach(ud);
	for (const UnitDefWeapon& w : ud.weapons)
		if (w.def != nullptr && !DefParams::Is(*w.def, "no_ground_target", "1")) range = std::max(range, w.def->range);
	return range;
}
} // namespace

void AirAttack::BuildDefs() {
	constexpr float FPS = static_cast<float>(GAME_SPEED);
	AA::Values& v = state.values;
	// PARITY: units.nx2 UEA0203_unit.bp:10-13 (URA0203, UAA0203, XSA0203, XAA0305 :9-12 the same)
	v.minShare = 0.5f;                     // the circle radius band, share of the weapon range (CirclingRadiusChangeMinRatio, MaxRatio)
	v.maxShare = 0.7f;
	v.airShare = 0.66f;                    // x against an aircraft (CirclingRadiusVsAirMult); a def's own: air_attack_circle_air_share
	v.heightShare = 0.25f;                 // the height, up to this share either way (CirclingElevationChangeRatio)
	v.minExtra = 1e-3f;                    // DESIGN (mov_air_pass MIN_EXTRA)
	v.period = Core::Rate::Every(1.0f / 15.0f);   // DESIGN (PERIOD): seconds between goals
	v.window = Core::Rate::Steps(AA::RESUME_WINDOW_S);
	v.idleEvery = Core::Rate::Every(0.1f); // DESIGN: the idle look
	// MOV-PAR M-5, M-6: with the move type's combat states on, winged attackers break off by them, not by this rule's passes
	const bool combatStates = SupComSimSwitch::Get("SupComAirCombat", true);
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0 || !DefParams::Is(ud, "supcom_air", "1")) continue;
		const bool winged = DefParams::Is(ud, "supcom_air_winged", "1");
		const bool transport = DefParams::Is(ud, "air_transport", "1");
		const auto share = DefParams::Num(ud, "air_attack_circle_share"), fixed = DefParams::Num(ud, "air_attack_circle_radius");
		// MOV-PAR M-7: the radius is drawn from the range (KT1AirAttack.cpp); the old share and fixed radius only mark a gunship
		// PARITY:faf-re unit/CUnitMotion.cpp:3448-3458: whatever has a target circles it, unless it hovers over it; a transport too, by
		// its own band (its data gives one, and no share)
		const bool ownBand = DefParams::Num(ud, "air_attack_circle_min_share") && DefParams::Num(ud, "air_attack_circle_max_share");
		const float range = !winged && (transport ? ownBand : (share || fixed)) ? GroundRange(ud) : 0.0f;
		const bool builder = ud.IsBuilderUnit() && !winged && !transport;
		// MOV-016 v10: a builder circles its build or repair focus, and hover-over-attack units never circle
		if (!DefParams::Is(ud, "supcom_air_hover_over_attack", "1") && (range > 0 || builder)) {
			// RECHECK 03-005: air_orbit_min/max (elmos, both set) give a fixed radius band in place of the drawn radius
			const auto orbitMin = DefParams::Num(ud, "air_orbit_min"), orbitMax = DefParams::Num(ud, "air_orbit_max");
			const bool band = orbitMin && orbitMax && *orbitMax > 0 && *orbitMin <= *orbitMax;
			// N38: air_attack_circle_min_share/max_share (both set): the unit's own band in place of the common one
			const auto low = DefParams::Num(ud, "air_attack_circle_min_share"), high = DefParams::Num(ud, "air_attack_circle_max_share");
			const bool own = low && high && *low >= 0 && *high > 0 && *low <= *high;
			// air_attack_circle_every_s (default 2, RUnitBlueprint.cpp:326): seconds between re-rolls, at least (at most twice this)
			const float every = std::max(1.0f / FPS, DefParams::Num(ud, "air_attack_circle_every_s").value_or(2.0f));
			// air_attack_circle_start_turn (default 41 elmos, near the original's 5 units): the build/repair circle base
			const float startTurn = DefParams::Num(ud, "air_attack_circle_start_turn").value_or(41.0f);
			state.circleDefs[ud.id] = {range, DefParams::Num(ud, "air_attack_circle_height").value_or(-1.0f), static_cast<int32_t>(math::floor(every * FPS + 0.5f)),
				static_cast<int32_t>(math::floor(std::max(0.0f, DefParams::Num(ud, "air_reacquire_delay_s").value_or(0.0f)) * FPS + 0.5f)),
				startTurn, DefParams::Num(ud, "air_attack_circle_dir_change").value_or(1.0f) != 0.0f,
				band ? *orbitMin : 0.0f, band ? *orbitMax : 0.0f, own ? *low : 0.0f, own ? *high : 0.0f};   // DESIGN: rounds to whole steps
		}
		const auto swing = DefParams::Num(ud, "supcom_air_pass_swing"), mult = DefParams::Num(ud, "air_break_off_random_mult");
		if (combatStates || DefParams::Num(ud, "supcom_air_pass_random_mult") || !winged || !swing || !(*swing > 0) || !mult || !(*mult >= 1)) continue;
		const auto trigger = DefParams::Num(ud, "air_break_off_trigger");
		state.passDefs[ud.id] = {*swing, *mult, trigger.value_or(0.5f * *swing), trigger.has_value()};   // DESIGN: TRIGGER_SHARE (2026-10-30)
	}
}

void AirAttack::LuaPasses(std::vector<LuaPass>& out) const {
	// the registry lists the passes before Start(): read the defs now, or the passes are never listed (MOV-016 R7, R9: gunships did not circle)
	if (state.circleDefs.empty() && state.passDefs.empty()) const_cast<AirAttack*>(this)->BuildDefs();
	if (!state.passDefs.empty()) out.push_back({PASSES, 0, {"GameFrame", "UnitCreated", "UnitDestroyed", "UnitCommand"}, {}, {}});   // DESIGN: the gadget layer
	if (!state.circleDefs.empty()) out.push_back({CIRCLING, 0, {"GameFrame", "UnitCreated", "UnitDestroyed"}, {}, {}});
}
void AirAttack::RunPass(const std::string& name, int frame) {
	ScopedTimer t(hashString("KT1::AirAttack"));
	if (name == CIRCLING) CircleFrame(frame);
	else PassFrame(frame);
}
bool AirAttack::PassHears(const std::string&, const OrderAsk& order) {
	if (!order.fromLua) PassOrdered(order.unit);
	return true;
}
bool AirAttack::PassGone(const std::string& name, const UnitGone& gone) {
	if (name == CIRCLING) CircleDestroyed(gone.unit);
	else state.passes.erase(gone.unit);
	return true;
}

int AirAttack::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first);
	const bool circles = name == CIRCLING;
	if (callin == "UnitCreated") {
		const int32_t def = lua_toint(L, first + 1);
		if (circles && state.circleDefs.count(def) != 0) CircleCreated(unit);
		if (!circles && state.passDefs.count(def) != 0) PassCreated(unit);
	} else if (callin == "UnitDestroyed") {
		if (circles) CircleDestroyed(unit);
		else state.passes.erase(unit);
	} else if (callin == "UnitCommand" && !lua_toboolean(L, first + FROM_LUA)) PassOrdered(unit);
	return 0;
}

} // namespace KT1
