/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: FarView (version 4: on by default, so the player's cartographic toggle is visible; version 3: unit and feature meshes in the far frame, RND-005 v2 R5; version 2: the cartographic look of RND-005 R3/R5/R10, the player's toggle, auto switch by config). Far above the map, the world pass draws only a low-resolution map mesh textured with a pre-baked
// map image; strategic icons, order lines, selection and Lua overlays are drawn as before (game-build docs/engine/FAR-VIEW-DESIGN.md).
//
// Why:        at the PERF-BENCH-4K FAR camera (37,683 elmos) the new pin's far plane (98,304) puts the whole map in view and the full
//             world pass costs about 41 ms (terrain at full detail, water with reflections, features, decals, grass, particles).
//             From that height every one of those is a few pixels; a pre-baked map image on a coarse mesh looks the same.
// Replaces:   nothing in Lua; its "Lua" side is the engine's own full world pass when off.
// Switch:     mod option kt1_farview (on by default; kt1_farview=0 turns it off). Unsynced: draw only.
// Config:     gamedata/kt1/farview.lua or data/kt1/farview.json (kt1_jsonconfig; FarViewConfig.h): switch_height, hysteresis, grid, refresh_s, water_level, water_color, brightness,
//             texture (labels and pending values there).
// Hooks:      ProjectileDrawer.cpp UpdateDrawFlags and DrawGroundFlashes: FxCulled (far only: effects past their view-depth cutoff).
//             rts/Rendering/WorldDrawer.cpp, CWorldDrawer::Draw: `if (!KT1::FarView::Draw()) { DrawOpaqueObjects(); DrawAlphaObjects(); }`.
//             Lua DrawWorld, DrawMiscObjects (icons, order lines, selection box, map marks) and DrawBelowWaterOverlay still run.
// Height:     the camera's height above the map's average height, or the game camera's zoom when Lua sets it (SetZoom); the engine
//             falls back to height when Lua has not set it for 30 drawn frames.
// Timer:      KT1::FarView (the far draw: mesh refresh and draw).
// Lua:        Spring.KT1.FarView.Stats()   -> { active, far, height, switchHeight, grid, refreshes, drawMs, frames }
//             Spring.KT1.FarView.SetZoom(d) the game camera's zoom distance this frame (unsynced callers only; nil clears it)
//             Spring.KT1.FarView.SetFogTexture(tex, factor) the vision widget's R16F fog mask (signed elmos to the vision edge, + inside;
//                                           shade = mix(factor, 1, clamp(r/2+0.5))); nil clears (unfogged)
//             Spring.KT1.FarView.IsFar()       -> this drawn frame is the far (cartographic) view (no table)
//             Spring.KT1.FarView.SetManual(b)  the player's cartographic toggle (RND-005 R1), at any zoom
//             Spring.KT1.FarView.Force(b)   true: far view at any height; false: never; nil: by height (tests, A/B)
// Determinism: draw only. Reads the unsynced heightmap and the camera; writes no sim state.

#include "Game/KT1/Host/AsyncView.h" // KT1 hook: independent opaque draws
#include "Game/KT1/Data/Check.h"
#include "KT1FarView.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/FarView/FarViewConfig.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Rules/Common/MapOverlay.h"
#include "Game/SelectedUnitsHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/BaseGroundDrawer.h"
#include "Map/ReadMap.h"
#include "Rendering/DepthBufferCopy.h"
#include "Rendering/Env/Particles/ProjectileDrawer.h"
#include "Rendering/Features/FeatureDrawer.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GL/VAO.h"
#include "Rendering/GL/VBO.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "Rendering/Textures/Bitmap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace FarView {

namespace {

const char* const VS = R"(#version 330
layout(location = 0) in vec3 pos;
uniform mat4 viewProj;
uniform vec2 mapSize;
out vec2 uv;
out float wy;
void main() {
	uv = pos.xz / mapSize;
	wy = pos.y;
	gl_Position = viewProj * vec4(pos, 1.0);
}
)";

