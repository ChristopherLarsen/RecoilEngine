/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the system's config, game/data/kt1/economy.json (LUA-FREE ECON). No engine include.
//
// The settle's constants (game_eco.lua, gamedata/eco_values.lua). Defaults are the design layer's or the gadget's own;
// the development roster's values and a test's fixture overlay come from the data file and the bridge's SetValues.
// Per-unit production, upkeep and restart delay are the unit defs' customParams.
#ifndef KT1_ECONOMY_CONFIG_H
#define KT1_ECONOMY_CONFIG_H

#include <array>
#include <string>
#include <vector>

namespace KT1::Core::Economy {

struct EconomyConfig {
	float settle_s = 0.1f;                                // DESIGN: the economy settles 10 times a second
	float accounting_unit = 0.001f;                       // DESIGN eco.accounting_unit (the rotating remainder, REQ ECO-003 R9)
	float power_average_window_s = 1.0f;                  // DESIGN eco.power_average_window (ECO-003 R5)
	float field_restart_delay_s = 5.0f;                   // DESIGN eco.field_restart_delay (ECO-003 R5)
	float stall_restart_delay_s = 3.0f;                   // PLACEHOLDER (design/rules.lua eco.stall_restart_delay)
	float field_step_elmo = 1.0f;                         // DESIGN: elmos between field range writes
	float spend_average_s = 0.5f;                         // DESIGN: the HUD's averaged request and grant
	float hud_period_s = 0.2f;                            // DESIGN: the HUD's team rules params
	bool overflow_default = true;                         // DESIGN (REQ MCH-004 R4: the setup's overflow_default)

	template<class S> void Describe(S& s) {
		s.Field("settle_s", settle_s);
		s.Field("accounting_unit", accounting_unit);
		s.Field("power_average_window_s", power_average_window_s);
		s.Field("field_restart_delay_s", field_restart_delay_s);
		s.Field("stall_restart_delay_s", stall_restart_delay_s);
		s.Field("field_step_elmo", field_step_elmo);
		s.Field("spend_average_s", spend_average_s);
		s.Field("hud_period_s", hud_period_s);
		s.Field("overflow_default", overflow_default);
	}
};

} // namespace KT1::Core::Economy

#endif
