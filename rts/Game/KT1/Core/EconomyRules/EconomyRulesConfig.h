/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: the system's config, game/data/kt1/economyrules.json (LUA-FREE ECON). No engine include.
//
// Upgrade, cancel and decay, adjacency, tech, build reasons and the deferred unit rules (eco_upgrade, eco_cancel,
// eco_adjacency, eco_tech, bld_reasons, unit_t36_rules). Per-unit numbers are the unit defs' customParams.
#ifndef KT1_ECONOMY_RULES_CONFIG_H
#define KT1_ECONOMY_RULES_CONFIG_H

#include <array>
#include <string>
#include <vector>

namespace KT1::Core::EconomyRules {

struct EconomyRulesConfig {
	float cancel_decay_per_s = 0.0005f;                   // PLACEHOLDER: an abandoned site's progress lost (REQ ECO-016 R2)
	// port 02-110: a barely started site of these unit families decays faster while abandoned
	std::string fast_decay_kinds = "T1-BLD-PD,T1-BLD-AA,T1-BLD-TORP"; // DESIGN
	float fast_decay_work = 15.0f;                        // PARITY:02-110 invested build power below this threshold
	float fast_decay_rate = 0.75f;                        // PARITY:02-110 15 work of health in 20 seconds
	float cancel_check_s = 0.2f;                          // DESIGN: between abandoned-site passes
	float cancel_confirm_s = 0.1f;                        // DESIGN: wait for the engine to drop a cancelled item
	float adjacency_gap_cells = 1.0f;                     // PLACEHOLDER (REQ ECO-014)
	float assist_search_elmo = 600.0f;                    // DESIGN: where an upgrade looks for its guards
	float reasons_period_s = 0.33333334f;                 // DESIGN: each builder's build reasons
	float reasons_refresh_s = 3.0f;                       // DESIGN: a full redo whatever the inputs
	std::string text_restricted = "Restricted in this game"; // DESIGN
	std::string text_cap = "Unit cap reached";            // DESIGN
	std::string text_tier = "Needs a tier %d factory";    // DESIGN
	float scout_check_s = 0.5f;                           // DESIGN: between scout deploy checks
	float deploy_idle_s = 2.0f;                           // DESIGN: a still scout deploys after this
	float deploy_pack_s = 0.8f;                           // DESIGN: held while it packs
	float launch_dist_elmo = 96.0f;                       // DESIGN: straight out of an air factory
	float exit_margin_elmo = 16.0f;                       // DESIGN: open water between a dock and its ship

	template<class S> void Describe(S& s) {
		s.Field("cancel_decay_per_s", cancel_decay_per_s);
		s.Field("fast_decay_kinds", fast_decay_kinds);
		s.Field("fast_decay_work", fast_decay_work);
		s.Field("fast_decay_rate", fast_decay_rate);
		s.Field("cancel_check_s", cancel_check_s);
		s.Field("cancel_confirm_s", cancel_confirm_s);
		s.Field("adjacency_gap_cells", adjacency_gap_cells);
		s.Field("assist_search_elmo", assist_search_elmo);
		s.Field("reasons_period_s", reasons_period_s);
		s.Field("reasons_refresh_s", reasons_refresh_s);
		s.Field("text_restricted", text_restricted);
		s.Field("text_cap", text_cap);
		s.Field("text_tier", text_tier);
		s.Field("scout_check_s", scout_check_s);
		s.Field("deploy_idle_s", deploy_idle_s);
		s.Field("deploy_pack_s", deploy_pack_s);
		s.Field("launch_dist_elmo", launch_dist_elmo);
		s.Field("exit_margin_elmo", exit_margin_elmo);
	}
};

} // namespace KT1::Core::EconomyRules

#endif