const char* const FS = R"(#version 330
in vec2 uv;
in float wy;
uniform sampler2D tex;
uniform float waterLevel;
uniform vec4 waterColor;   // rgb, a = blend weight below the water level
uniform float brightness;
uniform int carto;         // 1: cartographic look (RND-005 R3, R5): height ramp, contour lines, no water surface, no lighting
uniform vec2 hRange;       // map min and max height
uniform vec3 rampDark, rampLight;
uniform float contourStep; // fraction of the height range per contour step
uniform float edgeGain;
uniform sampler2D fogTex;  // gfx_vision.lua mask: R = signed elmos from the nearest vision edge, + inside
uniform float fogFactor;   // shade outside vision
uniform int hasFog;
out vec4 fragColor;
void main() {
	vec3 c;
	if (carto == 1) {
		float h = clamp((wy - hRange.x) / max(hRange.y - hRange.x, 1.0), 0.0, 1.0);
		c = mix(rampDark, rampLight, h);
		// contour: the original filters the quantised height against its 8 neighbours with a gain; here the same line, found per
		// pixel where the quantised height steps (DESIGN: one pass instead of a full-screen filter)
		float q = h / contourStep;
		float w = max(fwidth(q), 1e-4);
		float line = 1.0 - smoothstep(0.0, w, fract(q));
		c -= vec3(clamp(edgeGain * contourStep * line * 0.5, 0.0, 1.0)) * c;
	} else {
		c = texture(tex, uv).rgb * brightness;
		if (carto == 2) {
			// DESIGN: use the same terrain image as the minimap. Blend the shallows into deep water
			// before applying the common vision mask. Keep some seabed detail at every depth.
			float depth = max(waterLevel - wy, 0.0);
			float shelf = smoothstep(0.0, max(1.0, (waterLevel - hRange.x) * 0.72), depth);
			vec3 water = mix(vec3(0.30, 0.56, 0.58), vec3(0.065, 0.20, 0.32), shelf);
			c = mix(c, water, 0.76 * smoothstep(0.0, 3.0, depth));
		} else if (wy < waterLevel) c = mix(c, waterColor.rgb, waterColor.a);
	}
	if (hasFog == 1) {
		float lit = clamp(texture(fogTex, uv).r * 0.5 + 0.5, 0.0, 1.0);
		c *= mix(fogFactor, 1.0, lit);
	}
	fragColor = vec4(c, 1.0);
}
)";

FarViewConfig cfg;
bool active = false;       // the rule is on (mod option)
bool farNow = false;       // this frame is drawn far
int force = -1;            // -1 by height, 0 never, 1 always (tests)
bool overview = false;     // Natural map colours for automatic zoom-out, contours for an explicit toggle.
bool manual = false;       // the player's cartographic toggle (RND-005 R1: a key action and a map option)
float luaZoom = -1.0f;     // the game camera's zoom, when Lua sets it
int luaZoomAge = 1000;     // drawn frames since Lua last set it; DESIGN: starts as long unset
float lastHeight = 0.0f;
uint32_t fogTex = 0;       // the vision widget's fog mask (SetFogTexture); 0 = unfogged
float fogFactor = 1.0f;

Shader::IProgramObject* shader = nullptr;
bool glTried = false;
// Made in InitGL, never at static init: VBO's constructor asks the GL for buffer support, and before a context exists that
// answer (cached by the engine) is "no", which broke UniformConstants and the window setup (L10646, L10664). Freed at world shutdown,
// before the GL context goes away.
VBO* vboP = nullptr;
VBO* iboP = nullptr;
VAO* vaoP = nullptr;
GLsizei indexCount = 0;
uint32_t ownTex = 0;
spring_time lastRefresh;   // wall time of the last mesh height refresh
int sinceRefresh = 1 << 20;   // DESIGN: drawn frames since it; starts as due
int stRefreshes = 0, stFrames = 0;
double stDrawMs = 0.0;

