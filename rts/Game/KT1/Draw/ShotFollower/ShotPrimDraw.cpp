/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// ShotFollower's textureless, depth-writing primitive bodies.

#include "Game/KT1/Draw/ShotFollower/ShotPrim.h"

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"

namespace KT1::ShotFollower {
namespace {

constexpr const char* NAME = "ShotFollower.prim";

constexpr const char* VERTEX = R"(#version 330
layout(location = 0) in vec4 shape;
layout(location = 1) in vec4 centreLength;
layout(location = 2) in vec4 directionRadius;
layout(location = 3) in vec4 colour;
uniform mat4 viewProj;
out vec3 vColour;

void main() {
	vec3 dir = directionRadius.xyz;
	vec3 up = abs(dir.y) > 0.95 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
	vec3 side = normalize(cross(dir, up));
	vec3 across = cross(side, dir);
	vec3 world = centreLength.xyz + dir * (shape.z * centreLength.w)
		+ (side * shape.x + across * shape.y) * directionRadius.w;
	vColour = colour.rgb * shape.w;
	gl_Position = viewProj * vec4(world, 1.0);
}
)";

constexpr const char* FRAGMENT = R"(#version 330
in vec3 vColour;
out vec4 frag;

void main() {
	frag = vec4(vColour, 1.0);
}
)";

} // namespace

PrimRenderer::PrimRenderer() = default;
PrimRenderer::~PrimRenderer() = default;

bool PrimRenderer::Init(int32_t capacity) {
	Kill();
	if (capacity <= 0 || !VAO::IsSupported() || !VBO::IsSupported(GL_ARRAY_BUFFER)) return false;
	const PrimMesh mesh = MakePrimMesh();
	gl = FxDraw::MakeFxGl(NAME, VERTEX, FRAGMENT, capacity, sizeof(PrimInstance), mesh, PRIM_VERTEX_FLOATS);
	if (gl == nullptr) return false;
	if (gl->vao.GetIdRaw() != 0 && gl->corners.IsSupported() && gl->corners.GetIdRaw() != 0
		&& gl->instances.IsSupported() && gl->instances.GetIdRaw() != 0) {
		return true;
	}
	Kill();
	return false;
}

void PrimRenderer::Kill() { FxDraw::KillFxGl(gl); }

int32_t PrimRenderer::Draw(std::span<const PrimInstance> instances, const FrameFacts& facts) {
	if (gl == nullptr || instances.empty()) return 0;
	const int32_t count = std::min(static_cast<int32_t>(instances.size()), gl->capacity);
	FxDraw::UploadFx(*gl, instances.data(), 0, count);
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA),
		DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_TRUE), Culling(GL_FALSE));
	gl->shader->Enable();
	gl->shader->SetUniformMatrix4x4("viewProj", false, &facts.Camera().viewProj.m[0]);
	FxDraw::DrawFx(*gl, count);
	gl->shader->Disable();
	return count;
}

} // namespace KT1::ShotFollower
