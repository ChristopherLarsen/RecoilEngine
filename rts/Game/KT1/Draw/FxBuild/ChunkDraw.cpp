/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: draws the chunks deaths throw (Chunks.h) with the other flying models: CProjectileDrawer calls
// DrawThrownChunks in its opaque and shadow passes, with the S3O render state set. All chunks share one texture pair.

#include <algorithm>
#include <array>
#include <string>

#include "Game/KT1/Draw/FxBuild/FxBuildApi.h"
#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"
#include "Rendering/Common/ModelDrawerHelpers.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Units/UnitDrawer.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

namespace KT1::FxBuild {
namespace {

constexpr size_t FACTIONS = static_cast<size_t>(Core::Fx::Faction::Count);
constexpr char LETTERS[] = "axyz";     // DATA: in the order of Core::Fx::Faction; the last letter of a unit's name
static_assert(sizeof(LETTERS) - 1 == FACTIONS);

struct ChunkModel {
	const S3DModel* model = nullptr;
	float length = 1.0f;               // its longest side, elmos
};
std::array<std::array<ChunkModel, CHUNK_SHAPES>, FACTIONS> models;

ChunkModel LoadChunk(const std::string& name) {
	// the loader gives an empty model for a missing file and ends the game over it later (as ShotMesh.cpp)
	if (!CFileHandler::FileExists(modelLoader.FindModelPath(name), SPRING_VFS_ZIP)) return {};
	const S3DModel* m = modelLoader.LoadModel(name);
	if (m == nullptr || m->numPieces == 0) return {};
	const float3 side = m->maxs - m->mins;
	return {m, std::max({side.x, side.y, side.z, 0.1f})};     // DESIGN: never a division by nothing
}

} // namespace

void System::LoadChunkModels() {
	int missing = 0;
	for (size_t f = 0; f < FACTIONS; f++) {
		for (int32_t shape = 0; shape < CHUNK_SHAPES; shape++) {
			const std::string name = std::string("debris/") + LETTERS[f] + "_" + std::to_string(shape + 1) + ".s3o";
			models[f][shape] = LoadChunk(name);
			missing += models[f][shape].model == nullptr ? 1 : 0;
		}
	}
	if (missing > 0) LOG_L(L_WARNING, "[KT1] FxBuild: %d debris models are missing (objects3d/debris): not thrown", missing);
}

void System::DrawChunks() const {
	if (!prepared || frontend || !criteriaOn) return;
	int bound = -1, team = -1;
	for (const Chunk& k : criteria.chunks) {
		if (!k.shown || !(k.length > 0.0f)) continue;
		const ChunkModel& m = models[static_cast<size_t>(k.faction)][k.shape];
		if (m.model == nullptr || m.model->type != MODELTYPE_S3O) continue;
		if (bound != m.model->textureType) {
			bound = m.model->textureType;
			CModelDrawerHelper::BindModelTypeTexture(MODELTYPE_S3O, bound);
		}
		if (team != k.team) {
			team = k.team;
			CUnitDrawer::SetTeamColor(team);
		}
		const float scale = k.length / m.length;
		glPushMatrix();
		glTranslatef(k.pos.x, k.pos.y, k.pos.z);
		glRotatef(k.angle, k.axis.x, k.axis.y, k.axis.z);
		glScalef(scale, scale, scale);
		m.model->DrawStatic();
		glPopMatrix();
	}
	if (bound != -1) CModelDrawerHelper::UnbindModelTypeTexture(MODELTYPE_S3O);
}

void DrawThrownChunks() {
	if (const System* s = System::Running()) s->DrawChunks();
}

} // namespace KT1::FxBuild
