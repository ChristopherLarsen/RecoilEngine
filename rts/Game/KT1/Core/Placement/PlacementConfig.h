/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: the system's config, game/data/kt1/placement.json (LUA-FREE ECON). No engine include.
//
// Structure placement and map props (game_placement.lua, map_props.lua; gamedata/place_values.lua).
#ifndef KT1_PLACEMENT_CONFIG_H
#define KT1_PLACEMENT_CONFIG_H

#include <string>

namespace KT1::Core::Placement {

struct PlacementConfig {
	// audit-placement-rules (owner ruling 2026-12-19): no global minimum water depth; each kind's own MinWaterDepth
	// (PlacementKinds.cpp) applies, default 0, as the original's Footprint.MinWaterDepth. These two are read from
	// placement.json and ignored until the game drops them.
	float min_surface_depth = 0.0f;                       // unused
	float min_sub_depth = 0.0f;                           // unused
	float default_ground_variation = 1.0f;                // PARITY:FLATTEN-4 the original's MaxGroundVariation default, map units; a kind that levels gets LEVEL_EXTRA more
	float cell_elmos = 16.0f;                             // PLACEHOLDER: the build grid
	float sample_stride_elmos = 8.0f;                     // DESIGN: terrain samples
	int clear_rings = 4;                                  // DESIGN: rings of spots around a site
	float clear_gap_elmos = 8.0f;                         // DESIGN: between the site edge and a moved unit
	int clear_max_tests = 48;                             // DESIGN: spots tested per unit at most
	float clear_goal_radius_elmos = 4.0f;                 // DESIGN: how near its spot a moved unit stops
	float airborne_height_elmos = 4.0f;                   // DESIGN: an aircraft this high never blocks
	float watch_s = 0.2f;                                 // DESIGN: between start-time site checks
	float moving_speed = 0.05f;                           // DESIGN: elmos per step of 30 a second above which a unit is under way

	template<class S> void Describe(S& s) {
		s.Field("min_surface_depth", min_surface_depth);
		s.Field("min_sub_depth", min_sub_depth);
		s.Field("default_ground_variation", default_ground_variation);
		s.Field("cell_elmos", cell_elmos);
		s.Field("sample_stride_elmos", sample_stride_elmos);
		s.Field("clear_rings", clear_rings);
		s.Field("clear_gap_elmos", clear_gap_elmos);
		s.Field("clear_max_tests", clear_max_tests);
		s.Field("clear_goal_radius_elmos", clear_goal_radius_elmos);
		s.Field("airborne_height_elmos", airborne_height_elmos);
		s.Field("watch_s", watch_s);
		s.Field("moving_speed", moving_speed);
	}
};

} // namespace KT1::Core::Placement

#endif
