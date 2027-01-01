/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the models of the silo rules' missiles and interceptors. They are no engine projectiles, so CProjectileDrawer
// has nothing of theirs to draw: it calls DrawMissileModels in its opaque and shadow passes, with the S3O render state set.
// Which launcher flies which model: the baked table gamedata/fx_largelook, "missiles" (LargeLook.h).

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/FxFields/FxFieldsApi.h"
#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Game/KT1/Host/FarShots.h"
#include "Rendering/Common/ModelDrawerHelpers.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Units/UnitDrawer.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"
#include "System/Matrix44f.h"
#include "System/StringUtil.h"

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::FxFields {
namespace {

const StrategicRule* running = nullptr;

Vec3 Way(const Vec3& from, const Vec3& to, const Vec3& standing = Vec3{0.0f, 1.0f, 0.0f}) {
	const Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
	const float n = std::hypot(d.x, d.y, d.z);
	if (n < 1e-3f) return standing;   // DESIGN: it stands: straight up, or along its tube
	return {d.x / n, d.y / n, d.z / n};
}

} // namespace

void StrategicRule::LoadModels() {
	models.clear();
	for (const auto& [key, look]: large.missiles) {
		if (look.model.empty() || models.contains(look.model)) continue;   // empty: effects of its own, no model
		const std::string name = StringToLower(look.model);
		// the loader gives an empty model for a missing file and ends the game over it later (as ShotMesh.cpp)
		const bool found = CFileHandler::FileExists(modelLoader.FindModelPath(name), SPRING_VFS_ZIP);
		const S3DModel* m = found ? modelLoader.LoadModel(name) : nullptr;
		if (m != nullptr && (m->numPieces == 0 || m->type != MODELTYPE_S3O)) m = nullptr;
		if (m == nullptr) LOG_L(L_WARNING, "[KT1] StrategicFx: missile model %s is missing: its flight stays without one", name.c_str());
		models[look.model] = m;
	}
	running = this;
}

void StrategicRule::DropModels() {
	models.clear();
	if (running == this) running = nullptr;
}

MissileModel StrategicRule::ModelOf(MissileKind kind, const std::string& launcher) const {
	const MissileLook* l = large.MissileOf(kind, launcher);
	if (l == nullptr) return {};
	const auto at = models.find(l->model);
	if (at == models.end() || at->second == nullptr) return {};
	return {at->second, l->scale, l->cutoff};
}

bool StrategicRule::StrategicPose(const Strategic& m, Vec3& at, Vec3& dir) const {
	if (!m.hasPos) return false;
	const float step = Core::Rate::StepSeconds();
	const FlightPoint p = MissileAt(look, m.ev, m.plan, now, Ground());
	if (p.phase == FlightPhase::None) return false;
	const FlightPoint b = MissileAt(look, m.ev, m.plan, now - step, Ground());
	at = p.pos;
	dir = b.phase == FlightPhase::None ? Vec3{0.0f, 1.0f, 0.0f} : Way(b.pos, p.pos);   // DESIGN: it leaves straight up
	return true;
}

void StrategicRule::DrawModels() const {
	if (!prepared || view == nullptr || facts == nullptr || KT1::FarShots::On()) return;   // far out: signs
	int bound = -1;
	const auto draw = [&](const MissileModel& k, const Vec3& at, const Vec3& dir, int team) {
		if (k.model == nullptr || !Within(at, k.cutoff)) return;
		if (bound != k.model->textureType) {
			bound = k.model->textureType;
			CModelDrawerHelper::BindModelTypeTexture(MODELTYPE_S3O, bound);
		}
		CUnitDrawer::SetTeamColor(team);
		// as CProjectile::GetTransformMatrix: the model's length is its z axis
		const float3 z(dir.x, dir.y, dir.z);
		float3 x(1.0f, 0.0f, 0.0f);
		if (std::fabs(z.y) < 0.95f) {
			x = z.cross(UpVector);
			x.SafeANormalize();
		}
		glPushMatrix();
		glMultMatrixf(CMatrix44f(float3(at.x, at.y, at.z), -x, x.cross(z), z));
		glScalef(k.scale, k.scale, k.scale);
		k.model->DrawStatic();
		glPopMatrix();
	};
	const int ally = view->Viewer().allyTeam;
	for (const auto& [id, m]: missiles) {
		Vec3 at, dir;
		if (m.model.model == nullptr || !StrategicPose(m, at, dir)) continue;
		if (ally != m.ev.allyTeam && !SeesPos(at.x, at.z, false)) continue;
		draw(m.model, at, dir, m.ev.team);
	}
	for (const auto& [id, i]: interceptors) {
		if (i.model.model == nullptr || !i.hasPos) continue;
		if (ally != i.ev.defenceAlly && !SeesPos(i.pos.x, i.pos.z, false)) continue;
		draw(i.model, i.pos, Way(i.before, i.pos, i.way), i.ev.team);
	}
	for (const auto& [id, m]: tacticals) {
		if (m.model.model == nullptr || !TacticalShown(m)) continue;
		const Vec3 b = m.hasBefore ? m.before : m.vis;
		const float f = facts->StepFraction();
		draw(m.model, {m.vis.x + (m.vis.x - b.x) * f, m.vis.y + (m.vis.y - b.y) * f, m.vis.z + (m.vis.z - b.z) * f}, Way(b, m.vis), m.team);
	}
	if (bound != -1) CModelDrawerHelper::UnbindModelTypeTexture(MODELTYPE_S3O);
}

void StrategicRule::FarMissiles(std::vector<FarMissile>& out) const {
	if (!prepared || view == nullptr || facts == nullptr) return;
	const int ally = view->Viewer().allyTeam;   // who sees them: as DrawModels
	for (const auto& [id, m]: missiles) {
		Vec3 at, dir;
		if (!StrategicPose(m, at, dir) || (ally != m.ev.allyTeam && !SeesPos(at.x, at.z, false))) continue;
		out.push_back({{at.x, at.y, at.z}, {dir.x, dir.y, dir.z}, false});
	}
	for (const auto& [id, i]: interceptors) {
		if (!i.hasPos || (ally != i.ev.defenceAlly && !SeesPos(i.pos.x, i.pos.z, false))) continue;
		const Vec3 dir = Way(i.before, i.pos, i.way);
		out.push_back({{i.pos.x, i.pos.y, i.pos.z}, {dir.x, dir.y, dir.z}, true});
	}
}

void FarMissiles(std::vector<FarMissile>& out) {
	out.clear();
	if (running != nullptr && running->Active()) running->FarMissiles(out);
}

void DrawMissileModels() {
	if (running != nullptr && running->Active()) running->DrawModels();
}

} // namespace KT1::FxFields