// 05-020: the map's own ramp colours and far-view image (data/kt1/map_terrain.json) win over the config's.
void ApplyMap() {
	const MapOverlay::Row& map = MapOverlay::Current();
	for (int i = 0; i < 3; ++i) {   // DESIGN: 3 colour components
		if (map.ramp_dark[0] >= 0.0f) cfg.rampDark[i] = map.ramp_dark[i];
		if (map.ramp_light[0] >= 0.0f) cfg.rampLight[i] = map.ramp_light[i];
	}
	if (!map.far_texture.empty() && !glTried) cfg.texture = map.far_texture;
}

bool InitGL() {
	if (glTried) return shader != nullptr;
	ApplyMap();
	glTried = true;
	shader = shaderHandler->CreateProgramObject("[KT1]", "KT1 FarView");
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(VS, "", GL_VERTEX_SHADER));
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(FS, "", GL_FRAGMENT_SHADER));
	shader->Link();
	if (!shader->IsValid()) { LOG_L(L_WARNING, "[KT1] FarView shader: %s; far view off", shader->GetLog().c_str()); shader = nullptr; return false; }
	shader->Enable(); shader->SetUniform("tex", 0); shader->SetUniform("fogTex", 1); shader->Disable();

	if (!cfg.texture.empty()) {
		CBitmap bmp;
		if (bmp.Load(cfg.texture)) {
			GL::TextureCreationParams tcp;
			tcp.reqNumLevels = 0;   // full mip chain: the whole map is minified a lot
			ownTex = bmp.CreateTexture(tcp);
		} else {
			LOG_L(L_WARNING, "[KT1] FarView: texture %s not found; using the minimap image", cfg.texture.c_str());
		}
	}

	vboP = new VBO(); iboP = new VBO(); vaoP = new VAO();
	VBO& vbo = *vboP; VBO& ibo = *iboP; VAO& vao = *vaoP;
	const int n = cfg.grid;
	std::vector<uint32_t> idx;
	idx.reserve((size_t)n * n * 6);   // DESIGN: 6 indices per mesh cell
	for (int z = 0; z < n; ++z) {
		for (int x = 0; x < n; ++x) {
			const uint32_t a = z * (n + 1) + x, b = a + 1, c = a + (n + 1), d = c + 1;
			idx.insert(idx.end(), {a, c, b, b, c, d});
		}
	}
	indexCount = (GLsizei)idx.size();
	vbo.Bind(GL_ARRAY_BUFFER);
	vbo.New(sizeof(float) * 3 * (n + 1) * (n + 1), GL_DYNAMIC_DRAW, nullptr);   // DESIGN: 3 floats per vertex
	vbo.Unbind();
	ibo.Bind(GL_ELEMENT_ARRAY_BUFFER);
	ibo.New(sizeof(uint32_t) * idx.size(), GL_STATIC_DRAW, idx.data());
	ibo.Unbind();

	vao.Bind();
	vbo.Bind(GL_ARRAY_BUFFER);
	ibo.Bind(GL_ELEMENT_ARRAY_BUFFER);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
	vao.Unbind();
	vbo.Unbind();
	ibo.Unbind();
	return true;
}

// Point samples of the unsynced corner heightmap at the grid's vertices: (grid+1)^2 reads.
void RefreshMesh() {
	const int n = cfg.grid;
	const float* hm = readMap->GetCornerHeightMapUnsynced();
	const int W = mapDims.mapxp1, H = mapDims.mapyp1;
	std::vector<float> v;
	v.reserve((size_t)(n + 1) * (n + 1) * 3);   // DESIGN: 3 floats per vertex
	for (int z = 0; z <= n; ++z) {
		const int hz = std::min(H - 1, (int)std::lround((float)z * (H - 1) / n));
		for (int x = 0; x <= n; ++x) {
			const int hx = std::min(W - 1, (int)std::lround((float)x * (W - 1) / n));
			v.push_back((float)(hx * SQUARE_SIZE));
			v.push_back(hm[hz * W + hx]);
			v.push_back((float)(hz * SQUARE_SIZE));
		}
	}
	vboP->Bind(GL_ARRAY_BUFFER);
	vboP->SetBufferSubData(0, sizeof(float) * v.size(), v.data());
	vboP->Unbind();
	lastRefresh = spring_gettime();
	sinceRefresh = 0;
	stRefreshes += 1;
}

