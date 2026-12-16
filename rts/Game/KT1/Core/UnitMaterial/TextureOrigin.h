/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <string_view>

namespace KT1::Core::UnitMaterial {

// KT1 exports S3O UVs with V inverted. Its packed DDS maps retain the
// original top row, just like the TGA sources. Keep all channels aligned.
inline bool TopDownDDS(std::string_view path) {
	// Terrain features sample palette rows at the bottom of the atlas.
	// Flipping it would give every material the unused grey rows at the top.
	if (path.starts_with("unittextures/ta_"))
		return path.ends_with("_tex1.dds") || path.ends_with("_tex2.dds");
	if (!path.starts_with("unittextures/t")) return false;
	path.remove_prefix(sizeof("unittextures/t") - 1);
	if (path.size() < 3 || path[0] < '0' || path[0] > '4' || path[1] != '_') return false;
	return path.ends_with("_tex1.dds") || path.ends_with("_tex2.dds") || path.ends_with("_normal.dds");
}

} // namespace KT1::Core::UnitMaterial
