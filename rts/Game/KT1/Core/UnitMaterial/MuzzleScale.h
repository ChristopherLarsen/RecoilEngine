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

} // namespace KT1::Core::UnitMaterial

#endif
