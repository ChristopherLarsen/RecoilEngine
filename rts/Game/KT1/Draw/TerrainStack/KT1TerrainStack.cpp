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

#include <algorithm>
#include <string>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Host/PictureCuts.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Core/TerrainTypes/TerrainView.h"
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

CONFIG(bool, KT1TerrainSkip).defaultValue(false).description("Leave out what can't show at a pixel of the ground: layers with no weight there, layers under a full one, detail that has faded to its mean colour. Same picture either way.");
CONFIG(int, KT1TerrainShare).defaultValue(0).minimumValue(0).maximumValue(7).description("Fewer texture reads and hidden pixels of the ground, added up: 1 a layer's relief is read with its colour, the shadow only where the sun reaches, 2 the texture level is worked out once a pixel, 4 the nearest ground is drawn first. 1 and 2 work only with KT1TerrainSkip. The picture is the same.");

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
unsigned ringRequested = 0;
unsigned ringDrawn = 0;
Core::TerrainTypes::PlayableRect drawnRect;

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
		if (tried) return;
		tried = true;
		Install();
	}
	void Kill() override {
		ringRequested = ringDrawn = 0;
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
		tried = false;
		active = false;
		baked = bakedOk = false;
	}

private:
	struct Loc { GLint lightDir = -1, ambient = -1, diffuse = -1, density = -1, cameraPos = -1, shadowsOn = -1, mapSize = -1,
	             shadowTex = -1, shadowMat = -1, waterBase = -1, waterMin = -1, waterAbsorb = -1, infoTex = -1, infoGen = -1,
	             infoMul = -1, infoOn = -1, fidelity = -1, groundEase = -1, skipUnseen = -1, share = -1, sunLow = -1, sunSpan = -1, playableRect = -1; bool mapSizeVec4 = false; };

	static int LInfo(lua_State* L);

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
		uniforms.playableRect = loc("playableRect");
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
		uniforms.groundEase = loc("groundEase");         // KT1GroundEase; an older game's shader has none
		uniforms.skipUnseen = loc("skipUnseen");         // KT1TerrainSkip; an older game's shader has none
		uniforms.share = loc("shareReads");              // KT1TerrainShare
		uniforms.sunLow = loc("sunLow");
		uniforms.sunSpan = loc("sunSpan");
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

	// SupComLuaMapShadows: the ground's map shader is being enabled (program bound) or disabled
	static void Hook(Shader::IProgramObject* prog, bool enable) {
		System* s = installed;
		if (s == nullptr || s->program == nullptr || prog == nullptr || prog->GetObjID() != s->program->GetObjID()) return;
		const bool skipUnseen = enable && s->SkipUnseen();
		const int share = (skipUnseen && s->uniforms.share >= 0) ? s->Share() : 0;     // may write the layers' texture: before it is bound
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
		const bool shadows = shadowHandler.ShadowsLoaded();
		if (u.lightDir >= 0) glUniform4fv(u.lightDir, 1, &ISky::GetSky()->GetLight()->GetLightDir().x);
		if (u.ambient >= 0) glUniform3fv(u.ambient, 1, &sunLighting->groundAmbientColor[0]);
		if (u.diffuse >= 0) glUniform3fv(u.diffuse, 1, &sunLighting->groundDiffuseColor[0]);
		if (u.density >= 0) glUniform1f(u.density, sunLighting->groundShadowDensity);
		if (u.cameraPos >= 0) glUniform3fv(u.cameraPos, 1, &camera->GetPos()[0]);
		if (u.shadowsOn >= 0) glUniform1f(u.shadowsOn, shadows ? 1.0f : 0.0f);
		// the fog of war look (KT1 VisionFog), as SMFRenderState: the player camera only, not reflection or refraction
		const bool player = CCameraHandler::GetActiveCamera()->GetCamType() == CCamera::CAMTYPE_PLAYER;
		const bool fog = player && SupComFogMask::Bind(UNIT_FOG);
		SupComFogMask::SetUniforms(prog, fog);
		const float sx = static_cast<float>(mapDims.mapx * SQUARE_SIZE), sz = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
		if (u.playableRect >= 0) {
			const auto& b = Core::TerrainTypes::PathBounds();
			if (player && ringRequested != 0 && ringRequested == globalRendering->drawFrame && b.bounded &&
			    Core::TerrainView::Inset(b.x0, b.z0, b.x1, b.z1, sx, sz)) {
				glUniform4f(u.playableRect, b.x0, b.z0, b.x1, b.z1);
				drawnRect = b;
				ringDrawn = globalRendering->drawFrame;
			} else {
				glUniform4f(u.playableRect, 0, 0, 0, 0);
			}
		}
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
		if (u.groundEase >= 0) glUniform1f(u.groundEase, PictureCuts::Now().groundEase);     // the shader reads it on the full path only
		if (u.skipUnseen >= 0) glUniform1i(u.skipUnseen, skipUnseen ? 1 : 0);
		if (u.share >= 0) glUniform1i(u.share, share);
		if ((share & 1) != 0) {
			glUniform1fv(u.sunLow, MAX_LAYERS, s->sunLow);
			glUniform1fv(u.sunSpan, MAX_LAYERS, s->sunSpan);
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
		return std::min(tier + PictureCuts::Now().groundTier, 2);   // DESIGN: 2 is the lowest path
	}

	// read again every 64th ground draw, as Tier()
	bool SkipUnseen() {
		if ((skipDraws++ & 63u) == 0) skip = configHandler->GetBool("KT1TerrainSkip");     // DESIGN: 64 draws, about one second
		return skip;
	}

	// what of KT1TerrainShare the shader may do now. The sun is put into the layers the first time; when it moves later, the
	// relief is read from the normals again.
	int Share() {
		if ((shareDraws++ & 63u) == 0) share = configHandler->GetInt("KT1TerrainShare") & 3;     // DESIGN: 64 draws, about one second
		if (share == 0) return 0;
		float3 sun = ISky::GetSky()->GetLight()->GetLightDir();
		sun.SafeNormalize();
		if (!baked) {
			baked = true;
			std::string why;
			const float dir[3] = {sun.x, sun.y, sun.z};
			bakedOk = BakeSun(stack, tex, dir, sunLow, sunSpan, why);
			bakedSun = sun;
			if (bakedOk) LOG("[TERSTACK] the sun is in the layers (KT1TerrainShare %d)", share);
			else LOG_L(L_WARNING, "[TERSTACK] KT1TerrainShare stays off: %s", why.c_str());
		}
		if (!bakedOk) return 0;
		return sun.same(bakedSun) ? share : (share & 2);
	}

	Stack stack;
	Textures tex;
	Loc uniforms;
	unsigned tierDraws = 0, skipDraws = 0, shareDraws = 0;
	int share = 0;
	bool baked = false, bakedOk = false;
	float3 bakedSun;
	float sunLow[MAX_LAYERS] = {}, sunSpan[MAX_LAYERS] = {};
	bool skip = false;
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

void RequestRing() { ringRequested = globalRendering->drawFrame; }
bool DrewRing() { return ringDrawn != 0 && ringDrawn == globalRendering->drawFrame; }

void SetDecalRing(Shader::IProgramObject* program) {
	// Use the rectangle actually shaded by this ground pass. Clear it on fallback and secondary views.
	const bool active = DrewRing() && CCameraHandler::GetActiveCamera()->GetCamType() == CCamera::CAMTYPE_PLAYER;
	const auto b = active ? drawnRect : Core::TerrainTypes::PlayableRect{};
	program->SetUniform("kt1PlayableRect", b.x0, b.z0, b.x1, b.z1);
}

} // namespace TerrainStack

KT1_REGISTER_SYSTEM(TerrainStack, 6150, TerrainStack::System)   // DESIGN: draw range, before GroundShade (6200)

} // namespace KT1
