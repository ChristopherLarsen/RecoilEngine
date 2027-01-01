/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core: one row type for "when this happens to a unit, do that, and undo it later", and the system's
// config, game/data/kt1/timedrules.json (LUA-FREE H01, COMBAT §4.3; step S21). No engine include.
//
// Replaces the per-unit timer walks of cmb_stun.lua (with its stun data file), cmb_charge.lua and cmb_crush.lua
// (with gamedata/cmb_crush.lua). A row names a trigger, a duration in seconds (made steps with Core::Rate) and the
// effect names at the start and at the end; per-unit state of every row waits on one DueWheel (TimedState.h). Later
// families add rows to the file and register their effects (TimedRulesApi.h): no change here.
// Describe is a template over the config schema (Data/Schema.h).

#ifndef KT1_CORE_TIMED_RULE_H
#define KT1_CORE_TIMED_RULE_H

#include <cstdint>
#include <string>
#include <vector>

namespace KT1::Core::TimedRules {

// what starts a row, as the file names it: "Explosion", "WeaponFire", "Step" (walked every step), "Armed" (a system)
enum class Trigger : uint8_t { Explosion, WeaponFire, Step, Armed };

struct TimedRow {
	std::string id;
	std::string on = "Armed";              // a Trigger name
	float duration_s = 0;                  // DESIGN: 0: the trigger gives the time (a weapon's stun entry)
	std::string effect_start;
	std::string effect_end;                // empty: nothing
	template<class S> void Describe(S& s) {
		s.Field("id", id);
		s.Field("on", on);
		s.Field("duration_s", duration_s);
		s.Field("effect_start", effect_start);
		s.Field("effect_end", effect_end);
	}
};

// REQ CMB-023 R1 to R4: one stun entry of a weapon
struct StunEntryConfig {
	float seconds = 0;                     // DESIGN: unset; the data file gives the values
	float radius_mu = 0;                   // map units; 0: only the unit the shot hit
	std::string allowed;                   // comma-separated classes; empty: any
	std::string excluded;                  // comma-separated classes
	template<class S> void Describe(S& s) {
		s.Field("seconds", seconds);
		s.Field("radius_mu", radius_mu);
		s.Field("allowed", allowed);
		s.Field("excluded", excluded);
	}
};

// the stuns of one weapon, named by unit code and weapon number (the roster) or by weapon def name (fixtures)
struct StunConfig {
	std::string unit_code;                 // empty: matched by weapon_name
	int weapon = 1;                        // the unit's weapon number, from 1
	std::string weapon_name;
	bool needs_upgrade = false;            // REQ CMB-023 R6
	std::vector<StunEntryConfig> entries;
	template<class S> void Describe(S& s) {
		s.Field("unit_code", unit_code);
		s.Field("weapon", weapon);
		s.Field("weapon_name", weapon_name);
		s.Field("needs_upgrade", needs_upgrade);
		s.List("entries", entries, [](auto& o, StunEntryConfig& item) { item.Describe(o); });
	}
};

// REQ CMB-017 v2, SPC-014 R4: footfall damage of one experimental walker. `feet` footfalls are spread
// evenly over cycle_mu, the way one walk cycle of the original covers, so the damage for a way walked is the original's; the original
// itself strikes as a foot bone comes down (moho/collision/CCollisionManipulator.cpp:864-868). They fall in turn on the points of our
// model (foot_1.., wheel_1..), whose number may differ. cycle_mu 0: radius_mu * 2 for every pair of feet (DESIGN, fixtures)
struct FootfallConfig {
	std::string unit_code;
	float amount = 0;                        // DESIGN: the data file gives the values (the defaults below are the roster)
	float radius_mu = 0;                     // map units
	int feet = 2;
	std::string roster_code = {};            // built-in alias only, ignored for design placeholders and explicit lists
	float cycle_mu = 0;                      // map units one walk cycle covers
	bool Matches(const std::string& code, bool roster) const {
		return !code.empty() && (code == unit_code || (roster && code == roster_code));
	}
	template<class S> void Describe(S& s) {
		s.Field("unit_code", unit_code);
		s.Field("amount", amount);
		s.Field("radius_mu", radius_mu);
		s.Field("feet", feet);
		s.Field("cycle_mu", cycle_mu);
	}
};

// tread crushing of one tracked experimental (REQ CMB-017 v3): a moving unit's four contact points pulse damage
// every pulse_s seconds; the points are the unit's corners (centre +/- heading and +/- perpendicular, each 0.8 x
// the unit's radius: DESIGN, replacing the wheel bone positions)
struct TreadCrushConfig {
	std::string unit_code;
	float amount = 0;                        // DESIGN: the data file gives the values (the default below is the roster)
	float radius_mu = 0;                     // map units
	float pulse_s = 0;                       // seconds between pulses; 0: the 3.15 s default (BuildDefs)
	std::string roster_code = {};            // built-in alias only, ignored for design placeholders and explicit lists
	bool Matches(const std::string& code, bool roster) const {
		return !code.empty() && (code == unit_code || (roster && code == roster_code));
	}
	template<class S> void Describe(S& s) {
		s.Field("unit_code", unit_code);
		s.Field("amount", amount);
		s.Field("radius_mu", radius_mu);
		s.Field("pulse_s", pulse_s);
	}
};

// an extra target class for units whose code holds a part
struct ClassByCode {
	std::string kinds;        // the kinds of unit ("T3-LAND-DEPUTY"), comma separated
	std::string class_name;
	template<class S> void Describe(S& s) {
		s.Field("kinds", kinds);
		s.Field("class_name", class_name);
	}
};

struct TimedRulesConfig {
	float elmos_per_mu = 8;                    // REQ OUT-0001: elmos in one map unit
	std::vector<TimedRow> rows = {             // DESIGN: the three rules this system replaces, in the order they run
		{"charge", "WeaponFire", 0, "draw_energy", ""},
		{"crush", "Step", 0, "crush", ""},
		{"stun", "Explosion", 0, "paralyze", "clear_paralyze"}};

