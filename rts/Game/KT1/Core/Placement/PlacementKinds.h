/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: a kind's placement facts from what its unit def says, as game_placement.lua builds its per-kind
// tables (isStructure, layers, variation, surfaceDepth, deposit; REQ BLD-001 R7, BLD-002 v2 R1 to R5). No engine include.
#ifndef KT1_PLACEMENT_KINDS_H
#define KT1_PLACEMENT_KINDS_H

#include "PlacementConfig.h"
#include "PlacementSite.h"

#include <string>

namespace KT1::Core::Placement {

constexpr float MU = 8;   // elmos per map unit (OUT-0001)

// the def's own values; strings as customParams holds them (absent: empty)
struct DefFacts {
	bool canMove = false, canFly = false, floatOnWater = false;
	int xsize = 2, zsize = 2;
	float minWaterDepth = 0, maxWaterDepth = 0;
	std::string buildOn;              // customParams.build_on: comma-separated layer names ("seabed" is the sea floor)
	std::string waterDepth;           // customParams.min_water_depth: the water layer's own minimum depth, map units (WATER-1 G2)
	std::string maxGroundVariation;   // customParams.max_ground_variation: map units, "unlimited", or empty (the default)
	bool needsPoint = false;          // customParams.eco_needs_point == "1": a mass deposit
	bool needsHydrocarbon = false;    // customParams.eco_needs_hydrocarbon == "1": a hydrocarbon deposit
	bool fine = false;                // customParams.supcom_footprint_squares == "1"
	bool mobileBuild = false;         // customParams.need_mobile_build == "1": placed by a builder, mobile when done
	bool fake = false;                // customParams.spc_blip == "1": a jammer's false contact, never on a site (DS-000182)
	float skirtX = 0, skirtZ = 0;     // customParams.skirt_x, skirt_z: the drawn skirt in elmos (0: none, the footprint's own test)
	bool levels = true;               // UnitDef levelGround: the skirt is levelled at creation (PARITY:FLATTEN-1)
};

// A mobile unit placed by an engineer occupies a structure site only during construction.
inline constexpr bool StructureOnSite(bool placed, bool mobileBuild, bool unfinished) {
	return placed && (!mobileBuild || unfinished);
}

Kind MakeKind(const DefFacts& d, const PlacementConfig& c);
SiteValues MakeSiteValues(const PlacementConfig& c, float mapX, float mapZ);

} // namespace KT1::Core::Placement

#endif
