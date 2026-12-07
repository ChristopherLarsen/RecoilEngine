/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the system's config, game/data/kt1/buildsteps.json (LUA-FREE ECON). No engine include.
//
// Building, repair, reclaim and capture (game_eco.lua). Defaults are the design layer's (design/rules.lua) or the
// gadget's own; the development roster's values come from the data file. Costs, build times and rates are the unit
// defs'. A factory pair's extra hold and a unit's ideal clearance are lists by unit code.
#ifndef KT1_BUILD_STEPS_CONFIG_H
#define KT1_BUILD_STEPS_CONFIG_H

#include <array>
#include <string>
#include <vector>

namespace KT1::Core::BuildSteps {

// a factory and unit pair's own extra hold, by unit codes
struct PairHold {
	std::string factory;
	std::string unit;
	float seconds = 0;                     // DESIGN: unset
	template<class S> void Describe(S& s) {
		s.Field("factory", factory);
		s.Field("unit", unit);
		s.Field("seconds", seconds);
	}
};

// a unit whose pad clearance is taken from its ideal motion, by unit name
struct IdealClear {
	std::string unit;
	float seconds = 0;                     // DESIGN: unset
	template<class S> void Describe(S& s) {
		s.Field("unit", unit);
		s.Field("seconds", seconds);
	}
};

struct BuildStepsConfig {
	float construction_start_health = 5.0f;               // PLACEHOLDER (design/rules.lua; REQ ECO-005 R1)
	float reclaim_rate_factor = 4.0f;                     // PLACEHOLDER (design/rules.lua; REQ ECO-008 R1)
	float capture_rate_factor = 1.5f;                     // PLACEHOLDER (design/rules.lua; REQ ECO-010 R1)
	float repair_cost_factor = 0.75f;                     // DESIGN (design/rules.lua; REQ ECO-007 R2)
	float unit_reclaim_rate_factor = 0;                   // PROVISIONAL: unset, the data file gives it (ECO-019 v2 OPEN-LR-3)
	float unit_reclaim_time_mult = 1.0f;                  // PROVISIONAL: neutral (OPEN-LR-3)
	float wreck_reclaim_time_mult = 1.0f;                 // DESIGN: neutral when the data has none
	float capture_grace_s = 3.0f;                         // PLACEHOLDER: capture work kept with no captor (REQ ECO-010 R4)
	float work_start_latency_s = 0.2f;                    // PLACEHOLDER (REQ ORD-006 R2)
	float reclaim_start_latency_s = -1;                   // DESIGN: unset (below 0) takes work_start_latency_s
	float exit_wait_s = 1.0f;                             // DESIGN: before a factory shows it waits for its exit
	float shield_topup = 1.0f;                            // DESIGN: a whole shield in the time of a whole repair
	float rolloff_check_s = 0.1f;                         // PLACEHOLDER: between clearance checks (REQ ECO-012 R3)
	float rolloff_restart_s = 0;                          // DESIGN: unset (REQ ECO-012 R3)
	float rolloff_clear_air_s = 0;                        // DESIGN: unset
	float finish_anim_s = 0;                              // DESIGN: unset
	float default_pad_free_fraction = 0.5f;               // DESIGN: clearance as a share of the unit footprint side (0.125 tried 2026-12-06, no effect on ECO-012-H, shifted AI timing; reverted)
	float rolloff_ideal_start_s = -1;                     // DESIGN: unset (below 0) measures clearance on the unit; the game data sets the released move-off delay (REQ ECO-012 v13 R3c)
	std::vector<PairHold> pair_extra_hold = {};           // DESIGN: empty
	std::vector<IdealClear> ideal_clear = {};             // DESIGN: empty

	template<class S> void Describe(S& s) {
		s.Field("construction_start_health", construction_start_health);
		s.Field("reclaim_rate_factor", reclaim_rate_factor);
		s.Field("capture_rate_factor", capture_rate_factor);
		s.Field("repair_cost_factor", repair_cost_factor);
		s.Field("unit_reclaim_rate_factor", unit_reclaim_rate_factor);
		s.Field("unit_reclaim_time_mult", unit_reclaim_time_mult);
		s.Field("wreck_reclaim_time_mult", wreck_reclaim_time_mult);
		s.Field("capture_grace_s", capture_grace_s);
		s.Field("work_start_latency_s", work_start_latency_s);
		s.Field("reclaim_start_latency_s", reclaim_start_latency_s);
		s.Field("exit_wait_s", exit_wait_s);
		s.Field("shield_topup", shield_topup);
		s.Field("rolloff_check_s", rolloff_check_s);
		s.Field("rolloff_restart_s", rolloff_restart_s);
		s.Field("rolloff_clear_air_s", rolloff_clear_air_s);
		s.Field("finish_anim_s", finish_anim_s);
		s.Field("default_pad_free_fraction", default_pad_free_fraction);
		s.Field("rolloff_ideal_start_s", rolloff_ideal_start_s);
		s.List("pair_extra_hold", pair_extra_hold, [](auto& o, PairHold& item) { item.Describe(o); });
		s.List("ideal_clear", ideal_clear, [](auto& o, IdealClear& item) { item.Describe(o); });
	}
};

} // namespace KT1::Core::BuildSteps

#endif
