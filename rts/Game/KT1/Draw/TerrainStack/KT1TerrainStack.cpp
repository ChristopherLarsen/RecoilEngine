/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: TerrainStack (version 1). The RND-001 ground stack (game-build requirements/released/RND-001-v2.md R3, R4,
// R6, R8): a base layer, up to eight middle strata under two RGBA masks and a coarse top layer, all small tiled textures, lit
// by the map-wide normal tiles, the sun, ground ambient and diffuse and the shadow map (TER-008 lighting uniforms).
//
// Replaces:   nothing in Lua. It is installed as the SMF ground's standard (forward) map shader through the same door as
//             Spring.SetMapShader (CSMFGroundDrawer::SetLuaShader, SMFRenderState RENDER_STATE_LUA): the engine's patch
//             mesh, its shadow pass and its deferred program stay. A later Spring.SetMapShader replaces it.
// Switch:     mod option kt1_terrainstack = 0 / 1 (default 1). On, it does nothing unless the map ships
//             maps/<map>_stack.json (pilot_ground.export_stack); no check mode (it draws instead of the engine's shader).
// Config:     none: every value comes from the map's stack json.
// Shader:     the stages named by the json's "shader" { vert, frag }, else shaders/terrain_stack.vert and .frag of the game
//             archive. A vertex stage without the engine mesh input "vertexPos" (the WIP game stage reads gl_Vertex as a
//             world position) is replaced by ENGINE_VERT below, which places the patch vertex as SMFVertProg does.
//             Compile, link or validate failure: "[TERSTACK] fallback" and the engine's SMF shader stays.
// Per draw:   lightDir, groundAmbientColor, groundDiffuseColor, groundShadowDensity, cameraPos, shadowsOn, mapSize, and
//             (with shadows) shadowTex and shadowMat, each time the ground is drawn with it (SupComLuaMapShadows hook), so
//             reflection and the main view get their own camera.
// Lua:        Spring.KT1.TerrainStack.Info() (unsynced): RND-001 B, C, G, H.
// Timer:      KT1::TerrainStack
//
// Determinism: draw only; no sim state is read or written.

#include "Game/KT1/Draw/TerrainStack/TerrainStack.h"

#include <cstdio>
#include <string>
#include <vector>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Draw/FarView/KT1FarView.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/BaseGroundDrawer.h"
#include "Map/ReadMap.h"
#include "Map/SMF/SupComLuaMapShadows.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/SkyLight.h"
#include "Rendering/Env/SunLighting.h"
#include "Rendering/Env/WaterRendering.h"
#include "Rendering/Map/InfoTexture/IInfoTextureHandler.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/ShadowHandler.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/SupComFogMask.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace TerrainStack {
namespace {

constexpr const char* NAME = "TerrainStack";
constexpr int DRAW_ORDER = 6150;     // DESIGN: the next free draw order before GroundShade (6200); it only installs

// The engine mesh adapter: SMFVertProg's placement (vertexPos local to the big square texSquare, the height from the
// heightmap on unit 1, specularTexGen = 1 / map size), with the stack stage's outputs.
const char* const ENGINE_VERT = R"(#version 130
in vec3 vertexPos;
uniform ivec2 texSquare;
uniform vec2 specularTexGen;
uniform sampler2D heightMapTex;
uniform mat4 shadowMat;
uniform vec3 cameraPos;
out vec3 vWorld;
out vec4 vShadow;
out float vDist;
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
	vWorld = wp.xyz;
	vShadow = shadowMat * wp;
	vDist = length(wp.xyz - cameraPos);
	gl_Position = gl_ModelViewProjectionMatrix * wp;
	gl_ClipVertex = gl_ModelViewMatrix * wp;
}
)";

bool LoadText(const std::string& path, std::string& text) {
	CFileHandler f(path, SPRING_VFS_ZIP);
	return f.FileExists() && f.LoadStringData(text) && !text.empty();
}

// "maps/m14_narrows.smf" -> "m14_narrows"
std::string MapStem() {
	if (gameSetup == nullptr) return std::string();
	std::string s = gameSetup->MapFileName();
	const size_t slash = s.find_last_of("/\\");
	if (slash != std::string::npos) s = s.substr(slash + 1);
	const size_t dot = s.find_last_of('.');
	return (dot == std::string::npos) ? s : s.substr(0, dot);
}

