/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the GL half of the ground quads (FxRender.h; LUA-FREE D15; replaces Ground.New, Draw and Delete of
// LuaUI/fx/gl4_ground.lua). One instanced draw of a grid that follows the height map in the vertex shader. A quad whose
// life is over is not drawn (the Lua drops it before its draw; here its owner may keep it until it rewrites the list).
// The shared GL half is in FxRender.cpp.

#include "Game/KT1/Draw/FxCommon/FxRender.h"

#include <algorithm>
#include <array>

#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/FxCommon/FxGroundShaders.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"
#include "Sim/Misc/GlobalConstants.h"

namespace KT1::FxDraw {
namespace {

constexpr int CELL_VERTICES = FX_QUAD_VERTICES;                        // two triangles a cell
constexpr int MESH_VERTICES = GROUND_QUAD_CELLS * GROUND_QUAD_CELLS * CELL_VERTICES;
using Mesh = std::array<float, MESH_VERTICES * 2>;                     // DESIGN: x and z of each corner

// the grid over -1 .. 1 on both axes, in the Lua's vertex order
Mesh GroundMesh() {
	Mesh mesh{};
	const float step = 2.0f / GROUND_QUAD_CELLS;   // DESIGN: the grid spans -1 to 1
	size_t at = 0;
	const auto put = [&](float x, float z) {
		mesh[at++] = x;
		mesh[at++] = z;
	};
	for (int i = 0; i < GROUND_QUAD_CELLS; i++) {
		for (int j = 0; j < GROUND_QUAD_CELLS; j++) {
			const float x0 = -1.0f + i * step, z0 = -1.0f + j * step;
			const float x1 = x0 + step, z1 = z0 + step;
			put(x0, z0), put(x1, z0), put(x1, z1);
			put(x0, z0), put(x1, z1), put(x0, z1);
		}
	}
	return mesh;
}

bool Live(const GroundQuad& q, float now) {
	const float birth = q.timing[0], life = q.timing[1];
	return !(life > 0.0f && now > birth + life);
}

// the live quads, packed to the front of the buffer a run at a time; how many
int32_t UploadLive(FxGl& gl, const std::vector<GroundQuad>& items, float now) {
	const int32_t size = static_cast<int32_t>(items.size());
	int32_t count = 0;
	gl.instances.Bind(GL_ARRAY_BUFFER);
	for (int32_t first = 0; first < size && count < gl.capacity;) {
		if (!Live(items[first], now)) {
			first++;
			continue;
		}
		int32_t end = first + 1;
		while (end < size && Live(items[end], now)) end++;
		const int32_t n = std::min(end - first, gl.capacity - count);
		gl.instances.SetBufferSubData(gl.stride * count, gl.stride * n, &items[first]);
		count += n;
		first = end;
	}
	gl.instances.Unbind();
	return count;
}

} // namespace

GroundQuadRenderer::GroundQuadRenderer() = default;
GroundQuadRenderer::~GroundQuadRenderer() = default;

bool GroundQuadRenderer::Init(const char* name, GroundLook look, int32_t max, float lift) {
	Kill();
	const bool glow = look == GroundLook::Glow;
	const bool wave = look == GroundLook::Wave;
	const char* fragment = wave ? GROUND_WAVE_FS : (glow ? GROUND_GLOW_FS : GROUND_FRAME_FS);
	gl = MakeFxGl(name, GROUND_VS, fragment, max, sizeof(GroundQuad), FX_QUAD);
	if (gl == nullptr) return false;
	gl->additive = glow;
	// the shared set-up made the corner buffer for one quad: the same buffer takes the grid instead
	const Mesh mesh = GroundMesh();
	gl->corners.Bind(GL_ARRAY_BUFFER);
	gl->corners.New(sizeof(mesh), GL_STATIC_DRAW, mesh.data());
	gl->corners.Unbind();
	// the lift never changes: set once, the program keeps it
	gl->shader->Enable();
	gl->shader->SetUniform("lift", lift);
	gl->shader->SetUniform("wave", wave ? 1 : 0);
	gl->shader->SetUniform("heightTex", 0);
	gl->shader->Disable();
	return true;
}

void GroundQuadRenderer::Draw(const InstanceList<GroundQuad>& list, const FrameFacts& facts, float now) {
	if (gl == nullptr || readMap == nullptr || list.items.empty()) return;
	const uint32_t heights = readMap->GetHeightMapTexture();
	if (heights == 0) return;
	const int32_t count = UploadLive(*gl, list.items, now);
	if (count == 0) return;
	const CameraFacts& cam = facts.Camera();
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(gl->additive ? GL_ONE : GL_SRC_ALPHA,
		gl->additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE),
		Culling(GL_FALSE));
	Shader::IProgramObject& sh = *gl->shader;
	sh.Enable();
	sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
	sh.SetUniform("mapSize", static_cast<float>(mapDims.mapx * SQUARE_SIZE), static_cast<float>(mapDims.mapy * SQUARE_SIZE));
	sh.SetUniform("now", now);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, heights);
	gl->vao.Bind();
	glDrawArraysInstanced(GL_TRIANGLES, 0, MESH_VERTICES, count);
	gl->vao.Unbind();
	glBindTexture(GL_TEXTURE_2D, 0);
	sh.Disable();
}

void GroundQuadRenderer::Kill() { KillFxGl(gl); }

} // namespace KT1::FxDraw
