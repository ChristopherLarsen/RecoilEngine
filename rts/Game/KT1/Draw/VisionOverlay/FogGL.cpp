/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: FogGL.h. The shaders are gfx_vision.lua's (its engine fog path).

#include "FogGL.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string_view>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/UnitMaterial/ArtTable.h"
#include "Game/KT1/Draw/StrategicIcons/IconShaderText.h"
#include "Game/KT1/Draw/UnitMaterial/NormalTexture.h"
#include "Game/KT1/Draw/WorldLooks/FactionTeamColor.h"
#include "Game/KT1/Host/DrawShape.h"
#include "Lua/LuaOpenGLUtils.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/SkyLight.h"
#include "Rendering/Env/SunLighting.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/ShadowHandler.h"
#include "Rendering/Textures/NamedTextures.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

namespace KT1::VisionFog {
namespace {

constexpr const char* CIRCLE = "VisionFogMinimapCircle";
constexpr const char* TINT = "VisionFogMinimap";
constexpr const char* BLACK = "VisionFogVoid";
constexpr const char* GHOST = "VisionFogGhost";
constexpr float TEXEL = 8.0f;           // DESIGN: elmos one mask texel covers (the distance is linear: bilinear stays exact)
constexpr float MARGIN = 96.0f;         // DESIGN: elmos of falloff outside a circle kept in the mask
constexpr float FAR_OUTSIDE = 4.0f;     // DESIGN: margins below the edge the empty mask holds
constexpr int MINIMAP = 512;            // DESIGN: texels across the minimap's circle mask
constexpr float RADIUS_SCALE = 4096.0f; // DESIGN: a radius in a colour channel
constexpr float TWO = 2.0f;             // DESIGN: unit square to clip space; texels of spare round a circle

constexpr const char* MASK_VS = R"(#version 430
layout (location = 0) in vec2 corner;    // -1..1
layout (location = 1) in vec4 rect;      // radius, uniform slot, fallback x/z
@UNITS@
uniform vec2 mapInv;
uniform float margin;
out vec2 wp;
flat out vec3 circ;
void main() {
	float r = rect.x;
	if (r <= 0.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); wp = vec2(0.0); circ = vec3(0.0); return; }
	vec2 c = rect.y > 0.0 ? uni[uint(rect.y + 0.5)].drawPos.xz : rect.zw;
	vec2 w = c + corner * (r + margin);
	wp = w;
	circ = vec3(c, r);
	gl_Position = vec4(w * mapInv * 2.0 - 1.0, 0.0, 1.0);
}
)";
constexpr const char* MASK_FS = R"(#version 430
in vec2 wp;
flat in vec3 circ;
out vec4 frag;
void main() {
	float v = circ.z - length(wp - circ.xy);
	frag = vec4(v, v, v, 1.0);
}
)";
constexpr const char* CIRCLE_FS = R"(
uniform float texel;
void main() {
	float dist = length(gl_TexCoord[0].st);
	float cov = clamp(0.5 + (gl_Color.r * 4096.0 - dist) / texel, 0.0, 1.0);
	gl_FragColor = vec4(cov, cov, cov, 1.0);
}
)";
constexpr const char* TINT_FS = R"(
uniform sampler2D maskTex;
uniform vec3 outC;
void main() {
	float m = texture2D(maskTex, gl_TexCoord[0].st).r;
	gl_FragColor = vec4(mix(outC, vec3(1.0), m), 1.0);
}
)";
// multiplied into the frame: the sky's pixels below the horizon are the area off the map
constexpr const char* VOID_FS = R"(
uniform sampler2D depthTex;
uniform mat4 projInv;
uniform mat4 viewInv;
void main() {
	vec2 uv = gl_TexCoord[0].st;
	if (texture2D(depthTex, uv).r < 0.99999) { gl_FragColor = vec4(1.0); return; }
	vec4 v = projInv * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
	float y = (viewInv * vec4(v.xyz / v.w, 1.0)).y;
	gl_FragColor = y < viewInv[3].y ? vec4(0.0, 0.0, 0.0, 1.0) : vec4(1.0);
}
)";

std::string ReadFile(const char* path) {
	CFileHandler file(path, SPRING_VFS_ZIP);
	std::string text;
	if (file.FileExists()) file.LoadStringData(text);
	return text;
}

