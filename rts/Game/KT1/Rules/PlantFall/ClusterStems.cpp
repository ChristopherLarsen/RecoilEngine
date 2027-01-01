/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Rules/PlantFall/ClusterStems.h"

#include <string>

#include "Game/KT1/Core/PlantFall/PlantFallState.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"

namespace KT1::ClusterStems {
namespace {
const FeatureDef* Single(const std::string& name) {
	if (name.empty()) return nullptr;
	const FeatureDef* fd = featureDefHandler->GetFeatureDef(name, false);
	return fd != nullptr && DefParams::Is(*fd, "prop_class", "knockable_single") ? fd : nullptr;
}
} // namespace

std::vector<Child> Of(const CFeature& cluster) {
	std::vector<Child> out;
	// An authored child piece names a single prop, optionally with a copy
	// number. Prefer an exact name because our own variants also end in digits.
	for (size_t i = 1; i < cluster.localModel.pieces.size(); ++i) {
		const auto& piece = cluster.localModel.pieces[i];
		const std::string& name = piece.original->name;
		const FeatureDef* single = Single(name);
		if (single == nullptr) single = Single(Core::PlantFall::UnnumberedPiece(name));
		if (single != nullptr) out.push_back({single->id, cluster.GetObjectSpacePos(piece.GetAbsolutePos())});
	}
	return out;
}

} // namespace KT1::ClusterStems
