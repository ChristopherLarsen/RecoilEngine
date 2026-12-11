/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the system's config, game/data/kt1/wrecks.json (LUA-FREE ECON). No engine include.
//
// Wreck creation and value (eco_wrecks.lua). Defaults are the design layer's (design/rules.lua) or the gadget's own.
// A unit's own factors and death delay are its customParams; combat's death delays come from DamageApi.
#ifndef KT1_WRECKS_CONFIG_H
#define KT1_WRECKS_CONFIG_H

#include <array>
#include <string>
#include <vector>

namespace KT1::Core::Wrecks {

struct WrecksConfig {
	float mass_factor = 0.8f;                             // PLACEHOLDER (design/rules.lua; REQ ECO-009 R2)
	float energy_factor = 0.2f;                           // PLACEHOLDER (design/rules.lua; REQ ECO-009 R3)
	float health_factor = 0.5f;                           // PLACEHOLDER (design/rules.lua; REQ ECO-009 R4)
	std::array<float, 4> tier_factor = {1.0f, 0.85f, 0.7f, 0.55f}; // PLACEHOLDER (design/rules.lua), tiers 1 to 4
	float water_factor = 0.5f;                            // PLACEHOLDER (design/rules.lua)
	float overkill_limit = 2.0f;                          // PLACEHOLDER (design/rules.lua)
	float min_fraction_built = 0.4f;                      // PLACEHOLDER (design/rules.lua)
	float delay_s = 0.5f;                                 // PLACEHOLDER (design/rules.lua eco.wreck_delay; REQ ECO-009 R6)
	float explosion_damage_scale = 1.0f;                  // DESIGN: neutral, the data file gives it (wreck_values.lua)
	bool rate_fix = true;                                 // false: the old walk (mod option lua_rate_fix 0: same-seed dumps)
	float pose_hold_s = 2.0f;                             // DESIGN: a posed wreck is turned back every step this long
	float pose_period_s = 1.0f;                           // DESIGN: then this often
	int max_wrecks = 900;                                 // DESIGN (port 02-041): wrecks lying at once; 0: no cap

	template<class S> void Describe(S& s) {
		s.Field("mass_factor", mass_factor);
		s.Field("energy_factor", energy_factor);
		s.Field("health_factor", health_factor);
		s.Field("tier_factor", tier_factor);
		s.Field("water_factor", water_factor);
		s.Field("overkill_limit", overkill_limit);
		s.Field("min_fraction_built", min_fraction_built);
		s.Field("delay_s", delay_s);
		s.Field("explosion_damage_scale", explosion_damage_scale);
		s.Field("rate_fix", rate_fix);
		s.Field("pose_hold_s", pose_hold_s);
		s.Field("pose_period_s", pose_period_s);
		s.Field("max_wrecks", max_wrecks);
	}
};

} // namespace KT1::Core::Wrecks

#endif
