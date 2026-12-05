/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AirAttack: its defs from the unit defs, and its passes among the gadgets.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Rules/AirAttack/AirAttackRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {

namespace AA = Core::AirAttack;

namespace {
constexpr const char* CIRCLING = "Gunship circling";
constexpr const char* PASSES = "Air attack passes";
constexpr int FROM_LUA = 9;            // DESIGN: UnitCommand's argument

float GroundRange(const UnitDef& ud) {
	float range = 0;
	for (const UnitDefWeapon& w : ud.weapons)
		if (w.def != nullptr && !DefParams::Is(*w.def, "no_ground_target", "1")) range = std::max(range, w.def->range);
	return range;
}
} // namespace

void AirAttack::BuildDefs() {
	constexpr float FPS = static_cast<float>(GAME_SPEED);
	AA::Values& v = state.values;
	v.lead = 60.0f * math::DEG_TO_RAD;     // DESIGN (mov_gunship_circle LEAD): how far round the goal leads
	v.driftSteps = 9.0f * FPS;             // DESIGN (DRIFT_PERIOD): seconds of one swing in and out
	v.near = 0.3f;                         // DESIGN: the least share of the radius
	v.minExtra = 1e-3f;                    // DESIGN (mov_air_pass MIN_EXTRA)
	v.period = Core::Rate::Every(1.0f / 15.0f);   // DESIGN (PERIOD): seconds between goals
	v.window = 30;                         // DESIGN (RESUME_WINDOW)   KT1 lint: allow frame-literal the gadget's count of steps
	v.idleEvery = Core::Rate::Every(0.1f); // DESIGN: the idle look
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0 || !DefParams::Is(ud, "supcom_air", "1")) continue;
		const bool winged = DefParams::Is(ud, "supcom_air_winged", "1");
		const auto share = DefParams::Num(ud, "air_attack_circle_share"), fixed = DefParams::Num(ud, "air_attack_circle_radius");
		LOG("[AATRACE] def %s winged=%d share=%d fixed=%d transport=%d groundRange=%.1f", ud.name.c_str(), int(winged), int(share.has_value()), int(fixed.has_value()), int(DefParams::Is(ud, "air_transport", "1")), GroundRange(ud));   // TRACE (drop)
		const float range = (share || fixed) && !winged && !DefParams::Is(ud, "air_transport", "1") ? GroundRange(ud) : 0.0f;
		if (range > 0) {                   // a fixed radius wins over the share while it is inside the weapon's reach
			const float r = fixed && *fixed > 0 && *fixed < range ? *fixed : share ? *share * range : std::min(*fixed, range);
			state.circleDefs[ud.id] = {r, DefParams::Num(ud, "air_attack_circle_height").value_or(-1.0f), DefParams::Num(ud, "air_attack_circle_drift").value_or(-1.0f),
				static_cast<int32_t>(math::floor(std::max(0.0f, DefParams::Num(ud, "air_reacquire_delay_s").value_or(0.0f)) * FPS + 0.5f))};   // DESIGN: rounds to whole steps
		}
		const auto swing = DefParams::Num(ud, "supcom_air_pass_swing"), mult = DefParams::Num(ud, "air_break_off_random_mult");
		if (DefParams::Num(ud, "supcom_air_pass_random_mult") || !winged || !swing || !(*swing > 0) || !mult || !(*mult >= 1)) continue;
		const auto trigger = DefParams::Num(ud, "air_break_off_trigger");
		state.passDefs[ud.id] = {*swing, *mult, trigger.value_or(0.5f * *swing), trigger.has_value()};   // DESIGN: TRIGGER_SHARE (2026-10-30)
	}
}

void AirAttack::LuaPasses(std::vector<LuaPass>& out) const {
	// the registry lists the passes before Start(): read the defs now, or the passes are never listed (MOV-016 R7, R9: gunships did not circle)
	if (state.circleDefs.empty() && state.passDefs.empty()) const_cast<AirAttack*>(this)->BuildDefs();
	LOG("[AATRACE] LuaPasses circleDefs=%d passDefs=%d", int(state.circleDefs.size()), int(state.passDefs.size()));   // TRACE (drop)
	if (!state.passDefs.empty()) out.push_back({PASSES, 0, {"GameFrame", "UnitCreated", "UnitDestroyed", "UnitCommand"}, {}, {}});   // DESIGN: the gadget layer
	if (!state.circleDefs.empty()) out.push_back({CIRCLING, 0, {"GameFrame", "UnitCreated", "UnitDestroyed"}, {}, {}});
}
void AirAttack::RunPass(const std::string& name, int frame) {
	{ static int n = 0; if (n++ < 3) LOG("[AATRACE] RunPass %s f=%d", name.c_str(), frame); }   // TRACE (drop)
	ScopedTimer t(hashString("KT1::AirAttack"));
	if (name == CIRCLING) CircleFrame(frame);
	else PassFrame(frame);
}
int AirAttack::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	const int32_t unit = lua_toint(L, first);
	const bool circles = name == CIRCLING;
	{ static int n = 0; if (n++ < 12) LOG("[AATRACE] PassCallIn %s %s unit %d", name.c_str(), callin.c_str(), int(unit)); }   // TRACE (drop)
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