bool DecideFar() {
	luaZoomAge += 1;
	const float h = (luaZoomAge <= 30 && luaZoom >= 0.0f) ? luaZoom : camera->GetPos().y - readMap->GetCurrAvgHeight();   // KT1 lint: allow frame-literal a count of drawn frames, not sim frames: the sim rate does not change it
	lastHeight = h;
	if (force >= 0) return force == 1;
	if (manual) return true;
	if (!cfg.autoSwitch) return false;
	const float on = cfg.switchHeight, off = cfg.switchHeight * (1.0f - cfg.hysteresis);
	return farNow ? (h >= off) : (h >= on);
}

void DrawMesh() {
	const uint32_t tex = ownTex != 0 ? ownTex : readMap->GetMiniMapTexture();
	const bool due = cfg.refreshFrames > 0 ? sinceRefresh >= cfg.refreshFrames   // the .lua config counts drawn frames
	                                       : (spring_gettime() - lastRefresh).toSecsf() >= cfg.refreshS;
	if (stRefreshes == 0 || due) RefreshMesh();
	sinceRefresh += 1;

	using namespace GL::State;
	auto st = GL::SubState(Blending(GL_FALSE), DepthTest(GL_TRUE), DepthMask(GL_TRUE), Culling(GL_FALSE));
	shader->Enable();
	shader->SetUniformMatrix4x4("viewProj", false, &camera->GetViewProjectionMatrix().m[0]);
	shader->SetUniform("mapSize", (float)(mapDims.mapx * SQUARE_SIZE), (float)(mapDims.mapy * SQUARE_SIZE));
	shader->SetUniform("waterLevel", cfg.waterLevel);
	shader->SetUniform("waterColor", cfg.waterColor[0], cfg.waterColor[1], cfg.waterColor[2], cfg.waterColor[3]);
	shader->SetUniform("brightness", cfg.brightness);
	shader->SetUniform("carto", overview && tex != 0 ? 2 : (cfg.carto ? 1 : 0));
	shader->SetUniform("hRange", readMap->GetCurrMinHeight(), readMap->GetCurrMaxHeight());
	shader->SetUniform("rampDark", cfg.rampDark[0], cfg.rampDark[1], cfg.rampDark[2]);
	shader->SetUniform("rampLight", cfg.rampLight[0], cfg.rampLight[1], cfg.rampLight[2]);
	shader->SetUniform("contourStep", cfg.contourStep);
	shader->SetUniform("edgeGain", cfg.edgeGain);
	const bool fog = fogTex != 0 && glIsTexture(fogTex);
	shader->SetUniform("hasFog", fog ? 1 : 0);
	shader->SetUniform("fogFactor", fogFactor);
	if (fog) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, fogTex); }
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, tex);
	vaoP->Bind();
	AsyncView::Terrain(indexCount);
	glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr);
	vaoP->Unbind();
	glBindTexture(GL_TEXTURE_2D, 0);
	if (fog) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0); glActiveTexture(GL_TEXTURE0); }
	shader->Disable();
}

int modelsOverride = -1;   // Lua SetModels: -1 config, 0 off, 1 on
bool models() { return modelsOverride < 0 ? cfg.drawModels : modelsOverride == 1; }

class FarViewRule : public Rule {
public:
	FarViewRule() : Rule({"FarView", 4, false, "(engine world pass at full detail)", true}) {}

