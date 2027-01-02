/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the GL half of the teleport pad's rift (PadFxRender.h).

#include "Game/KT1/Draw/UnitFx/PadFxRender.h"

#include <algorithm>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/UnitFx/PadFxMesh.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"

namespace KT1::UnitFx {
namespace {

using namespace GL::State;

constexpr int COMPONENTS = 3;              // of a mesh vertex

void Common(Shader::IProgramObject& sh, const CameraFacts& cam) {
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("camPos", cam.pos.x, cam.pos.y, cam.pos.z);
}

} // namespace

PadRenderer::PadRenderer() = default;
PadRenderer::~PadRenderer() = default;

void PadRenderer::Draw(const std::vector<PadInstance>& ends, const PadLook& look, const FrameFacts& facts, int capacity) {
	if (ends.empty() || failed) return;
	if (cage == nullptr) {
		cage = KT1::FxDraw::MakeFxGl("UnitFx.padCage", PAD_CAGE_VS, PAD_CAGE_FS, capacity, sizeof(PadInstance), PadCageMesh(), COMPONENTS);
		pieces = KT1::FxDraw::MakeFxGl("UnitFx.padPieces", PAD_PIECES_VS, PAD_PIECES_FS, capacity, sizeof(PadInstance), PadPieceMesh(), COMPONENTS);
		failed = cage == nullptr || pieces == nullptr;      // the reason is logged
		if (failed) return Kill();
	}
	const int32_t n = std::min(static_cast<int32_t>(ends.size()), cage->capacity);
	const CameraFacts& cam = facts.Camera();
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE));
	KT1::FxDraw::UploadFx(*cage, ends.data(), 0, n);
	cage->shader->Enable();
	Common(*cage->shader, cam);
	KT1::FxDraw::DrawFx(*cage, n);
	cage->shader->Disable();
	KT1::FxDraw::UploadFx(*pieces, ends.data(), 0, n);
	pieces->shader->Enable();
	Common(*pieces->shader, cam);
	pieces->shader->SetUniform("camRight", cam.right.x, cam.right.y, cam.right.z);
	pieces->shader->SetUniform("camUp", cam.up.x, cam.up.y, cam.up.z);
	pieces->shader->SetUniform("counts", static_cast<float>(PAD_FILAMENTS), static_cast<float>(PAD_ARCS),
		static_cast<float>(PAD_SPARKS), static_cast<float>(PAD_PULL));
	pieces->shader->SetUniform("bends", static_cast<float>(PAD_BENDS));
	pieces->shader->SetUniform("slitHeight", look.slit_height);
	pieces->shader->SetUniform("slit", look.slit_width, look.slit_vary, look.slit_rough, look.slit_opacity);
	KT1::FxDraw::DrawFx(*pieces, n);
	pieces->shader->Disable();
}

void PadRenderer::Kill() {
	KT1::FxDraw::KillFxGl(cage);
	KT1::FxDraw::KillFxGl(pieces);
}

} // namespace KT1::UnitFx