std::string Vec3(const char* name, const float4& c) {
	char line[128];   // DESIGN: longer than the three numbers
	std::snprintf(line, sizeof(line), "#define %s vec3(%.4f, %.4f, %.4f)\n", name, c.x, c.y, c.z);
	return line;
}

// what the live unit shader is compiled with (gfx_unit_shader.lua)
std::string ArtDefines(bool shadows) {
	float env = 1.0f;   // DESIGN: art_env's default
	const auto& options = CGameSetup::GetModOptions();
	if (const auto it = options.find("art_env"); it != options.end() && !it->second.empty()) env = std::strtof(it->second.c_str(), nullptr);
	char tail[256];     // DESIGN: longer than the lines
	std::snprintf(tail, sizeof(tail), "#define SHADOW_DENSITY %.4f\n#define EMISSIVE_GAIN 2.0\n#define ENV_AMOUNT %.3f\n#define DEBUG_MODE 0\n",
		sunLighting->modelShadowDensity, env);
	return std::string("#version 120\n#define USE_SHADOWS ") + (shadows ? "1\n" : "0\n") + Vec3("SUN_AMBIENT", sunLighting->modelAmbientColor)
		+ Vec3("SUN_DIFFUSE", sunLighting->modelDiffuseColor) + Vec3("SUN_SPECULAR", sunLighting->modelSpecularColor) + tail;
}

void Bind(int unit, const std::string& image) {
	LuaMatTexture texture;
	if (!LuaOpenGLUtils::ParseTextureImage(nullptr, texture, image)) return;
	glActiveTexture(GL_TEXTURE0 + unit);
	texture.Bind();
	glActiveTexture(GL_TEXTURE0);
}

} // namespace

bool Renderer::Init(float mapX, float mapZ, int unitCapacity) {
	Kill();
	mapW = mapX;
	mapH = mapZ;
	const std::string units = Icons::UnitBlock();
	if (units.empty()) {
		LOG_L(L_WARNING, "[VISION] native fog off: no engine unit uniform block with drawPos");
		return false;
	}
	std::string vertex = MASK_VS;
	Icons::Replace(vertex, "@UNITS@", units);
	const bool target = world.Make(static_cast<int>(std::ceil(mapX / TEXEL)), static_cast<int>(std::ceil(mapZ / TEXEL)), GL_R16F, true);
	if (target) mask = FxDraw::MakeFxGl("VisionFogMask", vertex.c_str(), MASK_FS, std::max(1, unitCapacity), sizeof(Lit), FxDraw::FX_QUAD);
	if (mask == nullptr) {
		LOG_L(L_WARNING, "[VISION] native fog off: no float mask texture or shader");
		world.Kill();
		return false;
	}
	circle = DrawGl::Program(CIRCLE, "", CIRCLE_FS);
	tint = DrawGl::Program(TINT, "", TINT_FS);
	mini.Make(MINIMAP, MINIMAP, GL_RGBA8, true);
	return true;
}

void Renderer::Kill() {
	FxDraw::KillFxGl(mask);
	for (DrawTarget* t: {&world, &mini, &flat}) t->Kill();
	DrawGl::Release(CIRCLE, circle);
	DrawGl::Release(TINT, tint);
	DrawGl::Release(BLACK, voidBlack);
	DrawGl::Release(GHOST, ghost);
	if (depth != 0) glDeleteTextures(1, &depth);
	depth = 0;
	depthW = depthH = 0;
	ghostTried = voidTried = false;
	normals.clear();
}

void Renderer::Upload(const std::vector<Lit>& lit) { FxDraw::UploadFx(*mask, lit.data(), 0, static_cast<int32_t>(lit.size())); }

void Renderer::PaintMask(int count) {
	world.Begin();
	glClearColor(-MARGIN * FAR_OUTSIDE, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE);
	glBlendEquation(GL_MAX);
	mask->shader->Enable();
	mask->shader->SetUniform("mapInv", 1.0f / mapW, 1.0f / mapH);
	mask->shader->SetUniform("margin", MARGIN);
	FxDraw::DrawFx(*mask, count);
	mask->shader->Disable();
	glBlendEquation(GL_FUNC_ADD);
	world.End();
}