	void LoadConfig(const LuaTable& t) override {
		cfg = FarViewConfig{};   // an absent key reads as the default
		cfg.switchHeight = t.GetFloat("switch_height", cfg.switchHeight);
		cfg.hysteresis = std::clamp(t.GetFloat("hysteresis", cfg.hysteresis), 0.0f, 0.5f);   // DESIGN: allowed range
		cfg.grid = std::clamp(t.GetInt("grid", cfg.grid), 8, 512);   // DESIGN: allowed range
		cfg.refreshFrames = std::max(1, t.GetInt("refresh_frames", 30));   // DESIGN: the .lua config's value; KT1 lint: allow frame-literal a count of drawn frames, as that file gives it
		cfg.waterLevel = t.GetFloat("water_level", cfg.waterLevel);
		const LuaTable wc = t.SubTable("water_color");
		for (int i = 0; i < 4; ++i) cfg.waterColor[i] = wc.GetFloat(i + 1, cfg.waterColor[i]);   // DESIGN: 4 colour components
		cfg.brightness = t.GetFloat("brightness", cfg.brightness);
		cfg.texture = t.GetString("texture", cfg.texture);
		cfg.carto = t.GetBool("cartographic", cfg.carto);
		cfg.autoSwitch = t.GetBool("auto_switch", cfg.autoSwitch);
		cfg.realGround = t.GetBool("real_ground", cfg.realGround);
		const LuaTable rd = t.SubTable("ramp_dark"), rl = t.SubTable("ramp_light");
		for (int i = 0; i < 3; ++i) { cfg.rampDark[i] = rd.GetFloat(i + 1, cfg.rampDark[i]); cfg.rampLight[i] = rl.GetFloat(i + 1, cfg.rampLight[i]); }   // DESIGN: 3 colour components
		cfg.contourStep = std::max(0.0098f, t.GetFloat("contour_step", cfg.contourStep));   // DESIGN: smallest contour step
		cfg.edgeGain = t.GetFloat("contour_edge_gain", cfg.edgeGain);
		cfg.drawModels = t.GetBool("draw_models", cfg.drawModels);
		cfg.drawFx = t.GetBool("draw_fx", cfg.drawFx);
		cfg.fxCutoff = t.GetFloat("fx_cutoff", cfg.fxCutoff);
		cfg.weaponCutoff = t.GetFloat("weapon_cutoff", cfg.weaponCutoff);
	}
	void ConfigValues(Data::Values& v) const override {
		v.Add("water_color", cfg.waterColor, 4);   // DESIGN: colour components
		v.Add("ramp_dark", cfg.rampDark, 3);   // DESIGN: colour components
		v.Add("ramp_light", cfg.rampLight, 3);   // DESIGN: colour components
		// the .lua file counts drawn frames, the .json file seconds: compared at 60 drawn frames a second
		v.Add("refresh_s", cfg.refreshFrames > 0 ? static_cast<float>(cfg.refreshFrames) / static_cast<float>(60) : cfg.refreshS);   // DESIGN: 60 drawn frames a second
		v.Add("switch_height", cfg.switchHeight);
		v.Add("hysteresis", cfg.hysteresis);
		v.Add("grid", cfg.grid);
		v.Add("water_level", cfg.waterLevel);
		v.Add("brightness", cfg.brightness);
		v.Add("texture", cfg.texture);
		v.Add("cartographic", cfg.carto);
		v.Add("auto_switch", cfg.autoSwitch);
		v.Add("real_ground", cfg.realGround);
		v.Add("contour_step", cfg.contourStep);
		v.Add("contour_edge_gain", cfg.edgeGain);
		v.Add("draw_fx", cfg.drawFx);
		v.Add("draw_models", cfg.drawModels);
		v.Add("fx_cutoff", cfg.fxCutoff);
		v.Add("weapon_cutoff", cfg.weaponCutoff);
	}
	// The mesh and the texture are built once, with the values of the first InitGL: a reload keeps those two.
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		const int grid = cfg.grid;
		const std::string texture = cfg.texture;
		const Data::Report report = Data::ParseInto(text, strictness, cfg);
		if (glTried && (cfg.grid != grid || cfg.texture != texture)) {
			LOG("[KT1] FarView: grid and texture apply at the next game start");
			cfg.grid = grid;
			cfg.texture = texture;
		}
		if (glTried) ApplyMap();
		return report;
	}
	void Start() override {
		active = true;
		LOG("[KT1] FarView: on; switch at %.0f elmos, grid %d", cfg.switchHeight, cfg.grid);
	}
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Stats", LStats);
		LuaPushRawNamedCFunc(L, "SetZoom", LSetZoom);
		LuaPushRawNamedCFunc(L, "Force", LForce);
		LuaPushRawNamedCFunc(L, "SetManual", LSetManual);
		LuaPushRawNamedCFunc(L, "IsFar", LIsFar);
		LuaPushRawNamedCFunc(L, "SetFogTexture", LSetFogTexture);
		LuaPushRawNamedCFunc(L, "SetModels", LSetModels);
	}

