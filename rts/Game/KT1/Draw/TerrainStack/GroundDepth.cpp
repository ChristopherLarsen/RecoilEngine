/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "GroundDepth.h"

#include "Map/ReadMap.h"
#include "Map/SMF/IMeshDrawer.h"
#include "Map/SMF/SMFGroundDrawer.h"
#include "Rendering/DepthBufferCopy.h"
#include "Rendering/GL/SceneTarget.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

CONFIG(bool, KT1DepthRedraw).defaultValue(false).description("Draw the ground's depth a second time for ground marks and soft particles instead of copying it out of the anti-aliased window. AMD cards with 4x anti-aliasing only; elsewhere the copy stays.");

namespace KT1::GroundDepth {
namespace {

constexpr const char* NAME = "GroundDepth";
// Where in a pixel the copy looks: the card's first of four sample points, turned top to bottom as windows are.
// DESIGN: found on this driver by trying all 256 places of a pixel (QA/2026-12-30/fps-draw/gl_depth2.py)
constexpr float PLACE_X = 0.375f, PLACE_Y = 0.875f;
constexpr int SAMPLES = 4;       // DESIGN: the only setting the place is known for

// SMFVertProg's placement word for word, so that the depth is the one the ground got
constexpr const char* VERT = R"(#version 130
in vec3 vertexPos;
uniform ivec2 texSquare;
uniform vec2 specularTexGen;
uniform sampler2D heightMapTex;
const float SMF_TEXSQR_SIZE = 1024.0;
float HeightAtWorldPos(vec2 wxz) {
	const vec2 HM_TEXEL = vec2(8.0, 8.0);
	vec2 mapSizeXZ = vec2(1.0) / specularTexGen;
	wxz += -HM_TEXEL * (wxz * specularTexGen) + 0.5 * HM_TEXEL;
	vec2 uvhm = clamp(wxz, HM_TEXEL, mapSizeXZ - HM_TEXEL) * specularTexGen;
	return textureLod(heightMapTex, uvhm, 0.0).x;
}
void main() {
	vec4 wp = vec4(vertexPos, 1.0);
	wp.xz += vec2(texSquare) * SMF_TEXSQR_SIZE;
	wp.y = HeightAtWorldPos(wp.xz);
	gl_Position = gl_ModelViewProjectionMatrix * wp;
}
)";
constexpr const char* FRAG = "#version 130\nvoid main() {}\n";

Shader::IProgramObject* shader = nullptr;
bool failed = false, told = false;

bool Build() {
	if (shader != nullptr) return true;
	if (failed) return false;
	shader = shaderHandler->CreateProgramObject("[KT1]", NAME);
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(VERT, "", GL_VERTEX_SHADER));
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(FRAG, "", GL_FRAGMENT_SHADER));
	shader->BindAttribLocation("vertexPos", 0);     // DESIGN: the ground mesh's attribute, as SMFRenderState
	shader->Link();
	if (shader->IsValid()) {
		shader->Enable();
		shader->SetUniform("heightMapTex", 0);
		shader->Disable();
		return true;
	}
	LOG_L(L_WARNING, "[KT1] %s: shader: %s", NAME, shader->GetLog().c_str());
	shaderHandler->ReleaseProgramObject("[KT1]", NAME);
	shader = nullptr;
	failed = true;
	return false;
}

} // namespace

bool Draw() {
	if (!configHandler->GetBool("KT1DepthRedraw")) return false;
	const CGlobalRendering& gr = *globalRendering;
	if (!gr.haveAMD || gr.haveMesa || gr.msaaLevel != SAMPLES || sceneTarget.IsHDRActive()) return false;
	if (!GLAD_GL_ARB_viewport_array) return false;
	GLint most[2] = {0, 0};
	glGetIntegerv(GL_MAX_VIEWPORT_DIMS, most);
	if (gr.viewSizeX * 2 > most[0] || gr.viewSizeY * 2 > most[1]) return false;
	auto* ground = dynamic_cast<CSMFGroundDrawer*>(readMap->GetGroundDrawer());
	const unsigned target = depthBufferCopy->PlainTarget();
	if (ground == nullptr || !ground->DrewPlainly() || target == 0 || !Build()) return false;

	GLint texture = 0;
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	glBindFramebuffer(GL_FRAMEBUFFER, target);
	// Moved so that the middle of a pixel here is the copy's place of the same pixel in the window. Twice the size with the
	// picture at half: a viewport is cut to whole pixels, so one of the exact size, moved, loses a row at the edge.
	const float w = static_cast<float>(gr.viewSizeX), h = static_cast<float>(gr.viewSizeY);
	glViewportIndexedf(0, 0.5f - PLACE_X - w * 0.5f, 0.5f - PLACE_Y - h * 0.5f, w * 2.0f, h * 2.0f);
	GLint mode = 0;
	GLfloat projection[16];
	glGetIntegerv(GL_MATRIX_MODE, &mode);
	glGetFloatv(GL_PROJECTION_MATRIX, projection);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glScalef(0.5f, 0.5f, 1.0f);
	glMultMatrixf(projection);
	{
		using namespace GL::State;
		auto state = GL::SubState(DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_TRUE), Culling(GL_TRUE), Blending(GL_FALSE));
		glCullFace(GL_BACK);
		glClear(GL_DEPTH_BUFFER_BIT);
		glBindTexture(GL_TEXTURE_2D, readMap->GetHeightMapTexture());
		shader->Enable();
		shader->SetUniform("specularTexGen", 1.0f / (mapDims.mapx * SQUARE_SIZE), 1.0f / (mapDims.mapy * SQUARE_SIZE));
		const bool drawn = ground->GetMeshDrawer()->DrawAgain(glGetUniformLocation(shader->GetObjID(), "texSquare"));
		shader->Disable();
		if (drawn) ground->DrawBorderAgain();
		glMatrixMode(GL_PROJECTION);
		glPopMatrix();
		glMatrixMode(mode);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(gr.viewPosX, gr.viewPosY, gr.viewSizeX, gr.viewSizeY);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, texture);
		if (!drawn) return false;
	}
	if (!told) LOG("[KT1] the ground's depth is drawn again, not copied");
	told = true;
	return true;
}

void Kill() {
	if (shader != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", NAME);
	shader = nullptr;
	failed = told = false;
}

} // namespace KT1::GroundDepth
