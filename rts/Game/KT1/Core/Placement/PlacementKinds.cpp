/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: MakeKind, game_placement.lua's per-kind loop over UnitDefs.

#include "PlacementKinds.h"

#include <cstdlib>
#include <limits>

namespace KT1::Core::Placement {

namespace {

// tonumber: the whole text one number (spaces around allowed); false: not a number
bool ToNumber(const std::string& text, float& out) {
	if (text.empty()) return false;
	char* end = nullptr;
	const double v = std::strtod(text.c_str(), &end);   // KT1 lint: allow double the Lua computes this in double (place_rules.lua)
	if (end == text.c_str()) return false;
	while (*end == ' ' || (*end >= '\t' && *end <= '\r')) ++end;
	if (*end != '\0') return false;
	out = static_cast<float>(v);
	return true;
}

} // namespace

Kind MakeKind(const DefFacts& d, const PlacementConfig& c) {
	Kind k;
	k.structure = !d.fake && ((!d.canMove && !d.canFly) || d.mobileBuild);   // DS-000182: a false contact occupies nothing
	k.xsize = d.xsize;
	k.zsize = d.zsize;
	k.fine = d.fine;
	k.skirtX = d.skirtX;
	k.skirtZ = d.skirtZ;
	k.levels = d.levels;
	k.deposit = d.needsPoint ? DepositKind::MASS : (d.needsHydrocarbon ? DepositKind::HYDROCARBON : DepositKind::NONE);
	k.surfaceDepth = 0;                                   // the original's MinWaterDepth default: any water depth
	k.variation = std::numeric_limits<float>::infinity();
	if (!k.structure) return k;
	// BLD-002 R2: the kind's build_on (the gmatch "[^,]+" pieces, as written); "seabed" names the sea floor
	bool any = false;
	size_t at = 0;
	while (at <= d.buildOn.size()) {
		const size_t comma = d.buildOn.find(',', at);
		const std::string w = d.buildOn.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
		if (!w.empty()) {
			any = true;
			if (w == "land") k.layers.land = true;
			else if (w == "seabed" || w == "sea floor") k.layers.seaFloor = true;
			else if (w == "water" || w == "water surface") k.layers.water = true;
			else if (w == "sub" || w == "under water") k.layers.sub = true;   // recheck 02-035: "under water" names the submarine layer
		}
		if (comma == std::string::npos) break;
		at = comma + 1;
	}
	if (!any) {                                         // the engine's flags where no list is given
		k.layers.land = d.minWaterDepth <= 0;
		k.layers.water = d.floatOnWater;
		k.layers.seaFloor = d.maxWaterDepth > 0;
	}
	// BLD-002 R3, R4: deposit kinds and "unlimited" have no limit; else the number (map units) or the default
	if (!(d.needsPoint || d.needsHydrocarbon || d.maxGroundVariation == "unlimited")) {
		float mv = 0;
		k.variation = (ToNumber(d.maxGroundVariation, mv) ? mv : c.default_ground_variation) * MU;
	}
	// WATER-1 G2: the kind's own minimum water depth, as the original's Footprint.MinWaterDepth (faf-re STIMap.cpp
	// func_LocationIsFree: Water needs the skirt's highest ground at most water level - MinWaterDepth). First the def's
	// customParams.min_water_depth (map units), then the engine's own positive minWaterDepth; min_surface_depth only
	// where the def says neither.
	float own = 0;
	if (ToNumber(d.waterDepth, own) && own >= 0) k.surfaceDepth = own * MU;
	else if (d.minWaterDepth > 0) k.surfaceDepth = d.minWaterDepth;
	return k;
}

SiteValues MakeSiteValues(const PlacementConfig& c, float mapX, float mapZ) {
	SiteValues v;
	v.cell = c.cell_elmos;
	v.stride = c.sample_stride_elmos;
	v.mapX = mapX;
	v.mapZ = mapZ;
	return v;
}

} // namespace KT1::Core::Placement
