/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: the world icon shaders with the minimap's projection and pixel dimensions.

#include <cstddef>

#include "MinimapPainter.h"

#include "Game/KT1/Draw/StrategicIcons/IconShaderText.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "System/Matrix44f.h"

namespace KT1::MinimapUnits {

namespace IL = Core::IconLexicon;

namespace {

constexpr const char* NAME = "MinimapUnits";

} // namespace

bool MinimapPainter::Fail(const std::string& reason) {
	why = reason;
	Kill();
	return false;
}

bool MinimapPainter::Init(const IL::IconConfig& config) {
	Kill();
	const std::string vertex = Icons::VertexSource(config);
	if (vertex.empty()) return Fail("no engine unit uniform block with drawPos");
	const std::string fragment = Icons::FragmentSource(config, "", "");
	shader = shaderHandler->CreateProgramObject("[KT1]", NAME);
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(vertex, "", GL_VERTEX_SHADER));
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(fragment, "", GL_FRAGMENT_SHADER));
	shader->Link();
	if (!shader->IsValid()) return Fail("shader: " + std::string(shader->GetLog()));
	InstanceBatch<IL::IconInstance>::Config c;
	c.name = "KT1MinimapUnits";
	c.idCapacity = config.view.max_instances;
	// DESIGN: same five vec4 attributes as the world pass.
	const std::vector<InstanceAttrib> attribs = {{1, 4, false, offsetof(IL::IconInstance, lift)},
	                                             {2, 4, false, offsetof(IL::IconInstance, shape)},
	                                             {3, 4, false, offsetof(IL::IconInstance, colour)},
	                                             {4, 4, false, offsetof(IL::IconInstance, world)},
	                                             {5, 4, false, offsetof(IL::IconInstance, angle)}};
	if (!batch.Init(c, attribs)) return Fail("no instance buffer");
	why.clear();
	return true;
}

void MinimapPainter::Kill() {
	batch.Kill();
	if (shader != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", NAME);
	shader = nullptr;
}

// KT1 hot
void MinimapPainter::Draw(const IL::MinimapState& state, const IL::MinimapView& view, bool check) {
	if (shader == nullptr) return;
	// the batch's ids are the places of the draw order, added in order and removed from the end only
	InstanceStore<IL::IconInstance>& store = batch.Instances();
	const int count = static_cast<int>(state.instances.size());
	while (store.Size() > count) store.Remove(store.Size() - 1);
	for (int place = 0; place < count; ++place) store.Set(place, state.instances[place]);
	using namespace GL::State;
	auto sub = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_FALSE),
	                        DepthMask(GL_FALSE), Culling(GL_FALSE));
	// The cache viewport clips the layer. viewSize is the displayed map rectangle in pixels, regardless of
	// the cache's sampling or the HUD layout scale.
	constexpr CMatrix44f identity;
	shader->Enable();
	shader->SetUniformMatrix4x4("camView", false, &identity.m[0]);
	shader->SetUniformMatrix4x4("camProj", false, &view.projection[0][0]);
	shader->SetUniform("viewSize", view.w, view.h);
	batch.Draw(check);
	shader->Disable();
}

} // namespace KT1::MinimapUnits