class System;
System* installed = nullptr;     // the system whose program is the ground's map shader
// Ground-program check (crossing pilot, 2026-12-19): the last draw frame in which the stack program drew the ground
// for the player camera. A drawn frame without it means the engine's own SMF shader drew the ground instead.
int hookFrame = -1;
int missLogs = 0;
constexpr int MISS_LOG_FIRST = 20;      // DESIGN: log every miss for the first 20, then one in 300 drawn frames
constexpr int MISS_LOG_EVERY = 300;     // DESIGN: drawn frames between later miss lines
int reasserts = 0;
constexpr int MAX_REASSERTS = 8;     // DESIGN: re-hands of the stack program before giving up (logged)

class System : public Rule, public DrawSystem {
public:
	System() : Rule({NAME, 1, false, "nothing (RND-001 terrain stack, native only)", true, false, false,
	                 Core::Registry::Persist::Stateless}) {}

	// Rule
	void Start() override { DrawPhases::Add(this); }
	void PushLua(lua_State* L) override {
		if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
		LuaPushRawNamedCFunc(L, "Info", LInfo);
	}

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Update); }
	int Order() const override { return DRAW_ORDER; }
	bool Active() const override { return Enabled(); }
	void Draw(const DrawContext&) override {
		if (tried) { CheckLastFrame(); return; }
		tried = true;
		Install();
	}
	void Kill() override {
		if (installed == this) {
			SupComLuaMapShadows::SetExtra(nullptr);
			installed = nullptr;
			if (readMap != nullptr && readMap->GetGroundDrawer() != nullptr) {
				LuaMapShaderData none;
				none.shaderIDs[0] = none.shaderIDs[1] = 0;     // DESIGN: 0 gives the engine's own shader back
				readMap->GetGroundDrawer()->SetLuaShader(&none);
			}
		}
		if (program != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", NAME);
		program = nullptr;
		FreeTextures(tex);
		stack = Stack{};
		hookFrame = -1;
		missLogs = 0;
		reasserts = 0;
		tried = false;
		active = false;
	}

private:
	struct Loc { GLint lightDir = -1, ambient = -1, diffuse = -1, density = -1, cameraPos = -1, shadowsOn = -1, mapSize = -1,
	             shadowTex = -1, shadowMat = -1, waterBase = -1, waterMin = -1, waterAbsorb = -1, infoTex = -1, infoGen = -1,
	             infoMul = -1, infoOn = -1, fidelity = -1; bool mapSizeVec4 = false; };

	static int LInfo(lua_State* L);

	// The previous drawn frame drew the world but the stack's hook never ran for the player camera: log the state that
	// picks the ground program (advanced map shading, the far view), so a capture shows which program drew its ground.
	void CheckLastFrame() {
		if (installed != this || !active || readMap == nullptr || readMap->GetGroundDrawer() == nullptr) return;
		const int prev = static_cast<int>(globalRendering->drawFrame) - 1;
		if (prev <= 0 || hookFrame >= prev || FarView::IsFar() || !globalRendering->drawGround) return;
		missLogs += 1;
		Reassert();
		if (missLogs > MISS_LOG_FIRST && (prev % MISS_LOG_EVERY) != 0) return;
		const CBaseGroundDrawer* gd = readMap->GetGroundDrawer();
		LOG_L(L_WARNING, "[TERSTACK] ground drawn without the stack program: drawFrame %d (last stack frame %d, misses %d), "
		      "advShading %d, camera height %.0f", prev, hookFrame, missLogs, gd->UseAdvShading() ? 1 : 0,
		      camera->GetPos().y - readMap->GetCurrAvgHeight());
	}

	// The ground drawer lost the stack program (seen when the stack installs on frame 0 while the far view is drawing):
	// hand it the program again, so the engine's SMF shader never draws a near frame. Capped so a drawer that keeps
	// refusing it is logged, not churned.
	void Reassert() {
		if (program == nullptr || reasserts >= MAX_REASSERTS) return;
		reasserts += 1;
		LuaMapShaderData data;
		data.shaderIDs[0] = program->GetObjID();
		data.shaderIDs[1] = 0;
		data.combinedShader = false;
		readMap->GetGroundDrawer()->SetLuaShader(&data);
		LOG("[TERSTACK] stack program handed to the ground drawer again (%d of %d)", reasserts, MAX_REASSERTS);
	}

	void Fallback(const std::string& why) {
		LOG_L(L_WARNING, "[TERSTACK] fallback: %s; the engine's SMF shader stays", why.c_str());
		if (program != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", NAME);
		program = nullptr;
		FreeTextures(tex);
	}

	void Install() {
		const std::string stem = MapStem();
		std::string why;
		if (!ReadStack(stem, stack, why)) {
			if (why.empty()) LOG("[TERSTACK] no maps/%s_stack.json: the engine draws the ground", stem.c_str());
			else Fallback("maps/" + stem + "_stack.json " + why);
			return;
		}
		if (readMap == nullptr || readMap->GetGroundDrawer() == nullptr) { Fallback("no ground drawer"); return; }
		if (!LoadTextures(stack, tex, why)) { Fallback(why); return; }
		if (!BuildProgram(why)) { Fallback(why); return; }
		LuaMapShaderData data;
		data.shaderIDs[0] = program->GetObjID();     // the standard (forward) program
		data.shaderIDs[1] = 0;                       // DESIGN: the deferred pass keeps the engine's program
		data.combinedShader = false;                 // DESIGN: the stage writes no G-buffer colour, so no combined pass
		readMap->GetGroundDrawer()->SetLuaShader(&data);
		SupComLuaMapShadows::SetExtra(&Hook, program->GetObjID());
		installed = this;
		active = true;
		LOG("[TERSTACK] installed on %s: %d layers, %d masks, %dx%d normal tiles, %.1f MiB", stem.c_str(),
		    static_cast<int>(stack.layers.size()), static_cast<int>(stack.masks.size()), stack.normalTiles[0], stack.normalTiles[1],
		    static_cast<double>(tex.layerBytes + tex.maskBytes + tex.normalBytes + tex.waterBytes) / (1024.0 * 1024.0));   // DESIGN: MiB
	}

	bool BuildProgram(std::string& why) {
		std::string vs, fs;
		if (!LoadText(stack.vertPath, vs) || !LoadText(stack.fragPath, fs)) { why = "cannot read " + stack.vertPath + " or " + stack.fragPath; return false; }
		if (vs.find("vertexPos") == std::string::npos) {
			LOG("[TERSTACK] %s has no engine mesh input: the engine mesh adapter stage is used", stack.vertPath.c_str());
			vs = ENGINE_VERT;
		}
		program = shaderHandler->CreateProgramObject("[KT1]", NAME);
		program->AttachShaderObject(shaderHandler->CreateShaderObject(vs, "", GL_VERTEX_SHADER));
		program->AttachShaderObject(shaderHandler->CreateShaderObject(fs, "", GL_FRAGMENT_SHADER));
		program->BindAttribLocation("vertexPos", 0);     // DESIGN: the SMF mesh's attribute, as SMFRenderState
		program->Link();
		if (!program->IsValid()) { why = "compile or link: " + program->GetLog(); return false; }
		const GLuint id = program->GetObjID();
		const auto loc = [id](const char* n) { return glGetUniformLocation(id, n); };
		glUseProgram(id);
		const struct { const char* name; int unit; } samplers[] = {
			{"layerTex", UNIT_LAYER}, {"layerNrm", UNIT_NORMAL}, {"maskTex0", UNIT_MASK0}, {"maskTex1", UNIT_MASK1},
			{"topTex", UNIT_TOP}, {"mapNormalTex", UNIT_MAPNRM}, {"waterTex", UNIT_WATER}, {"shadowTex", UNIT_SHADOW},
			{"heightMapTex", 1}, {"fogMaskTex", UNIT_FOG}};     // DESIGN: unit 1, where SupComLuaMapShadows binds the heightmap
		for (const auto& s : samplers)
			if (loc(s.name) >= 0) glUniform1i(loc(s.name), s.unit);
		float tile[MAX_LAYERS] = {}, bump[MAX_LAYERS] = {};
		for (size_t k = 0; k < stack.layers.size(); ++k) {
			tile[k] = stack.layers[k].tile;
			bump[k] = stack.layers[k].bump;
		}
		const int n = static_cast<int>(stack.layers.size());
		if (loc("layerCount") >= 0) glUniform1i(loc("layerCount"), n);
		if (loc("layerTile") >= 0) glUniform1fv(loc("layerTile"), n, tile);
		if (loc("layerBump") >= 0) glUniform1fv(loc("layerBump"), n, bump);
		if (loc("secondScale") >= 0) glUniform1f(loc("secondScale"), stack.secondScale);
		if (loc("normalTiles") >= 0) glUniform2f(loc("normalTiles"), static_cast<float>(stack.normalTiles[0]), static_cast<float>(stack.normalTiles[1]));
		if (loc("topTile") >= 0) glUniform1f(loc("topTile"), stack.topTile);
		if (loc("topStrength") >= 0) glUniform1f(loc("topStrength"), stack.topStrength);
		if (loc("topMode") >= 0) glUniform1i(loc("topMode"), stack.topMode);
		glValidateProgram(id);
		GLint valid = 0;
		glGetProgramiv(id, GL_VALIDATE_STATUS, &valid);
		glUseProgram(0);
		if (valid == 0) { why = "validate failed"; return false; }
		uniforms = Loc{};
		uniforms.lightDir = loc("lightDir");
		uniforms.ambient = loc("groundAmbientColor");
		uniforms.diffuse = loc("groundDiffuseColor");
		uniforms.density = loc("groundShadowDensity");
		uniforms.cameraPos = loc("cameraPos");
		uniforms.shadowsOn = loc("shadowsOn");
		uniforms.mapSize = loc("mapSize");
		uniforms.shadowTex = loc("shadowTex");
		uniforms.shadowMat = loc("shadowMat");
		uniforms.waterBase = loc("waterBaseColor");     // the SMF shader's water absorption inputs (SMFRenderState names)
		uniforms.waterMin = loc("waterMinColor");
		uniforms.waterAbsorb = loc("waterAbsorbColor");
		uniforms.infoTex = loc("infoTex");               // the info overlay (line of sight, metal ...), as SMFFragProg HAVE_INFOTEX
		uniforms.infoGen = loc("infoTexGen");
		uniforms.infoMul = loc("infoTexIntensityMul");
		uniforms.infoOn = loc("infoTexOn");
		uniforms.fidelity = loc("fidelity");             // RND-001 20-070: the level-of-detail tier (Tier())
		// Stack shaders declare vec2 or vec4. Only our hook writes mapSize, using the linked type.
		GLint count = 0;
		glGetProgramiv(id, GL_ACTIVE_UNIFORMS, &count);
		for (GLint i = 0; i < count; ++i) {
			char name[64];     // DESIGN: longer names are not ours
			GLsizei len = 0;
			GLint size = 0;
			GLenum type = 0;
			glGetActiveUniform(id, static_cast<GLuint>(i), sizeof(name), &len, &size, &type, name);
			if (std::string(name, len) == "mapSize") uniforms.mapSizeVec4 = (type == GL_FLOAT_VEC4);
		}
		return true;
	}

	// Diagnostic: the inputs that decide the stack's look, for the player camera at drawn frames 300, 1800 and 5400, so
	// bright and dark launches can be compared line by line.
	static void DumpState(System* s, Shader::IProgramObject* prog, bool fog, bool shadows) {
		if (CCameraHandler::GetActiveCamera()->GetCamType() != CCamera::CAMTYPE_PLAYER) return;
		const int f = static_cast<int>(globalRendering->drawFrame);
		static int next = 300;   // DESIGN: drawn frames of the first dump; then x6, x3
		if (f < next) return;
		next = (next == 300) ? 1800 : (next == 1800 ? 5400 : 1 << 30);
		GLint cur = 0;
		glGetIntegerv(GL_CURRENT_PROGRAM, &cur);
		GLfloat fogFactor = -1.0f, fogRect[4] = {};
		const GLuint id = prog->GetObjID();
		const GLint lf = glGetUniformLocation(id, "fogMaskFactor"), lr = glGetUniformLocation(id, "fogMaskRect");
		if (lf >= 0) glGetUniformfv(id, lf, &fogFactor);
		if (lr >= 0) glGetUniformfv(id, lr, fogRect);
		const float3& a = sunLighting->groundAmbientColor;
		const float3& d = sunLighting->groundDiffuseColor;
		const float3& l = ISky::GetSky()->GetLight()->GetLightDir();
		LOG("[TERSTACK] state frame %d: current program %d (stack %u), fog bound %d active %d factor %.3f rect %.1f %.1f %.5f %.5f, "
		    "shadows %d density %.3f, ambient %.3f %.3f %.3f, diffuse %.3f %.3f %.3f, light %.3f %.3f %.3f, info on %d, tier %d",
		    f, cur, id, fog ? 1 : 0, SupComFogMask::Active() ? 1 : 0, fogFactor, fogRect[0], fogRect[1], fogRect[2], fogRect[3],
		    shadows ? 1 : 0, sunLighting->groundShadowDensity, a.x, a.y, a.z, d.x, d.y, d.z, l.x, l.y, l.z,
		    infoTextureHandler->IsEnabled() ? 1 : 0, s->Tier());
		const int units[] = {1, UNIT_SHADOW, UNIT_INFO, UNIT_FOG, UNIT_LAYER, UNIT_NORMAL, UNIT_MASK0, UNIT_MASK1, UNIT_TOP, UNIT_MAPNRM, UNIT_WATER};
		std::string row;
		for (const int un : units) {
			glActiveTexture(GL_TEXTURE0 + un);
			GLint t2 = 0, ta = 0, smp = 0;
			glGetIntegerv(GL_TEXTURE_BINDING_2D, &t2);
			glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &ta);
			glGetIntegerv(GL_SAMPLER_BINDING, &smp);
			GLint minF = 0, base = 0;
			const GLenum tgt = ta != 0 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
			if (t2 != 0 || ta != 0) {
#ifndef HEADLESS     // the headless GL stubs have no glGetTexParameteriv
				glGetTexParameteriv(tgt, GL_TEXTURE_MIN_FILTER, &minF);
				glGetTexParameteriv(tgt, GL_TEXTURE_BASE_LEVEL, &base);
#endif
			}
			char cell[96];
			snprintf(cell, sizeof(cell), " u%d:2d=%d arr=%d smp=%d min=0x%x base=%d", un, t2, ta, smp, minF, base);
			row += cell;
		}
		glActiveTexture(GL_TEXTURE0);
		LOG("[TERSTACK] bindings frame %d:%s", f, row.c_str());
#ifndef HEADLESS
		// Content fingerprint of what is bound: per unit, the smallest mip at least 8 texels wide, each slice's mean
		// RGBA (0-255) and an FNV-1a hash of its bytes. Texture ids alone do not prove contents.
		const struct { int unit; bool arr; const char* name; } fp[] = {{UNIT_LAYER, true, "layer"}, {UNIT_NORMAL, true, "normal"},
			{UNIT_MASK0, false, "mask0"}, {UNIT_MASK1, false, "mask1"}, {UNIT_TOP, false, "top"}};
		for (const auto& e : fp) {
			glActiveTexture(GL_TEXTURE0 + e.unit);
			const GLenum tgt = e.arr ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
			GLint bound = 0;
			glGetIntegerv(e.arr ? GL_TEXTURE_BINDING_2D_ARRAY : GL_TEXTURE_BINDING_2D, &bound);
			if (bound == 0) continue;
			GLint lvl = 0, w = 0, h = 0, depth = 1;
			for (;; ++lvl) {   // DESIGN: walk down to the first mip at most 64 wide (small read, still detailed)
				glGetTexLevelParameteriv(tgt, lvl, GL_TEXTURE_WIDTH, &w);
				if (w <= 64 || w == 0) break;
			}
			if (w == 0) continue;
			glGetTexLevelParameteriv(tgt, lvl, GL_TEXTURE_HEIGHT, &h);
			if (e.arr) glGetTexLevelParameteriv(tgt, lvl, GL_TEXTURE_DEPTH, &depth);
			std::vector<unsigned char> px(static_cast<size_t>(w) * h * depth * 4);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glGetTexImage(tgt, lvl, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
			std::string out;
			const size_t slice = static_cast<size_t>(w) * h * 4;
			for (GLint z = 0; z < depth; ++z) {
				double sum[4] = {};
				uint32_t hash = 2166136261u;   // FNV-1a offset basis
				for (size_t i = 0; i < slice; ++i) {
					const unsigned char b = px[z * slice + i];
					sum[i & 3] += b;
					hash = (hash ^ b) * 16777619u;   // FNV-1a prime
				}
				const double n = static_cast<double>(w) * h;
				char cell[96];
				snprintf(cell, sizeof(cell), " [%d] %.0f %.0f %.0f %.0f #%08x", z, sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n, hash);
				out += cell;
			}
			LOG("[TERSTACK] content frame %d %s tex %d mip %d %dx%dx%d:%s", f, e.name, bound, lvl, w, h, depth, out.c_str());
		}
		glActiveTexture(GL_TEXTURE0);
#endif
	}

	// SupComLuaMapShadows: the ground's map shader is being enabled (program bound) or disabled
	static void Hook(Shader::IProgramObject* prog, bool enable) {
		System* s = installed;
		if (s == nullptr || s->program == nullptr || prog == nullptr || prog->GetObjID() != s->program->GetObjID()) return;
		BindTextures(s->tex, enable);
		const Loc& u = s->uniforms;
		if (!enable) {
			SupComFogMask::Unbind(UNIT_FOG);
			if (u.infoTex >= 0) {
				glActiveTexture(GL_TEXTURE0 + UNIT_INFO);
				glBindTexture(GL_TEXTURE_2D, 0);
			}
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0);
			return;
		}
		if (CCameraHandler::GetActiveCamera()->GetCamType() == CCamera::CAMTYPE_PLAYER) hookFrame = static_cast<int>(globalRendering->drawFrame);
		const bool shadows = shadowHandler.ShadowsLoaded();
		if (u.lightDir >= 0) glUniform4fv(u.lightDir, 1, &ISky::GetSky()->GetLight()->GetLightDir().x);
		if (u.ambient >= 0) glUniform3fv(u.ambient, 1, &sunLighting->groundAmbientColor[0]);
		if (u.diffuse >= 0) glUniform3fv(u.diffuse, 1, &sunLighting->groundDiffuseColor[0]);
		if (u.density >= 0) glUniform1f(u.density, sunLighting->groundShadowDensity);
		if (u.cameraPos >= 0) glUniform3fv(u.cameraPos, 1, &camera->GetPos()[0]);
		if (u.shadowsOn >= 0) glUniform1f(u.shadowsOn, shadows ? 1.0f : 0.0f);
		// the fog of war look (KT1 VisionFog), as SMFRenderState: the player camera only, not reflection or refraction
		const bool fog = CCameraHandler::GetActiveCamera()->GetCamType() == CCamera::CAMTYPE_PLAYER && SupComFogMask::Bind(UNIT_FOG);
		SupComFogMask::SetUniforms(prog, fog);
		const float sx = static_cast<float>(mapDims.mapx * SQUARE_SIZE), sz = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
		if (u.mapSize >= 0) {
			if (u.mapSizeVec4) glUniform4f(u.mapSize, sx, sz, 1.0f / sx, 1.0f / sz);
			else glUniform2f(u.mapSize, sx, sz);
		}
		if (u.waterBase >= 0) glUniform3fv(u.waterBase, 1, &waterRendering->baseColor[0]);
		if (u.waterMin >= 0) glUniform3fv(u.waterMin, 1, &waterRendering->minColor[0]);
		if (u.waterAbsorb >= 0) glUniform3fv(u.waterAbsorb, 1, &waterRendering->absorb[0]);
		if (u.infoTex >= 0) {
			glUniform1i(u.infoTex, UNIT_INFO);
			glActiveTexture(GL_TEXTURE0 + UNIT_INFO);
			glBindTexture(GL_TEXTURE_2D, infoTextureHandler->GetCurrentInfoTexture());
			glActiveTexture(GL_TEXTURE0);
		}
		if (u.infoGen >= 0) glUniform2f(u.infoGen, 1.0f / (mapDims.pwr2mapx * SQUARE_SIZE), 1.0f / (mapDims.pwr2mapy * SQUARE_SIZE));
		if (u.infoMul >= 0) glUniform1f(u.infoMul, float(infoTextureHandler->InMetalMode()) + 1.0f);
		if (u.infoOn >= 0) glUniform1f(u.infoOn, infoTextureHandler->IsEnabled() ? 1.0f : 0.0f);
		if (u.fidelity >= 0) glUniform1i(u.fidelity, s->Tier());
		DumpState(s, prog, fog, shadows);
		{   // diag: KT1TerStackDebug (console /set KT1TerStackDebug N, 0 off) picks a per-term debug view in the stack shader
			static int dbgFrame = -1, dbg = 0;
			const int f = static_cast<int>(globalRendering->drawFrame);
			if (f - dbgFrame >= 30 || f < dbgFrame) {   // DESIGN: re-read the key every 30 drawn frames
				dbgFrame = f;
				const int was = dbg;
				dbg = configHandler->GetIntSafe("KT1TerStackDebug", 0);
				if (dbg != was) LOG("[TERSTACK] debug view %d", dbg);
			}
			const GLint ld = glGetUniformLocation(prog->GetObjID(), "debugView");
			if (ld >= 0) glUniform1i(ld, dbg);
		}
		if (shadows) {     // SupComLuaMapShadows bound the depth texture to unit 4 with compare on
			if (u.shadowTex >= 0) glUniform1i(u.shadowTex, UNIT_SHADOW);
			if (u.shadowMat >= 0) glUniformMatrix4fv(u.shadowMat, 1, GL_FALSE, shadowHandler.GetShadowMatrixRaw());
		}
	}

	// 20-070: the shader path by the level-of-detail setting (RND-002 v3 R8: GroundDetail 30 / 60 / 120 = lowest / middle /
	// highest). 0 full path, 1 medium (one albedo sample per layer), 2 low (also no layer normal). The setting is read again
	// every 64th ground draw, not on every one, to keep the per-frame cost small.
	int Tier() {
		if ((tierDraws++ & 63u) == 0) {      // DESIGN: 64 draws, about one second
			const int gd = configHandler->GetInt("GroundDetail");
			tier = FidelityTier(gd);
		}
		return tier;
	}

	Stack stack;
	Textures tex;
	Loc uniforms;
	unsigned tierDraws = 0;
	int tier = 1;
	Shader::IProgramObject* program = nullptr;
	bool tried = false;
	bool active = false;
};

