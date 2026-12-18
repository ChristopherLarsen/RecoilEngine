/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

struct UnitDef;

namespace SupComBuildSnap {
	// customParams.supcom_footprint_squares = "1": the footprint is in map squares and snaps to the 8-elmo grid
	bool Fine(const UnitDef* def);
	// the centre on one axis for a fine footprint of `size` squares: odd sizes centre on a square, even sizes on a square
	// line, the nearest one, ties to the even line (the game snap, code/gamedata/place_rules.lua SnapAxis with the 8-elmo grid)
	float Axis(float v, int size);
	// PARITY: Physics.SkirtSizeX/Z (UEB3101 radar: footprint 1, skirt 2): the original snaps the skirt, centred on the footprint
	// (SkirtOffset = -(skirt - footprint) / 2 on every structure), to whole squares. The skirt in squares on the unit's x (z: false)
	// axis after facing, from customParams place_x/place_z (elmos); never below the footprint `size`
	int Skirt(const UnitDef* def, int facing, bool x, int size);
}
