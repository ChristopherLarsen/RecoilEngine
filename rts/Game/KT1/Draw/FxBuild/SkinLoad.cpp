/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the surface points (SiteSkin.h) of a unit type's model, made beside the picture when a builder first works at one.

#include <chrono>
#include <future>
#include <tuple>
#include <utility>
#include <vector>

#include "Game/KT1/Core/UnitAnim/RaisedArm.h"
#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1::FxBuild {

namespace {

// beside the picture: reads the model as it was loaded, nothing else of the game
std::pair<std::vector<SkinPoint>, Rim> Measure(const S3DModel* model, bool raised) {
	constexpr int32_t POINTS = 256;   // DESIGN: a point every three elmos on a land factory
	const auto onArm = [](const S3DModelPiece* piece) {
		for (; piece != nullptr; piece = piece->parent) if (piece->name.starts_with("arm_yaw")) return true;
		return false;
	};
	std::vector<Core::Fx::Vec3> corners;
	for (int i = 0; i < model->numPieces; ++i) {
		const S3DModelPiece* piece = model->GetPiece(i);
		if (raised && onArm(piece)) continue;
		const auto& from = piece->GetVerticesVec();
		const auto& order = piece->GetIndicesVec();
		for (size_t k = 0; k + 2 < order.size(); k += 3) {
			for (size_t c = k; c < k + 3; ++c) {
				const float3 p = piece->bposeTransform * from[order[c]].pos;
				corners.push_back({p.x, p.y, p.z});
			}
		}
	}
	return {MakeSkin(corners, POINTS), MakeRim(corners)};
}

} // namespace

const System::ModelSkin& System::SkinOf(int defId) {
	const auto [it, fresh] = skins.try_emplace(defId);
	ModelSkin& skin = it->second;
	if (fresh) {
		const UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
		const S3DModel* model = def != nullptr ? def->LoadModel() : nullptr;
		if (model == nullptr) return skin;
		// arms that stand elsewhere than in the model's own pose (Core/UnitAnim/RaisedArm.h) are no place to point at
		skin.work = std::async(std::launch::async, Measure, model, Core::UnitAnim::RaisedArm::Model(DefParams::Text(*def, "art_model")));
	} else if (skin.work.valid() && skin.work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
		std::tie(skin.points, skin.rim) = skin.work.get();
	}
	return skin;
}

} // namespace KT1::FxBuild