int System::LInfo(lua_State* L) {
	const System* s = dynamic_cast<const System*>(Registry::Get().Find(NAME));
	if (s == nullptr) return 0;
	const Stack& st = s->stack;
	lua_newtable(L);
	LuaPushNamedBool(L, "active", s->active);
	LuaPushNamedNumber(L, "layers", static_cast<float>(st.layers.size()));     // base + middle strata (B)
	LuaPushNamedNumber(L, "masks", static_cast<float>(st.masks.size()));
	LuaPushNamedBool(L, "topLayer", !st.top.empty());
	lua_pushstring(L, "maskSize");     // C
	lua_newtable(L);
	lua_pushnumber(L, st.maskSize[0]); lua_rawseti(L, -2, 1);     // DESIGN: { x, z }
	lua_pushnumber(L, st.maskSize[1]); lua_rawseti(L, -2, 2);
	lua_rawset(L, -3);
	lua_pushstring(L, "normalTiles");
	lua_newtable(L);
	lua_pushnumber(L, st.normalTiles[0]); lua_rawseti(L, -2, 1);     // DESIGN: { columns, rows }
	lua_pushnumber(L, st.normalTiles[1]); lua_rawseti(L, -2, 2);
	lua_rawset(L, -3);
	LuaPushNamedNumber(L, "normalTileSize", static_cast<float>(st.normalTileSize));
	lua_pushstring(L, "textureBytes");     // H: GPU bytes, mip levels included
	lua_newtable(L);
	LuaPushNamedNumber(L, "layers", static_cast<lua_Number>(s->tex.layerBytes));
	LuaPushNamedNumber(L, "masks", static_cast<lua_Number>(s->tex.maskBytes));
	LuaPushNamedNumber(L, "normal", static_cast<lua_Number>(s->tex.normalBytes));
	LuaPushNamedNumber(L, "water", static_cast<lua_Number>(s->tex.waterBytes));
	lua_rawset(L, -3);
	// G: one program and one texture set for every pass and distance; the shader has no distance switch (R6)
	LuaPushNamedBool(L, "sameLayersAtEveryDistance", s->active);
	lua_pushstring(L, "layerList");
	lua_newtable(L);
	for (size_t k = 0; k < st.layers.size(); ++k) {
		lua_pushstring(L, st.layers[k].rule.c_str());
		lua_rawseti(L, -2, static_cast<int>(k) + 1);     // DESIGN: a list from 1
	}
	lua_rawset(L, -3);
	return 1;
}

} // namespace
} // namespace TerrainStack

KT1_REGISTER_SYSTEM(TerrainStack, 6150, TerrainStack::System)   // DESIGN: draw range, before GroundShade (6200)

} // namespace KT1
