/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "Game/KT1/Draw/ShotFollower/ShotMesh.h"

#include <vector>

#include "Game/KT1/Core/ShotFollower/ShotMesh.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "System/Log/ILog.h"

namespace KT1::ShotFollower::Mesh {
namespace {
	struct Row {
		S3DModel* model = nullptr;
		Core::ShotFollower::MeshLook look;
	};
	std::vector<Row> rows;   // by weapon def id
	const Row* RowOf(int id) {
		if (id < 0 || static_cast<size_t>(id) >= rows.size() || rows[id].model == nullptr) return nullptr;
		return &rows[id];
	}
}

void Clear() { rows.clear(); bound.clear(); }

bool Bind(int weaponDefId, const std::string& model, float scale, float cutoff) {
	if (weaponDefId < 0 || model.empty()) return false;
	S3DModel* m = modelLoader.LoadModel(model);
	if (m == nullptr || m->numPieces == 0) {
		LOG_L(L_WARNING, "[KT1] ShotFollower: projectile mesh %s did not load; the slug stays", model.c_str());
		return false;
	}
	if (static_cast<size_t>(weaponDefId) >= rows.size()) rows.resize(static_cast<size_t>(weaponDefId) + 1);
	rows[weaponDefId] = {m, {scale, cutoff}};
	if (static_cast<size_t>(weaponDefId) >= bound.size()) bound.resize(static_cast<size_t>(weaponDefId) + 1, false);
	bound[weaponDefId] = true;
	return true;
}

S3DModel* ModelOf(int weaponDefId) {
	const Row* r = RowOf(weaponDefId);
	return r != nullptr ? r->model : nullptr;
}

float ScaleAt(int weaponDefId, float depth) {
	const Row* r = RowOf(weaponDefId);
	return r != nullptr ? Core::ShotFollower::MeshScaleAt(r->look, depth) : 0.0f;
}
}