void Renderer::PaintMinimap(const std::vector<Source>& circles, float softElmos) {
	if (circle == nullptr || !mini.Valid()) return;
	mini.Begin();
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glTranslatef(-1.0f, -1.0f, 0.0f);
	glScalef(TWO / mapW, TWO / mapH, 1.0f);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE);
	glBlendEquation(GL_MAX);
	circle->Enable();
	circle->SetUniform("texel", softElmos);
	const float spare = TWO * std::max(mapW, mapH) / MINIMAP;
	glBegin(GL_QUADS);
	for (const Source& c: circles) {
		const float h = c.radius + spare;
		glColor4f(c.radius / RADIUS_SCALE, 0.0f, 0.0f, 1.0f);
		glTexCoord2f(-h, -h); glVertex2f(c.x - h, c.z - h);
		glTexCoord2f(h, -h);  glVertex2f(c.x + h, c.z - h);
		glTexCoord2f(h, h);   glVertex2f(c.x + h, c.z + h);
		glTexCoord2f(-h, h);  glVertex2f(c.x - h, c.z + h);
	}
	glEnd();
	circle->Disable();
	glBlendEquation(GL_FUNC_ADD);
	mini.End();
}

void Renderer::DrawMinimap(float w, float h, const Tint& outside) {
	if (tint == nullptr || !mini.Valid()) return;
	glPushAttrib(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT | GL_CURRENT_BIT);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_DST_COLOR, GL_ZERO);
	tint->Enable();
	tint->SetUniform("maskTex", 0);
	tint->SetUniform("outC", outside.r, outside.g, outside.b);
	DrawGl::Texture(0, mini.Texture());
	DrawGl::TexRect(0.0f, h, w, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f);
	DrawGl::Texture(0, 0);
	tint->Disable();
	glPopAttrib();
}

// the scene's depth as drawn so far, bound on texture unit 0
void Renderer::CopyDepth(int w, int h) {
	if (depth == 0) glGenTextures(1, &depth);
	glBindTexture(GL_TEXTURE_2D, depth);
	if (w != depthW || h != depthH) {
		depthW = w;
		depthH = h;
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, globalRendering->viewPosX, globalRendering->viewPosY, w, h);
}

void Renderer::BlackOffMap() {
	if (!voidTried) {
		voidTried = true;
		voidBlack = DrawGl::Program(BLACK, "", VOID_FS);
	}
	if (voidBlack == nullptr) return;
	glActiveTexture(GL_TEXTURE0);
	CopyDepth(globalRendering->viewSizeX, globalRendering->viewSizeY);
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_DST_COLOR, GL_ZERO), DepthTest(GL_FALSE), DepthMask(GL_FALSE), Culling(GL_FALSE));
	voidBlack->Enable();
	voidBlack->SetUniform("depthTex", 0);
	voidBlack->SetUniformMatrix4x4("projInv", false, &camera->GetProjectionMatrixInverse().m[0]);
	voidBlack->SetUniformMatrix4x4("viewInv", false, &camera->GetViewMatrixInverse().m[0]);
	DrawGl::PushIdentity();
	DrawGl::TexRect(-1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
	DrawGl::PopIdentity();
	voidBlack->Disable();
	glBindTexture(GL_TEXTURE_2D, 0);
}

