/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the four Commanders are drawn scaled (ArtTable.h CommanderScale), so their muzzle points, which the unit script
// gives at the model's own size, are scaled the same way: a shot and its flash leave from the gun that is seen. Engine-free.

#ifndef KT1_CORE_UNIT_MATERIAL_MUZZLE_SCALE_H
#define KT1_CORE_UNIT_MATERIAL_MUZZLE_SCALE_H

#include "ArtTable.h"

namespace KT1::Core::UnitMaterial {

// params: a unit definition's custom parameters. Read once when the definition loads (UnitDef::kt1MuzzleScale)
template<typename Params>
float MuzzleScale(const Params& params) {
	const auto it = params.find("art_model");
	return it == params.end() ? 1.0f : CommanderScale(it->second);
}

// where a point of the unit's model is drawn: `local` is the posed piece's point at the model's own size, in the unit's axes
// (x right, y up, z ahead) from its place. V: any x, y, z vector.
template<typename V>
V DrawnPoint(const V& place, const V& right, const V& up, const V& ahead, const V& local, float scale) {
	const float x = local.x * scale, y = local.y * scale, z = local.z * scale;
	return {place.x + right.x * x + up.x * y + ahead.x * z, place.y + right.y * x + up.y * y + ahead.y * z,
		place.z + right.z * x + up.z * y + ahead.z * z};
}

} // namespace KT1::Core::UnitMaterial

#endif
