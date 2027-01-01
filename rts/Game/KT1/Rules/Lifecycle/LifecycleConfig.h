/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Lifecycle config: data/kt1/lifecycle.json. Engine-free. A list names kinds of unit ("T1-BLD-PD", Ident::Kind) or one unit by its whole code.

#ifndef KT1_LIFECYCLE_CONFIG_H
#define KT1_LIFECYCLE_CONFIG_H

#include "Game/KT1/Data/Schema.h"
#include "Game/KT1/Core/Lifecycle/Lifecycle.h"

#include <string>
#include <vector>

namespace KT1 {

struct LifecycleConfig {
	// port 02-069: structures that are built facing the enemy.
	// PARITY: lua/sim/units/StructureUnit.lua:65 armed ones and the missile defences, without the Aeon one (T2-ABM-Y)
	std::vector<std::string> aim_kinds = {"T1-BLD-PD", "T1-BLD-AA", "T1-BLD-TORP", "T2-BLD-PD", "T2-BLD-AA", "T2-BLD-TORP", "T2-ABM-A",
		"T2-ABM-X", "T2-ABM-Z", "T3-BLD-PD", "T3-BLD-AA", "T3-BLD-TORP"};
	std::vector<std::string> air_kinds = {"T1-BLD-AA", "T2-BLD-AA", "T3-BLD-AA"};   // DESIGN: of those, the ones that look for aircraft
	// PARITY: lua/sim/units/StructureUnit.lua:67,184-234 static artillery of tech 2 up faces the map centre in quarter turns;
	// T4-BLD-ARTY is the experimental static artillery (UEB2401, XAB2307)
	std::vector<std::string> centre_kinds = {"T2-BLD-ARTY", "T3-BLD-ARTY", "T4-BLD-ARTY"};
	float aim_min_radius = 320.0f;     // PARITY: StructureUnit.lua:186 the least search radius, elmos (40 map units)
	float aim_range_factor = 1.1f;     // PARITY: StructureUnit.lua:190 search radius over the longest weapon range
	bool rebuild = true;               // DESIGN (port 02-070): repairers of a structure that dies rebuild it
	float rebuild_overkill = 1.0f;     // PARITY:02-070 overkill ratio above which no wreck is left, so no rebuild
	std::vector<std::string> terrain_health;   // DESIGN (port 02-098): "terrain type name:health per second"
	float terrain_period_s = 1.0f;     // PARITY:05-036 one health update per second
	std::vector<std::string> activation = Core::Lifecycle::ActivationTimes();   // PARITY:02-116 "unit code:seconds"
	std::vector<std::string> slope_kinds = {"T1-BLD-WALL", "T1-BLD-PD", "T1-BLD-MEX", "T2-BLD-MEX", "T3-BLD-MEX"};   // DESIGN (port 02-120)

	void Describe(Data::Schema& s) {
		s.Field("aim_kinds", aim_kinds);
		s.Field("air_kinds", air_kinds);
		s.Field("centre_kinds", centre_kinds);
		s.Field("aim_min_radius", aim_min_radius, Data::AtLeast(0));
		s.Field("aim_range_factor", aim_range_factor, Data::AtLeast(0));
		s.Field("rebuild", rebuild);
		s.Field("rebuild_overkill", rebuild_overkill, Data::AtLeast(0));
		s.Field("terrain_health", terrain_health);
		s.Field("terrain_period_s", terrain_period_s, Data::AtLeast(0));
		s.Field("activation", activation);
		s.Field("slope_kinds", slope_kinds);
	}
};

} // namespace KT1

#endif
