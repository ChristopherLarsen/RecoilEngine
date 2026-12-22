/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "Game/KT1/Draw/ShotFollower/ShotMesh.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/ShotFollower/ShotMesh.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"
#include "System/StringUtil.h"

namespace KT1::ShotFollower::Mesh {
namespace {
	struct Row {
		S3DModel* model = nullptr;
		Core::ShotFollower::MeshLook look;
	};
	std::vector<Row> rows;   // by weapon def id
	std::set<std::string> reported;   // files already reported missing
	const Row* RowOf(int id) {
		if (id < 0 || static_cast<size_t>(id) >= rows.size() || rows[id].model == nullptr) return nullptr;
		return &rows[id];
	}
}

void Clear() { rows.clear(); bound.clear(); }

bool Bind(int weaponDefId, const std::string& model, float scale, float cutoff, float minPx, float maxGrow) {
	if (weaponDefId < 0 || model.empty()) return false;
	// the loader never fails: it gives an empty model for a missing file (an invisible shot) and ends the game over it later
	const std::string name = StringToLower(model);
	const bool found = CFileHandler::FileExists(modelLoader.FindModelPath(name), SPRING_VFS_ZIP);
	S3DModel* m = found ? modelLoader.LoadModel(name) : nullptr;
	if (m == nullptr || m->numPieces == 0) {
		if (Core::ShotFollower::FirstReport(reported, name))
			LOG_L(L_WARNING, "[KT1] ShotFollower: projectile mesh %s is missing; the slug stays", name.c_str());
		return false;
	}
	if (static_cast<size_t>(weaponDefId) >= rows.size()) rows.resize(static_cast<size_t>(weaponDefId) + 1);
	const float3 size = m->maxs - m->mins;
	rows[weaponDefId] = {m, {scale, cutoff, std::max({size.x, size.y, size.z}), minPx, maxGrow}};
	if (static_cast<size_t>(weaponDefId) >= bound.size()) bound.resize(static_cast<size_t>(weaponDefId) + 1, false);
	bound[weaponDefId] = true;
	return true;
}

S3DModel* ModelOf(int weaponDefId) {
	const Row* r = RowOf(weaponDefId);
	return r != nullptr ? r->model : nullptr;
}

float ScaleAt(int weaponDefId, float depth, float refPixel) {
	const Row* r = RowOf(weaponDefId);
	return r != nullptr ? Core::ShotFollower::MeshScaleAt(r->look, depth, refPixel) : 0.0f;
}
}
