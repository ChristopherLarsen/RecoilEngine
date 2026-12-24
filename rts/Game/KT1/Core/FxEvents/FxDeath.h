/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: unit death and damage-state sets (replaces code/LuaRules/Gadgets/fx_death_sets.lua and
// gamedata/fx_death_logic.lua). Sizes in map units, times in ticks. No engine include.
//
// The roster (the lists and the sequence numbers) is data: its defaults are empty and the data file gives them, from the
// values the Lua reads in gamedata/fx_dth_roster.lua (the development roster).

#ifndef KT1_FX_DEATH_H
#define KT1_FX_DEATH_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::Core::Fx {

struct DeathSelectRow {
	std::string layer;                // DATA: land, air, water, sub
	float bound_lo = 0.0f;            // DATA: bound_xz at least this
	float bound_hi = -1.0f;           // DATA: and under this; negative: no upper end
	std::string base;                 // DATA: the set
	std::string extra;                // DATA: the extra set; empty: none
	float extra_below = 0.0f;         // DATA: the extra set only under this bound_xz
	template<class S> void Describe(S& s) {
		s.Field("layer", layer);
		s.Field("bound_lo", bound_lo);
		s.Field("bound_hi", bound_hi);
		s.Field("base", base);
		s.Field("extra", extra);
		s.Field("extra_below", extra_below);
	}
};

struct DeathSequenceRow {
	std::string kind;                 // DATA: mobile, air, structure, command, sea, sub
	int wait_min_ticks = 0;           // DATA
	int wait_max_ticks = 0;           // DATA
	template<class S> void Describe(S& s) {
		s.Field("kind", kind);
		s.Field("wait_min_ticks", wait_min_ticks);
		s.Field("wait_max_ticks", wait_max_ticks);
	}
};

struct DamageCountRow {
	float volume_above = 0.0f;        // DATA: map units cubed; 0: every unit
	int count = 1;                    // DATA: emitters
	float scale = 1.0f;               // DATA
	template<class S> void Describe(S& s) {
		s.Field("volume_above", volume_above);
		s.Field("count", count);
		s.Field("scale", scale);
	}
};

struct DamageStateRow {
	std::string fx_class;             // DATA: mobile, structure, sub
	std::string state;                // DATA
	float fraction = 0.0f;            // DATA: active below this health share
	std::string alternatives;         // DATA: "set+set|set": one alternative is drawn at random per emitter
	template<class S> void Describe(S& s) {
		s.Field("fx_class", fx_class);
		s.Field("state", state);
		s.Field("fraction", fraction);
		s.Field("alternatives", alternatives);
	}
};

// One step of a unit's own death (an experimental's, a commander's): what the original's death thread does at that time.
struct DeathScriptRow {
	std::string units;                // DATA: eco codes, "A|B"; rows with the same text are one script, in place of the sets by size
	std::string set;                  // DATA
	float at_s = 0.0f;                // DATA: seconds after the death
	int count = 1;                    // DATA: this many, each at a random place
	float every_s = 0.0f;             // DATA: seconds between them
	float box = 0.0f;                 // DATA: the places' share of the hit box, sideways
	float low = 0.5f;                 // DATA: and from this share of its height
	float high = 0.5f;                // DATA: to this
	float scale = 1.0f;               // DATA: times bound_xz: the size number the effect gets
	bool main = false;                // DATA: the main blast: the wreck shows and the engine's debris, mark and shake come with it
	// DATA: map units of water over the unit's place under which the step still plays; 0: on land only; negative: at any depth, as
	// the original's scripts, which ask for no layer
	float depth = -1.0f;
	// DATA: on the main row: the ordinary death marks that come with it, on land. Rows without any set leave the unit its ordinary death
	int main_marks = 1;
	float mark = 0.0f;                // DATA: also a crater on the ground under the unit, this wide, map units; 0: none
	float mark_life_s = 0.0f;         // DATA: how long it stays; 0: for good (PARITY: engine/Sim.lua CreateDecal, duration 0)
	float mark_cut = 0.0f;            // DATA: the camera distance at which it is no longer drawn, map units; 0: by its size
	bool mark_burn = false;           // DATA: the mark is a scorch, not a crater
	std::string blast;                // DATA: a large look by its script tree's name (ParseScriptTree), played at the unit's place; empty: none
	template<class S> void Describe(S& s) {
		s.Field("units", units);
		s.Field("set", set);
		s.Field("at_s", at_s);
		s.Field("count", count);
		s.Field("every_s", every_s);
		s.Field("box", box);
		s.Field("low", low);
		s.Field("high", high);
		s.Field("scale", scale);
		s.Field("main", main);
		s.Field("depth", depth);
		s.Field("main_marks", main_marks);
		s.Field("mark", mark);
		s.Field("mark_life_s", mark_life_s);
		s.Field("mark_cut", mark_cut);
		s.Field("mark_burn", mark_burn);
		s.Field("blast", blast);
	}
};

struct DeathConfig {
	bool enabled = true;              // DESIGN: the Lua's mod option fx_dth_sets
	float tick_s = 0.15f;             // DESIGN: one tick of the waits below
	float scan_s = 0.5f;              // DESIGN: damaged units' health is read twice a second
	float state_repeat_s = 2.0f;      // DESIGN: a damage-state emitter is made again after this
	float map_unit = 8.0f;            // REQ OUT-0001: elmos per map unit
	float air_above_units = 2.0f;     // DESIGN: higher than this above ground or water is the air layer, map units
	float sub_below_units = 1.0f;     // DESIGN: deeper than this over a sea floor is the sub layer, map units
	std::string effect_prefix = "fxs_dth_";   // DESIGN: effect name = prefix + set
	float bound_xz_factor = 0.0f;     // DATA: bound_xz = factor x (sx + sz)
	std::vector<DeathSelectRow> selection;    // DATA
	std::vector<DeathSequenceRow> sequence;   // DATA
	float timed_threshold = 0.0f;     // DATA: structures whose mean of x and z is at least this make the timed run first
	float timed_wait_ticks[2] = {0.0f, 0.0f};         // DATA: between two timed hits
	// DATA: {factor, low}: floor(factor x legacy XYZ radius x a random whole number from low to timed_count_random_max) + 1
	// hits. A factor of 0: low hits per map unit of the wider side
	float timed_count_per_legacy[2] = {0.0f, 0.0f};
	int timed_count_random_max = 4;   // PARITY: defaultexplosions.lua CreateTimedStuctureUnitExplosion, GetRandomInt(2,4)
	float timed_offset_box_fraction = 0.0f;           // DATA
	int timed_pause_ticks = 0;        // DATA: before the final sets
	std::string timed_set;            // DATA: the timed run's hit (empty: none)
	std::string air_kill_set;         // DATA: one hit at a kill in flight (empty: none)
	// DS-000189: a sinking ship or submarine keeps making effects at random places of its hull while it goes down.
	// A name left empty makes nothing for that depth; all four empty: no sinking effects.
	std::string sink_above_set;       // DATA: a place still above the water
	std::string sink_surface_set;     // DATA: a place within sink_surface_units of the water: ripples, wash
	std::string sink_burst_set;       // DATA: a place under that: the burst or flash under water
	std::string sink_bubble_set;      // DATA: a place under that: bubbles (made with the burst)
	int sink_rounds = 4;              // DESIGN: rounds of the sinking effects
	float sink_round_s = 0.3f;        // PARITY: SinkDestructionEffects, after round i (from 0): i times this plus the random wait
	float sink_wait_s[2] = {0.4f, 1.0f};   // DESIGN: the random wait of one round
	float sink_surface_units = 1.0f;  // DESIGN: map units under the water that still count as the surface
	float sink_seconds_per_size = 4.0f;    // DESIGN: the sink lasts this per map unit of size ...
	float sink_size_min = 2.0f;       // DESIGN: ... the size clamped to this
	float sink_size_max = 7.0f;       // DESIGN: ... and this
	// the size number of one round: volume x this, clamped, times a random share from sink_scale_low to 1. 0: always 0
	float sink_scale_per_volume = 0.0f;    // DATA
	float sink_scale_min = 0.5f;      // PARITY: lua/sim/Unit.lua SinkDestructionEffects, the clamp of volume / 20
	float sink_scale_max = 2.5f;      // PARITY: the same
	float sink_scale_low = 0.5f;      // PARITY: the same, half of it to all of it
	// a unit's wreck smokes from floor(per_size x (sx + sy + sz)) + 1 places, each its own size number from min to max.
	// Empty: the criteria effects' wisps alone
	std::string wreck_smoke_set;      // DATA
	float wreck_smoke_per_size = 0.2f;     // PARITY: lua/sim/Unit.lua CreateWreckageEffects
	float wreck_smoke_scale[2] = {0.5f, 1.25f};   // PARITY: the same
	float wreck_smoke_box = 0.6f;     // DESIGN: the places' share of the hit box
	// true: the criteria effects take their size and the time of the main blast from these sets (CritDeath bound, mainS)
	// and make no blasts of their own before it; the wreck shows with the main set
	bool one_timeline = false;        // DATA
	std::vector<DeathScriptRow> scripts;   // DATA
	std::vector<DamageCountRow> damage_counts;        // DATA
	std::vector<DamageStateRow> damage_states;        // DATA
	template<class S> void Describe(S& s) {
		s.Field("enabled", enabled);
		s.Field("tick_s", tick_s);
		s.Field("scan_s", scan_s);
		s.Field("state_repeat_s", state_repeat_s);
		s.Field("map_unit", map_unit);
		s.Field("air_above_units", air_above_units);
		s.Field("sub_below_units", sub_below_units);
		s.Field("effect_prefix", effect_prefix);
		s.Field("bound_xz_factor", bound_xz_factor);
		s.List("selection", selection, [](auto& o, DeathSelectRow& r) { r.Describe(o); });
		s.List("sequence", sequence, [](auto& o, DeathSequenceRow& r) { r.Describe(o); });
		s.Field("timed_threshold", timed_threshold);
		s.Field("timed_wait_ticks", timed_wait_ticks);
		s.Field("timed_count_per_legacy", timed_count_per_legacy);
		s.Field("timed_count_random_max", timed_count_random_max);
		s.Field("timed_offset_box_fraction", timed_offset_box_fraction);
		s.Field("timed_pause_ticks", timed_pause_ticks);
		s.Field("timed_set", timed_set);
		s.Field("air_kill_set", air_kill_set);
		s.Field("sink_above_set", sink_above_set);
		s.Field("sink_surface_set", sink_surface_set);
		s.Field("sink_burst_set", sink_burst_set);
		s.Field("sink_bubble_set", sink_bubble_set);
		s.Field("sink_rounds", sink_rounds);
		s.Field("sink_round_s", sink_round_s);
		s.Field("sink_wait_s", sink_wait_s);
		s.Field("sink_surface_units", sink_surface_units);
		s.Field("sink_seconds_per_size", sink_seconds_per_size);
		s.Field("sink_size_min", sink_size_min);
		s.Field("sink_size_max", sink_size_max);
		s.Field("sink_scale_per_volume", sink_scale_per_volume);
		s.Field("sink_scale_min", sink_scale_min);
		s.Field("sink_scale_max", sink_scale_max);
		s.Field("sink_scale_low", sink_scale_low);
		s.Field("wreck_smoke_set", wreck_smoke_set);
		s.Field("wreck_smoke_per_size", wreck_smoke_per_size);
		s.Field("wreck_smoke_scale", wreck_smoke_scale);
		s.Field("wreck_smoke_box", wreck_smoke_box);
		s.Field("one_timeline", one_timeline);
		s.List("scripts", scripts, [](auto& o, DeathScriptRow& r) { r.Describe(o); });
		s.List("damage_counts", damage_counts, [](auto& o, DamageCountRow& r) { r.Describe(o); });
		s.List("damage_states", damage_states, [](auto& o, DamageStateRow& r) { r.Describe(o); });
	}
};

constexpr int32_t DEATH_STATES = 4;   // DESIGN: damage states one fx class may have

// the roster with its names resolved once (Start): indexes into the effect list, -1: none
struct DeathSelect { DeathLayer layer = DeathLayer::Land; float lo = 0.0f, hi = -1.0f, extraBelow = 0.0f; int32_t base = -1, extra = -1; };
struct DamageState { float fraction = 0.0f; std::vector<std::vector<int32_t>> alternatives; };
struct DeathStep { float atS = 0.0f, everyS = 0.0f, box = 0.0f, low = 0.0f, high = 0.0f, scale = 0.0f; int32_t set = -1, count = 0; bool main = false; float depth = -1.0f; int32_t mark = -1, mainMarks = 1; };   // mark: a DeathPlan::marks index
struct DeathGroundMark { float width = 0.0f, lifeS = 0.0f, cut = 0.0f; bool burn = false; ScriptTree blast = ScriptTree::None; };   // map units; lifeS 0: for good; blast: no mark, but this look
struct DeathPlan {
	std::vector<DeathSelect> selection;
	std::vector<DamageState> states[3];         // by fx class: mobile, structure, sub
	std::vector<std::string> sets;              // the set names the indexes above point at
	int32_t timedSet = -1, airKillSet = -1;
	int32_t sinkAbove = -1, sinkSurface = -1, sinkBurst = -1, sinkBubble = -1;   // DS-000189
	int32_t wreckSmoke = -1;
	std::vector<std::vector<DeathStep>> scripts;   // by DeathScriptOf
	std::vector<DeathGroundMark> marks;         // the scripts' own
	float topFraction = 0.0f;                   // the highest threshold of any class
};

// a mark waits among the death sets (PendingSet::set): the sets count up from 0, -1 is none and the marks count down from -2
constexpr int32_t MarkAsSet(int32_t mark) { return -2 - mark; }
constexpr int32_t MarkOfSet(int32_t set) { return -2 - set; }     // negative: a set or none

struct DeathParts {
	int32_t waitTicks = 0;
	bool timed = false;
	int32_t base = -1, extra = -1;              // indexes into DeathPlan::sets
};

// false: a roster row names an unknown layer or class (the row is left out)
bool ResolveDeathPlan(const DeathConfig& c, DeathPlan& out);
// the script of a unit by its eco code, an index into DeathPlan::scripts; -1: none
int32_t DeathScriptOf(const DeathConfig& c, std::string_view code);
DeathLayer LayerOf(const DeathConfig& c, float y, float groundHeight);
int32_t DamageClassOf(DeathKind kind);          // 0 mobile, 1 structure, 2 sub
// sizes in map units; legacy: the larger horizontal size. One random draw (the wait).
DeathParts PartsOfDeath(const DeathConfig& c, const DeathPlan& plan, DeathKind kind, DeathLayer layer, float sx, float sz,
	float legacy, int32_t (*range)(void* ctx, int32_t lo, int32_t hi), void* ctx);
uint32_t ActiveStates(const DeathPlan& plan, int32_t damageClass, float healthShare);   // bit per state
int32_t DamageEmitters(const DeathConfig& c, float volume);

} // namespace KT1::Core::Fx

#endif