// the live units' shader (shaders/art_unit.*), its final colour times ghostDim
bool Renderer::GhostProgram() {
	if (ghostTried) return ghost != nullptr;
	ghostTried = true;
	const std::string vertex = ReadFile("shaders/art_unit.vert");
	std::string fragment = ReadFile("shaders/art_unit.frag");
	const std::string line = "gl_FragColor = vec4(color, 1.0);";
	if (vertex.empty() || fragment.find(line) == std::string::npos) {
		LOG_L(L_WARNING, "[VISION] ghosts: the unit shader is missing or its colour line was not found");
		return false;
	}
	Icons::Replace(fragment, line, "gl_FragColor = vec4(color * ghostDim, 1.0);");
	if (!FactionTeamColor::GhostBlend(fragment)) LOG_L(L_WARNING, "[VISION] ghosts: the unit shader's team colour line was not found, team colour at full strength");
	ghostShadows = shadowHandler.ShadowsLoaded();
	const std::string defs = ArtDefines(ghostShadows);
	ghost = DrawGl::Program(GHOST, defs + vertex, defs + "uniform float ghostDim;\nuniform int kt1Faction;\n" + fragment);
	if (ghost == nullptr) return false;
	ghost->Enable();
	constexpr const char* UNITS[] = {"tex1Map", "tex2Map", "normalMap", "shadowMap", "reflectMap"};
	for (int i = 0; i < static_cast<int>(std::size(UNITS)); ++i) ghost->SetUniform(UNITS[i], i);
	ghost->Disable();
	if (flat.Make(1, 1, GL_RGBA8, false)) {   // a flat normal map for a model that has none
		constexpr float HALF = 0.5f;          // DESIGN: a zero component
		flat.Begin();
		glClearColor(HALF, HALF, 1.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		flat.End();
	}
	return true;
}

const std::string& Renderer::NormalMap(const DrawView& view, int defId) {
	const auto found = normals.find(defId);
	if (found != normals.end()) return found->second;
	std::string_view param;
	std::string base;
	UnitDefView def;
	if (view.UnitDefParam(defId, "art_model", param)) {
		base = param;
	} else if (view.UnitDefInfo(defId, def)) {
		base = modelLoader.FindModelPath(std::string(def.modelName));
		if (base.empty()) base = def.modelName;
	}
	const auto path = KT1::UnitMaterial::ResolveNormalTexture(KT1::Core::UnitMaterial::NormalMapPath(base, {}));
	return normals.emplace(defId, path).first->second;
}

void Renderer::DrawGhosts(const DrawView& view, const std::vector<const Ghost*>& list, const std::vector<float>& dims) {
	if (list.empty() || !GhostProgram()) return;
	constexpr int NORMAL_UNIT = 2, SHADOW_UNIT = 3, REFLECT_UNIT = 4;   // DESIGN: the sampler order of GhostProgram
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_FALSE), DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_TRUE), Culling(GL_FALSE));
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	ghost->Enable();
	const float3& eye = camera->GetPos();
	const float4& sun = ISky::GetSky()->GetLight()->GetLightDir();
	ghost->SetUniform("camPos", eye.x, eye.y, eye.z);
	ghost->SetUniform("sunDir", sun.x, sun.y, sun.z);
	if (ghostShadows) {
		ghost->SetUniformMatrix4x4("shadowMatrix", false, &shadowHandler.GetShadowMatrix().m[0]);
		Bind(SHADOW_UNIT, "$shadow");
	}
	Bind(REFLECT_UNIT, "$reflection");
	glMatrixMode(GL_PROJECTION); glPushMatrix();
	glLoadMatrixf(&camera->GetProjectionMatrix().m[0]);
	glMultMatrixf(&camera->GetViewMatrix().m[0]);
	glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
	for (size_t i = 0; i < list.size(); ++i) {
		const Ghost& g = *list[i];
		float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DESIGN: four channels
		view.TeamColour(g.team, rgba);
		ghost->SetUniform("teamColor", rgba[0], rgba[1], rgba[2], rgba[3]);   // DESIGN: the channels
		ghost->SetUniform("ghostDim", dims[i]);
		UnitDefView def;
		ghost->SetUniform("kt1Faction", static_cast<int>(view.UnitDefInfo(g.defId, def) ? FactionTeamColor::FromName(std::string(def.name)) : FactionTeamColor::None));
		const std::string name = "%" + std::to_string(g.defId);
		Bind(0, name + ":0");
		Bind(1, name + ":1");
		const std::string& normal = NormalMap(view, g.defId);
		glActiveTexture(GL_TEXTURE0 + NORMAL_UNIT);
		if (normal.empty() || !CNamedTextures::Bind(normal)) glBindTexture(GL_TEXTURE_2D, flat.Texture());
		glActiveTexture(GL_TEXTURE0);
		glPushMatrix();
		glTranslatef(g.pos.x, g.pos.y, g.pos.z);
		glRotatef(g.degrees, 0.0f, 1.0f, 0.0f);
		DrawShape::UnitDef(g.defId, g.team, true, true);
		glPopMatrix();
	}
	DrawGl::PopIdentity();
	glActiveTexture(GL_TEXTURE0 + REFLECT_UNIT);
	glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
	for (int unit = SHADOW_UNIT; unit >= 0; --unit) DrawGl::Texture(unit, 0);
	ghost->Disable();
}

} // namespace KT1::VisionFog
