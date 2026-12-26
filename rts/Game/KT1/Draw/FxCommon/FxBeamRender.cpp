/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the GL half of the beams (FxRender.h; LUA-FREE D15; replaces Beams.New, Draw and Delete of
// LuaRules/cfx_beams_gl4.lua). One instanced draw, added to what is there; the list is rewritten by its owner, so all of it
// is uploaded each draw. The shared GL half is in FxRender.cpp.

#include "Game/KT1/Draw/FxCommon/FxRender.h"

#include <algorithm>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxBeamShaders.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Textures/NamedTextures.h"

namespace KT1::FxDraw {

BeamRenderer::BeamRenderer() = default;
BeamRenderer::~BeamRenderer() = default;

bool BeamRenderer::Init(const char* name, int32_t max) {
	Kill();
	gl = MakeFxGl(name, BEAM_VS, BEAM_FS, max, sizeof(BeamInstance), FX_STRIP);
	if (gl == nullptr) return false;
	gl->additive = true;
	textures = {};
	gl->shader->Enable();
	for (int i = 0; i < TEXTURES; ++i)
		gl->shader->SetUniform(("tex" + std::to_string(i)).c_str(), i);
	gl->shader->Disable();
	return true;
}

bool BeamRenderer::SetTextures(const std::array<std::string, TEXTURES>& paths) {
	textures = {};
	if (gl == nullptr) return false;
	for (const std::string& path : paths)
		if (path.empty() || !FxTextureReady("FxBuild.beams", path)) return false;
	textures = paths;
	return true;
}

void BeamRenderer::Draw(const InstanceList<BeamInstance>& list, const FrameFacts& facts, float now) {
	const int32_t count = gl == nullptr ? 0 : std::min(static_cast<int32_t>(list.items.size()), gl->capacity);
	if (count == 0) return;
	UploadFx(*gl, list.items.data(), 0, count);
	const CameraFacts& cam = facts.Camera();
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL),
		DepthMask(GL_FALSE), Culling(GL_FALSE));
	Shader::IProgramObject& sh = *gl->shader;
	sh.Enable();
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("camPos", cam.pos.x, cam.pos.y, cam.pos.z);
	sh.SetUniform("now", now);
	sh.SetUniform("camRight", cam.right.x, cam.right.y, cam.right.z);
	sh.SetUniform("camUp", cam.up.x, cam.up.y, cam.up.z);
	for (int i = 0; i < TEXTURES; ++i) {
		if (textures[i].empty()) continue;
		glActiveTexture(GL_TEXTURE0 + i);
		CNamedTextures::Bind(textures[i]);
	}
	DrawFx(*gl, count);
	for (int i = TEXTURES - 1; i >= 0; --i) {
		if (textures[i].empty()) continue;
		glActiveTexture(GL_TEXTURE0 + i);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glActiveTexture(GL_TEXTURE0);
	sh.Disable();
}

void BeamRenderer::Kill() { KillFxGl(gl); }

} // namespace KT1::FxDraw
