/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1: a unit model is loaded at the size its unit has in the original (game data gamedata/model_scale). Its far meshes and its
// wreck are the same model, so they take the same scale. Engine-free.

#ifndef KT1_CORE_MODEL_SCALE_H
#define KT1_CORE_MODEL_SCALE_H

#include <string>
#include <string_view>

namespace KT1::Core::ModelScale {

// "objects3d/final/T1_Mex_Y_lod1.s3o" -> "t1_mex_y": the row's name in the table
inline std::string RowOf(std::string_view path) {
	if (const size_t at = path.find_last_of("/\\"); at != path.npos) path.remove_prefix(at + 1);
	path = path.substr(0, path.find_last_of('.'));
	std::string row;
	for (const char c : path) row += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
	const size_t lod = row.rfind("_lod");
	if (lod != row.npos && lod + 4 < row.size() && row.find_first_not_of("0123456789", lod + 4) == row.npos) row.resize(lod);
	return row;
}

// a scale outside these is a fault of the table: the model keeps its size
constexpr float LEAST = 0.1f, MOST = 10.0f;   // DESIGN
constexpr bool Valid(float scale) { return scale >= LEAST && scale <= MOST; }

} // namespace KT1::Core::ModelScale

#endif
