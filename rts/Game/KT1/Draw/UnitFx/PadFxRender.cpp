/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the GL half of the teleport pad's whirlwind (PadFxRender.h).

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

void PadRenderer::Draw(const std::vector<PadInstance>& ends, const FrameFacts& facts, int capacity) {
	if (ends.empty() || failed) return;
	if (funnel == nullptr) {
		funnel = KT1::FxDraw::MakeFxGl("UnitFx.padFunnel", PAD_FUNNEL_VS, PAD_FUNNEL_FS, capacity, sizeof(PadInstance), PadFunnelMesh(), COMPONENTS);
		pieces = KT1::FxDraw::MakeFxGl("UnitFx.padPieces", PAD_PIECES_VS, PAD_PIECES_FS, capacity, sizeof(PadInstance), PadPieceMesh(), COMPONENTS);
		failed = funnel == nullptr || pieces == nullptr;      // the reason is logged
		if (failed) return Kill();
	}
	const int32_t n = std::min(static_cast<int32_t>(ends.size()), funnel->capacity);
	const CameraFacts& cam = facts.Camera();
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE),
		DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE));
	KT1::FxDraw::UploadFx(*funnel, ends.data(), 0, n);
	funnel->shader->Enable();
	Common(*funnel->shader, cam);
	KT1::FxDraw::DrawFx(*funnel, n);
	funnel->shader->Disable();
	KT1::FxDraw::UploadFx(*pieces, ends.data(), 0, n);
	pieces->shader->Enable();
	Common(*pieces->shader, cam);
	pieces->shader->SetUniform("camRight", cam.right.x, cam.right.y, cam.right.z);
	pieces->shader->SetUniform("camUp", cam.up.x, cam.up.y, cam.up.z);
	pieces->shader->SetUniform("counts", static_cast<float>(PAD_DUST), static_cast<float>(PAD_WISPS), static_cast<float>(PAD_SPARKS),
		static_cast<float>(PAD_PULL));
	KT1::FxDraw::DrawFx(*pieces, n);
	pieces->shader->Disable();
}

void PadRenderer::Kill() {
	KT1::FxDraw::KillFxGl(funnel);
	KT1::FxDraw::KillFxGl(pieces);
}

} // namespace KT1::UnitFx
