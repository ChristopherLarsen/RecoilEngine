/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW: the table of ArtTable.h.

#include "ArtTable.h"

#include <algorithm>
#include <cstddef>
#include <tuple>

namespace KT1::Core::UnitMaterial {
namespace {

constexpr std::string_view FOLDER = "objects3d/";
constexpr std::string_view SUFFIX = ".s3o";

// one texture type's definitions, in definition order: defs[first, last)
bool TypeRow(const std::vector<ArtDef>& defs, size_t first, size_t last, ArtType& row) {
	size_t lead = first;
	while (lead < last && !defs[lead].art)
		lead++;
	if (lead == last)
		return false;
	row.textureType = defs[first].textureType;
	row.defId = defs[lead].defId;
	row.normalMap = NormalMapPath(defs[lead].artModel, defs[lead].modelPath);
	for (size_t i = first; i < last && row.fault == ArtFault::None; i++) {
		if (!defs[i].art)
			row.fault = ArtFault::Mixed;
		else if (NormalMapPath(defs[i].artModel, defs[i].modelPath) != row.normalMap)
			row.fault = ArtFault::TwoNormals;
		if (row.fault != ArtFault::None)
			row.faultDefId = defs[i].defId;
	}
	return true;
}

} // namespace

std::string NormalMapPath(std::string_view artModel, std::string_view modelPath) {
	std::string_view base = artModel.empty() ? modelPath : artModel;
	if (base.starts_with(FOLDER))
		base.remove_prefix(FOLDER.size());
	if (base.ends_with(SUFFIX))
		base.remove_suffix(SUFFIX.size());
	return "unittextures/" + std::string(base) + "_normal.tga";
}

std::vector<ArtType> BuildArtTable(std::vector<ArtDef> defs) {
	std::sort(defs.begin(), defs.end(), [](const ArtDef& a, const ArtDef& b) {
		return std::tie(a.textureType, a.defId) < std::tie(b.textureType, b.defId);
	});
	std::vector<ArtType> table;
	for (size_t first = 0; first < defs.size();) {
		size_t last = first;
		while (last < defs.size() && defs[last].textureType == defs[first].textureType)
			last++;
		ArtType row;
		if (TypeRow(defs, first, last, row))
			table.push_back(row);
		first = last;
	}
	return table;
}

} // namespace KT1::Core::UnitMaterial
