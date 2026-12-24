/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders: its config (data/kt1/builders.json). Engine-free. The members hold the defaults, each with its
// source label; times are seconds, ticks are sim frames. The count definition itself is Core's (BuildersState.h).

#ifndef KT1_RULES_BUILDERS_BUILDERSCONFIG_H
#define KT1_RULES_BUILDERS_BUILDERSCONFIG_H

#include "Game/KT1/Data/Schema.h"

namespace KT1 {

struct BuildersConfig {
	float spawnY = 0.12f;          // DESIGN (10-028): elmos above the builder a bot spawns at
	float ringRadius = 0.55f;      // DESIGN (10-028): the spawn ring's radius, elmos
	float startAngle = 3.2f;       // DESIGN (10-028): the spawn ring's first slot angle, radians
	float returnS = 0.22f;         // DESIGN (10-028): seconds from idle to the return starting
	float pauseBaseS = 0.55f;      // DESIGN (10-028): a paused builder's return delay base, seconds
	float pauseSpanS = 2.1f;       // DESIGN (10-028): plus this times a random draw in [0, 1)
	float returnElevation = 1.12f; // DESIGN (10-028): elmos above the builder the bots return to
	int pollTicks = 4;             // DESIGN (10-028): frames of 30 a second between two return checks
	float thresholdStart = 0.22f;  // DESIGN (10-028): the return check's first distance-squared threshold
	float thresholdStep = 0.11f;   // DESIGN (10-028): added per bot per check
	int killStaggerMinTicks = 2;   // DESIGN (10-028): frames of 30 a second before the first bot dies with its builder
	int killStaggerSpanTicks = 11; // DESIGN (10-028): plus a random draw in [0, this) such frames per bot killed

	void Describe(Data::Schema& s) {
		s.Field("spawn_y", spawnY, Data::AtLeast(0));
		s.Field("ring_radius", ringRadius, Data::AtLeast(0));
		s.Field("start_angle", startAngle);
		s.Field("return_s", returnS, Data::AtLeast(0));
		s.Field("pause_base_s", pauseBaseS, Data::AtLeast(0));
		s.Field("pause_span_s", pauseSpanS, Data::AtLeast(0));
		s.Field("return_elevation", returnElevation, Data::AtLeast(0));
		s.Field("poll_ticks", pollTicks, Data::AtLeast(1));
		s.Field("threshold_start", thresholdStart, Data::AtLeast(0));
		s.Field("threshold_step", thresholdStep, Data::AtLeast(0));
		s.Field("kill_stagger_min_ticks", killStaggerMinTicks, Data::AtLeast(0));
		s.Field("kill_stagger_span_ticks", killStaggerSpanTicks, Data::AtLeast(0));
	}
};

} // namespace KT1

#endif
