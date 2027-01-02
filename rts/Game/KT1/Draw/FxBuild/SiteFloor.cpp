/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: SiteFloor.h: which grounds a frame has, and the GL half.

#include "Game/KT1/Draw/FxBuild/SiteFloor.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"
#include "Game/KT1/Draw/FxBuild/SiteFloorShaders.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/UnitMaterial/BlockMesh.h"
#include "Game/KT1/Draw/UnitMaterial/UnitArtShade.h"
#include "Map/ReadMap.h"
#include "Rendering/DepthBufferCopy.h"
#include "Rendering/GL/SceneTarget.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Shaders/Shader.h"
#include "Sim/Misc/GlobalConstants.h"

namespace KT1::FxBuild {
namespace {

namespace Fx = KT1::Core::Fx;
using Core::UnitMaterial::BuildLook;

// a grid over -1 .. 1 on both axes: x and z of each corner
std::vector<float> Grid() {
	constexpr int CELLS = 12;                 // DESIGN: the ground under a site is nearly flat
	constexpr float STEP = 2.0f / CELLS;      // DESIGN: -1 to 1
	std::vector<float> mesh;
	for (int i = 0; i < CELLS * CELLS; ++i) {
		const float x = -1.0f + static_cast<float>(i % CELLS) * STEP, z = -1.0f + static_cast<float>(i / CELLS) * STEP;
		for (const float v : {x, z, x + STEP, z, x + STEP, z + STEP, x, z, x + STEP, z + STEP, x, z + STEP}) mesh.push_back(v);
	}
	return mesh;
}

} // namespace

SiteFloorRenderer::SiteFloorRenderer() = default;
SiteFloorRenderer::~SiteFloorRenderer() = default;

bool SiteFloorRenderer::Init() {
	Kill();
	gl = KT1::FxDraw::MakeFxGl("FxBuild.floors", SITE_FLOOR_VS, SITE_FLOOR_FS, MAX, sizeof(SiteFloor), Grid());
	if (gl == nullptr) return false;
	gl->shader->Enable();
	gl->shader->SetUniform("heightTex", 0);
	gl->shader->SetUniform("groundDepth", 1);
	gl->shader->Disable();
	return true;
}

void SiteFloorRenderer::Draw(std::span<const SiteFloor> floors, const FrameFacts& facts, float now) {
	if (gl == nullptr || readMap == nullptr || floors.empty()) return;
	const uint32_t heights = readMap->GetHeightMapTexture();
	if (heights == 0) return;
	const int32_t count = std::min(static_cast<int32_t>(floors.size()), gl->capacity);
	KT1::FxDraw::UploadFx(*gl, floors.data(), 0, count);
	const CameraFacts& cam = facts.Camera();
	using namespace GL::State;
	// the pattern gives its light and how much of the ground it hides
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE), PolygonOffsetFill(GL_TRUE));
	glPolygonOffset(-2.0f, -2.0f);            // DESIGN: over the ground and the plate on it
	Shader::IProgramObject& sh = *gl->shader;
	sh.Enable();
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("mapSize", static_cast<float>(mapDims.mapx * SQUARE_SIZE), static_cast<float>(mapDims.mapy * SQUARE_SIZE));
	sh.SetUniform("now", now);
	// DESIGN: a hundredth of the way: covers 99 of 100 places from 650 elmos off on five of our maps (QA 2027-01-01, FOR-1298.md)
	sh.SetUniform("eye", cam.pos.x, cam.pos.y, cam.pos.z, 0.01f);
	const bool ground = depthBufferCopy != nullptr && depthBufferCopy->IsValid(false);   // the soft particles' copy
	const auto view = sceneTarget.DrawRect();
	sh.SetUniform("window", static_cast<float>(view[0]), static_cast<float>(view[1]),
		globalRendering->supportClipSpaceControl ? 1.0f : 0.5f, ground ? 1.0f : 0.0f);   // DESIGN: clip depth 0..1 or -1..1
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, ground ? depthBufferCopy->GetDepthBufferTexture(false) : 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, heights);
	gl->vao.Bind();
	glDrawArraysInstanced(GL_TRIANGLES, 0, gl->vertices, count);
	gl->vao.Unbind();
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, 0);
	sh.Disable();
	glPolygonOffset(0.0f, 0.0f);
}

void SiteFloorRenderer::Kill() { KT1::FxDraw::KillFxGl(gl); }

// the ground of a site whose race has its own look, and its embers while it is worked at
void System::GatherFloor(const UnitView& u, const Fx::UnitDefFx& def, const Fx::UnitFxSample& s) {
	const BuildLook look = UnitArtShade::BuildLookOfDef(u.defId);
	if (look == BuildLook::Scaffold || floors.size() >= static_cast<size_t>(SiteFloorRenderer::MAX)) return;
	if (look == BuildLook::Blocks || look == BuildLook::Frame) BlockMesh::Want(u.defId);
	const Rim& rim = SkinOf(u.defId).rim;
	if (rim.reach.empty()) return;
	const FrameIn& frame = frames.back();
	const bool round = def.speed > 0.0f;      // a unit in a factory: the pool alone, turned as it stands
	if (round && look == BuildLook::Frame) return;   // girders stand on the pad as it is
	SiteFloor f;
	f.x = u.drawPos.x, f.z = u.drawPos.z;
	f.y = u.drawPos.y + Core::UnitMaterial::FireOver(u.drawPos.y, rim.top);
	f.tall = rim.top, f.built = s.build, f.look = static_cast<float>(look);
	f.halfX = round ? rim.halfX * 1.15f : static_cast<float>(frame.xsize) * BeamShape::ELMOS_PER_HALF_SQUARE;   // DESIGN
	f.halfZ = round ? rim.halfZ * 1.15f : static_cast<float>(frame.zsize) * BeamShape::ELMOS_PER_HALF_SQUARE;   // DESIGN
	if (!(f.halfX > 0.0f) || !(f.halfZ > 0.0f)) return;
	if (round) f.sin = u.axisZ.x, f.cos = u.axisZ.z, f.round = 1.0f;
	f.seed = static_cast<float>(frame.unit % 61) * 1.37f;   // DESIGN: no two sites alike
	std::copy_n(config.beams.cut.rgb[static_cast<int>(def.faction)], 3, f.rgb);   // DESIGN: red, green, blue
	f.race = static_cast<float>(def.faction);
	floors.push_back(f);
	if (look == BuildLook::Frame || !frame.worked || round || s.build <= 0.02f || s.build >= 0.95f) return;   // DESIGN
	EmberSite site{frame.unit, {f.x, f.y, f.z}, f.halfX, f.halfZ, f.tall, std::sqrt(frame.dist), def.faction};
	if (look == BuildLook::Pour) {            // from the glowing edge, as far out as the model reaches
		site.at.y += f.tall * std::max(Core::UnitMaterial::PourEdge(s.build), 0.0f);
		site.halfX = 0.7f * rim.halfX, site.halfZ = 0.7f * rim.halfZ;   // DESIGN: a round or stepped top is narrower
		if ((s.facing & 1) != 0) std::swap(site.halfX, site.halfZ);
	}
	embers.push_back(site);
}

} // namespace KT1::FxBuild