	// stun (REQ CMB-023)
	float paralyze_over = 10;                  // DESIGN: paralysis is this many times the unit's maximum health
	float stun_hit_search = 256;               // DESIGN: elmos searched for the unit a point stun hit
	float stun_area_pad = 64;                  // DESIGN: elmos added to an area stun's sphere query
	float stun_hit_pad = 1;                    // DESIGN: elmos added to a unit's radius for a hit
	float stun_area_epsilon = 1e-6f;           // DESIGN: on the squared distance (the edge is inside)
	int stun_log_cap = 200;                    // DESIGN: stuns the test log keeps
	std::vector<StunConfig> stuns;             // REQ CMB-023; DESIGN: empty, the data file gives roster and fixtures
	std::vector<ClassByCode> extra_classes;    // REQ CMB-023 R1; DESIGN: empty

	// weapon charge (REQ ECO-018); per weapon: customParams shot_cost_energy and drain_energy
	float charge_look_period_s = 0.13333334f;  // DESIGN: seconds between progress events of a charging weapon
	int charge_look_cap = 64;                  // DESIGN: look events a step
	float charge_ready_epsilon = 1e-6f;        // DESIGN: energy short of the cost that still counts as complete
	float charge_min_request = 1e-12f;         // DESIGN: smaller requests are not made

	// crushing (REQ CMB-017); per def: customParams crushes and crushable
	float crush_contact_pad = 24;              // PLACEHOLDER: elmos around the footprint that count as contact
	float crush_query_pad = 24;                // DESIGN: elmos added to the cylinder query
	float crush_move_threshold = 1e-6f;        // DESIGN: squared horizontal speed, elmos per step, above which it walks

	// footfall damage (REQ CMB-017 v2, SPC-014 R4): the original values (ExperimentalFootfall weapons, radius
	// 1 mu), replaced when the game file lists footfalls; no friendly or self damage, Experimental armour immune
	// cycle_mu: MaxSpeed x the walk clip's seconds / AnimationWalkRate (tools/placeholder/walk_cycle.tsv in the game: 2.4 x 1.667,
	// 2.5 x 1.207, 2 x 3.241, 2.5 x 2.5)
	std::vector<FootfallConfig> footfalls = {
		{"UAL0401", 3500.0f, 1.0f, 2, "T4-LAND-MEGA-Y", 4.0f},
		{"URL0402", 1500.0f, 1.0f, 6, "T4-LAND-MEGA-B-X", 3.02f},
		{"XRL0403", 2500.0f, 1.0f, 4, "T4-LAND-MEGA-C-X", 6.48f},
		{"XSL0401", 3500.0f, 1.0f, 2, "T4-LAND-MEGA-Z", 6.25f}};

	// tread crushing (REQ CMB-017 v3): the original values (Fatboy tread damage 400, radius 1.2 mu,
	// PulseInterval 0.5 s, which is 0.4: WaitTicks(5) waits four ticks), replaced when the game file lists tread_crushes; no friendly or self damage, Experimental
	// armour immune, exactly four contact points (the corners, see TreadCrushConfig)
	std::vector<TreadCrushConfig> treadCrushes = {
		{"UEL0401", 400.0f, 1.2f, 0.4f, "T4-LAND-MEGA-A"}};

	template<class S> void Describe(S& s) {
		s.Field("elmos_per_mu", elmos_per_mu);
		s.List("rows", rows, [](auto& o, TimedRow& item) { item.Describe(o); });
		s.Field("paralyze_over", paralyze_over);
		s.Field("stun_hit_search", stun_hit_search);
		s.Field("stun_area_pad", stun_area_pad);
		s.Field("stun_hit_pad", stun_hit_pad);
		s.Field("stun_area_epsilon", stun_area_epsilon);
		s.Field("stun_log_cap", stun_log_cap);
		s.List("stuns", stuns, [](auto& o, StunConfig& item) { item.Describe(o); });
		s.List("extra_classes", extra_classes, [](auto& o, ClassByCode& item) { item.Describe(o); });
		s.Field("charge_look_period_s", charge_look_period_s);
		s.Field("charge_look_cap", charge_look_cap);
		s.Field("charge_ready_epsilon", charge_ready_epsilon);
		s.Field("charge_min_request", charge_min_request);
		s.Field("crush_contact_pad", crush_contact_pad);
		s.Field("crush_query_pad", crush_query_pad);
		s.Field("crush_move_threshold", crush_move_threshold);
		s.List("footfalls", footfalls, [](auto& o, FootfallConfig& item) { item.Describe(o); });
		s.List("tread_crushes", treadCrushes, [](auto& o, TreadCrushConfig& item) { item.Describe(o); });
	}
};

} // namespace KT1::Core::TimedRules

#endif