private:
	static int LStats(lua_State* L) {
		lua_newtable(L);
		LuaPushNamedBool(L, "active", active);
		LuaPushNamedBool(L, "far", farNow);
		LuaPushNamedBool(L, "manual", manual);
		LuaPushNamedBool(L, "autoSwitch", cfg.autoSwitch);
		LuaPushNamedBool(L, "cartographic", cfg.carto);
		LuaPushNamedNumber(L, "height", lastHeight);
		LuaPushNamedNumber(L, "switchHeight", cfg.switchHeight);
		LuaPushNamedNumber(L, "grid", cfg.grid);
		LuaPushNamedNumber(L, "refreshes", stRefreshes);
		LuaPushNamedNumber(L, "drawMs", stDrawMs);
		LuaPushNamedNumber(L, "frames", stFrames);
		LuaPushNamedBool(L, "models", models());
		return 1;
	}
	static int LSetZoom(lua_State* L) {
		if (CLuaHandle::GetHandleSynced(L)) return 0;
		if (lua_isnumber(L, 1)) { luaZoom = (float)lua_tonumber(L, 1); luaZoomAge = 0; }
		else { luaZoom = -1.0f; }
		return 0;
	}
	static int LSetFogTexture(lua_State* L) {
		if (CLuaHandle::GetHandleSynced(L)) return 0;
		fogTex = lua_isnumber(L, 1) ? (uint32_t)lua_tointeger(L, 1) : 0;
		fogFactor = lua_isnumber(L, 2) ? (float)lua_tonumber(L, 2) : 1.0f;
		return 0;
	}
	static int LSetModels(lua_State* L) {   // A/B and tests: true/false overrides draw_models; nil returns to the config
		if (CLuaHandle::GetHandleSynced(L)) return 0;
		modelsOverride = lua_isboolean(L, 1) ? (lua_toboolean(L, 1) ? 1 : 0) : -1;
		return 0;
	}
	static int LIsFar(lua_State* L) { lua_pushboolean(L, farNow); return 1; }
	static int LSetManual(lua_State* L) {
		if (CLuaHandle::GetHandleSynced(L)) return 0;
		SetManual(lua_toboolean(L, 1));
		return 0;
	}
	static int LForce(lua_State* L) {
		if (CLuaHandle::GetHandleSynced(L)) return 0;
		force = lua_isboolean(L, 1) ? (lua_toboolean(L, 1) ? 1 : 0) : -1;
		return 0;
	}
};

} // namespace

void Kill() {
	// FarView is a world-pass hook. A new match can reuse the process, never
	// its predecessor's texture, grid, fog handle or forced camera state.
	if (glTried) shaderHandler->ReleaseProgramObject("[KT1]", "KT1 FarView");
	if (ownTex != 0) glDeleteTextures(1, &ownTex);
	delete vaoP;
	delete iboP;
	delete vboP;
	vaoP = nullptr;
	iboP = vboP = nullptr;
	shader = nullptr;
	glTried = active = manual = overview = farNow = false;
	ownTex = fogTex = 0;
	fogFactor = 1.0f;
	force = modelsOverride = -1;
	luaZoom = -1.0f;
	luaZoomAge = 0;
	lastHeight = 0.0f;
	sinceRefresh = stRefreshes = stFrames = indexCount = 0;
	stDrawMs = 0.0;
	cfg = FarViewConfig{};
}

