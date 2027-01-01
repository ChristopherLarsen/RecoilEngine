/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the surface points (SiteSkin.h) of a unit type's model, made when a builder first works at one.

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

const System::ModelSkin& System::SkinOf(int defId) {
	const auto [it, fresh] = skins.try_emplace(defId);
	if (!fresh) return it->second;
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
	const S3DModel* model = def != nullptr ? def->LoadModel() : nullptr;
	if (model == nullptr) return it->second;
	constexpr int32_t POINTS = 256;   // DESIGN: a point every three elmos on a land factory
	// arms that stand elsewhere than in the model's own pose (Core/UnitAnim/RaisedArm.h) are no place to point at
	const bool raised = Core::UnitAnim::RaisedArm::Model(DefParams::Text(*def, "art_model"));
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
	it->second.points = MakeSkin(corners, POINTS);
	it->second.rim = MakeRim(corners);
	return it->second;
}

} // namespace KT1::FxBuild