void SetManual(bool on, bool natural) { manual = on; overview = on && natural; }

void SetZoom(float zoom) {
	luaZoom = zoom >= 0.0f ? zoom : -1.0f;
	if (zoom >= 0.0f) luaZoomAge = 0;
}

bool Draw() {
	if (!active) return false;
	farNow = DecideFar();
	if (!farNow) return false;
	if (!InitGL()) { active = farNow = false; return false; }

	SCOPED_TIMER("KT1::FarView");
	const spring_time t0 = spring_gettime();
	// DESIGN: the map is the brightest layer at strategic scale. The full world
	// has already cleared depth and stencil and no scene geometry has been drawn.
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);   // owner 2026-12-29: black off the map, as WorldDrawer.cpp
	glClear(GL_COLOR_BUFFER_BIT);
	// PARITY (terrain-look-zoom): the original draws one terrain shader at every zoom, so the ground looks the same one step in
	// and fully out. The automatic far view does too; only the player's cartographic toggle (or a forced test) keeps the mesh.
	if (cfg.realGround && !manual && force < 0 && globalRendering->drawGround) {
		SCOPED_TIMER("KT1::FarView::Ground");
		readMap->GetGroundDrawer()->Draw(DrawPass::Normal);
	} else {
		DrawMesh();
	}
	depthBufferCopy->MakeDepthBufferCopy();   // Lua DrawWorld widgets that read the depth copy keep working

	// Kept from the full opaque pass besides terrain and models: selection and Lua's pre-unit layer.
	selectedUnitsHandler.Draw();
	DrawPhases::Run(DrawPhase::WorldPreUnit, {"OrderLines", "Vision"});   // rally marks and jammer rings; the rest belongs to the near view
	eventHandler.DrawWorldPreUnit();

	// RND-005 v2 R5 (version 3 of the rule, kept in version 4): unit and feature meshes are drawn in the cartographic frame, as in the full opaque pass
	// (the engine's own screen-size cull and the per-object tint apply); icons are still forced on by the game's icon widget.
	const bool drawModels = models();
	if (drawModels) {
		SCOPED_TIMER("KT1::FarView::Models");
		AsyncView::Opaque(true);
		unitDrawer->Draw(false);
		featureDrawer->Draw(false);
		AsyncView::Opaque(false);
	}

	// Effects (D-Z3 withdrawn): as the full pass draws them, past their cutoffs culled in ProjectileDrawer (FxCulled).
	// No water surface is drawn far, so one alpha pass covers above and below the water.
	if (cfg.drawFx) {
		SCOPED_TIMER("KT1::FarView::Fx");
		projectileDrawer->DrawGroundFlashes();
		projectileDrawer->DrawOpaque(false);
		glEnable(GL_BLEND);
		glDepthFunc(GL_LEQUAL);
		projectileDrawer->DrawAlpha(true, true, false, false);
		KT1::Registry::DrawWorld(true);   // unsynced rules' world draw (Ribbons), as in the full alpha pass
	}

	if (drawModels) {   // translucent model forms (build and placement ghosts, cloaked units), after the opaque layers as in DrawAlphaObjects
		SCOPED_TIMER("KT1::FarView::Models");
		glEnable(GL_BLEND);
		glDepthFunc(GL_LEQUAL);
		unitDrawer->DrawAlphaPass(false);
		featureDrawer->DrawAlphaPass(false);
	}

	stDrawMs += (spring_gettime() - t0).toMilliSecsf();
	stFrames += 1;
	return true;
}

void SetFogTexture(unsigned int texture, float factor) {
	fogTex = texture;
	fogFactor = factor;
}

bool IsFar() { return farNow; }

bool FxCulled(float viewDepth, bool weapon) {
	if (!active || !farNow) return false;
	const float cut = weapon ? cfg.weaponCutoff : cfg.fxCutoff;
	return cut > 0.0f && viewDepth > cut;
}

} // namespace FarView

KT1_REGISTER_SYSTEM(FarView, 1400, FarView::FarViewRule)

} // namespace KT1
