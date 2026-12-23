/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: Weather (version 1), WORLDDRAW family: snow, ash, blown sand, dust or pollen by the map's biome.
//             05-045: the map's own weather spots (data/kt1/map_terrain.json), which stay where they are.
//
// Replaces:   gfx_weather.lua and fx_unit_fx.lua's WEATHER tables. Stand-down (game side): the widget's DrawWorld returns
//             early while Spring.KT1.Enabled("Weather") is true.
// Switch:     mod option kt1_weather, family kt1_fam_worlddraw. Unsynced, look only: never sight or shots.
// Player:     KardashevFxWeather, KardashevFxScale (Low: none, High: 2.5 x); the frame rate guard fades it out.
// Draws:      World, to zoom level 3: per layer one instanced draw of particles looping in a box round the look point;
//             their places come from the time in the vertex shader, so the instances are written once.
// Doc:        game-build docs/engine/rules/worldlooks.md

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "LookConfig.h"

#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Core/TerrainTypes/TerrainView.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/MapOverlay.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "Weather";
constexpr int MAX_LEVEL = 3;             // DESIGN: the last zoom level it is drawn at
constexpr float POLL_S = 0.5f;           // DESIGN: seconds between two reads of the settings
constexpr float EASE = 3.0f;             // DESIGN: share of the way to the wanted fade, a second
constexpr float GONE = 0.01f;            // DESIGN
constexpr float LOW_SCALE = 0.5f;        // DESIGN: no weather at or below this effect option
constexpr float BOX_W = 1400.0f, BOX_H = 420.0f, BOX_LOW = 120.0f;   // DESIGN: elmos, the box round the look point
constexpr float UNDER_LOW = 10.0f, UNDER_SHARE = 0.3f;               // DESIGN: how far it reaches under the look point
constexpr float FADE_FROM = 1600.0f, FADE_TO = 3200.0f;              // DESIGN: camera height over the ground
constexpr float HIGH_SCALE = 2.0f, HIGH_COUNT = 2.5f;                // DESIGN: the count's factor at the high option
constexpr float HALF = 0.5f;             // DESIGN: a middle, rounding
constexpr float CLOUD_LIFT = 300.0f;     // DESIGN (2026-12-11): a cloud spot's height over its ground

struct Layer {
	int count = 0;                // at Medium
	float rgb[3] = {};
	float alpha = 0.0f, size = 0.0f;   // elmos
	float fall[3] = {};           // elmos a second
	float sway = 0.0f;
	bool additive = false;
	float stretch = 1.0f;         // streaks
	bool low = false;             // hugs the ground
	float at[2] = {};             // a map spot's middle, x and z
	float box = 0.0f;             // its width; 0: the box follows the look point
	float lift = 0.0f;            // elmos over the ground
};

// DESIGN: the look of each biome (owner 2026-10-30; gamedata/fx_unit_fx.lua U.WEATHER)
std::vector<Layer> LayersOf(const std::string& key, bool& known) {
	known = true;
	// DESIGN (owner 2026-12-23, proposal: smaller and subtler; the original has no motes or blown streaks, only map weather)
	if (key == "tundra") return {{2200, {0.95f, 0.97f, 1.00f}, 0.45f, 1.1f, {14, -38, 6}, 8}};                                // DESIGN
	if (key == "ember") return {{1350, {0.42f, 0.40f, 0.42f}, 0.36f, 0.9f, {6, -14, 3}, 6},                                    // DESIGN
		{200, {1.00f, 0.55f, 0.18f}, 0.65f, 0.8f, {4, 18, 2}, 10, true}};                                                     // DESIGN
	if (key == "dunes") return {{1100, {0.86f, 0.74f, 0.54f}, 0.22f, 0.7f, {130, -4, 40}, 3, false, 4, true}};                 // DESIGN
	if (key == "badlands") return {{750, {0.62f, 0.52f, 0.42f}, 0.24f, 0.9f, {22, -3, 9}, 6}};                                // DESIGN
	if (key == "meadow") return {{350, {0.92f, 0.90f, 0.74f}, 0.34f, 0.75f, {5, -2, 3}, 12}};                                 // DESIGN
	if (key == "cloud") return {{60, {0.93f, 0.94f, 0.96f}, 0.12f, 60.0f, {12, 0, 5}, 4}};                                    // DESIGN (2026-12-11)
	known = key == "lunar" || key == "none";
	return {};
}

// particles drawn of a layer at an effect option
int CountAt(const Layer& layer, float scale) {
	float factor = HIGH_COUNT;
	if (scale <= LOW_SCALE) factor = 0.0f;
	else if (scale <= 1.0f) factor = (scale - LOW_SCALE) / (1.0f - LOW_SCALE);
	else if (scale <= HIGH_SCALE) factor = 1.0f + (HIGH_COUNT - 1.0f) * (scale - 1.0f) / (HIGH_SCALE - 1.0f);
	return static_cast<int>(layer.count * factor + HALF);
}

constexpr const char* VS = R"(#version 330
layout (location = 0) in vec2 corner;
layout (location = 1) in vec4 seed;       // x, y, z in 0..1 within the box, phase
uniform mat4 viewProj;
uniform vec3 camRight;
uniform vec3 camUp;
uniform vec3 boxMin;
uniform vec3 boxSize;
uniform int spot;
uniform vec3 fall;
uniform float sway;
uniform float size;
uniform float stretch;
uniform float time;
out vec2 vUV;
out float vEdge;
void main() {
	vec3 p = seed.xyz * boxSize + fall * time + vec3(sin(time * 0.9 + seed.w * 6.283) * sway, 0.0, cos(time * 0.7 + seed.w * 4.0) * sway);
	p = mod(p - boxMin, boxSize);                         // wraps inside the box that follows the look point
	vec3 q = boxMin + p;
	vec3 rel = p / boxSize;                               // fade near the box's faces so the wrap never shows
	vEdge = min(min(rel.x, 1.0 - rel.x), min(rel.z, 1.0 - rel.z)) * 6.0;
	vEdge = clamp(vEdge, 0.0, 1.0) * clamp(min(rel.y, 1.0 - rel.y) * 6.0, 0.0, 1.0);
	if (spot != 0) {
		// Map weather has a radius, so fade away the corners of its wrapping box.
		vEdge *= 1.0 - smoothstep(0.8, 1.0, length(rel.xz * 2.0 - 1.0));
	}
	vUV = corner;
	vec3 off;
	if (stretch > 1.0) {
		vec3 dir = normalize(fall);
		vec3 axis = cross(dir, cross(camUp, camRight));
		vec3 side = dot(axis, axis) > 1e-8 ? normalize(axis) : camRight;
		off = dir * corner.y * size * stretch + side * corner.x * size;
	} else {
		off = camRight * corner.x * size + camUp * corner.y * size;
	}
	gl_Position = viewProj * vec4(q + off, 1.0);
}
)";
constexpr const char* FS = R"(#version 330
in vec2 vUV;
in float vEdge;
uniform vec4 color;
uniform int feather;                      // the biome layers; a map's own spot keeps its edge
out vec4 frag;
void main() {
	float r = length(vUV);
	if (r >= 1.0) discard;
	float s = 1.0 - r * r;
	float a = (feather != 0 ? s * s : s) * color.a * vEdge;
	if (a < 0.004) discard;
	frag = vec4(color.rgb, a);
}
)";

struct Seed { float x, y, z, phase; };

class WeatherRule: public Rule, public DrawSystem {
public:
	WeatherRule(): Rule({NAME, 1, false, "gfx_weather", false, true}) {}

	void Start() override {
		layers.clear();
		if (Looks::FrontEnd()) return;
		const Looks::MapLook map = Looks::ReadMapLook();
		bool known = false;
		if (!map.weather.empty()) layers = LayersOf(map.weather, known);
		if (!known) layers = LayersOf(map.biome, known);
		for (const MapOverlay::Weather& w: MapOverlay::Current().weather) {
			if (w.radius <= 0.0f) continue; // never turn an empty marker into camera-wide weather
			for (Layer l: LayersOf(w.look, known)) {
				l.at[0] = w.x;
				l.at[1] = w.z;
				l.box = w.radius * 2.0f;   // DESIGN: the spot is as wide as its circle
				if (w.look == "cloud") l.lift = CLOUD_LIFT;
				layers.push_back(l);
			}
		}
		DrawPhases::Add(this);
	}
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::World); }
	int Order() const override { return 7310; }   // DESIGN: WORLDDRAW, before the vision fog (7320) so its multiply covers the weather too (UI-GAP-026-B: no released rule lets weather lift the fog level)
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On && !layers.empty(); }
	void Resumed() override { last = spring_gettime(); }

	void Draw(const DrawContext& ctx) override {
		const spring_time now = spring_gettime();
		const float dt = started ? (now - last).toSecsf() : 0.0f;
		last = now;
		started = true;
		clock += dt;
		if (clock >= nextPoll) {
			nextPoll = clock + POLL_S;
			scale = Looks::SettingNumber("KardashevFxScale", 1.0f);
			allowed = Looks::SettingOn("KardashevFxWeather", true) && scale > LOW_SCALE && !Looks::GuardLimits();
		}
		const CameraFacts& cam = ctx.facts.Camera();
		const float height = cam.pos.y - Core::TerrainView::WeatherBase(ctx.view.GroundHeight(cam.pos.x, cam.pos.z), 0.0f);
		const float want = allowed ? 1.0f - std::clamp((height - FADE_FROM) / (FADE_TO - FADE_FROM), 0.0f, 1.0f) : 0.0f;
		fade += (want - fade) * std::min(1.0f, dt * EASE);
		if (want == 0.0f && fade < GONE) fade = 0.0f;
		if (fade <= 0.0f || failed || ZoomGates::Level(ctx.facts) > MAX_LEVEL || !Build()) return;
		const RayHit hit = ctx.view.Trace(static_cast<int>(cam.viewW * HALF), static_cast<int>(cam.viewH * HALF));
		Paint(ctx, hit.hasGround ? hit.ground : cam.pos);
	}
	void Kill() override {
		for (auto& g: gl) FxDraw::KillFxGl(g);
		gl.clear();
		failed = false;
	}

private:
	bool Build() {
		if (!gl.empty()) return true;
		std::minstd_rand random{1};
		std::uniform_real_distribution<float> unit(0.0f, 1.0f);
		for (size_t i = 0; i < layers.size(); ++i) {
			const int most = CountAt(layers[i], HIGH_SCALE);
			auto g = FxDraw::MakeFxGl(("Weather" + std::to_string(i)).c_str(), VS, FS, most, sizeof(Seed), FxDraw::FX_QUAD);
			if (g == nullptr) {
				Kill();
				failed = true;
				return false;
			}
			std::vector<Seed> seeds(most);
			for (Seed& s: seeds) s = {unit(random), unit(random), unit(random), unit(random)};
			FxDraw::UploadFx(*g, seeds.data(), 0, most);
			gl.push_back(std::move(g));
		}
		return true;
	}

	void Paint(const DrawContext& ctx, const float3& look) {
		const CameraFacts& cam = ctx.facts.Camera();
		for (size_t i = 0; i < layers.size(); ++i) {
			const Layer& d = layers[i];
			const int n = CountAt(d, scale);
			if (n <= 0) continue;
			using namespace GL::State;
			auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_SRC_ALPHA, d.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA),
				DepthTest(GL_TRUE), DepthFunc(GL_LEQUAL), DepthMask(GL_FALSE), Culling(GL_FALSE));
			const float h = d.low ? BOX_LOW : BOX_H;
			const bool spot = d.box > 0.0f;
			const float wide = spot ? d.box : BOX_W;
			float3 at = spot ? float3(d.at[0], ctx.view.GroundHeight(d.at[0], d.at[1]), d.at[1]) : look;
			at.y = Core::TerrainView::WeatherBase(at.y, d.lift);
			Shader::IProgramObject& sh = *gl[i]->shader;
			sh.Enable();
			sh.SetUniformMatrix4x4("viewProj", false, &cam.viewProj.m[0]);
			sh.SetUniform("camRight", cam.right.x, cam.right.y, cam.right.z);
			sh.SetUniform("camUp", cam.up.x, cam.up.y, cam.up.z);
			sh.SetUniform("time", clock);
			sh.SetUniform("boxMin", at.x - wide * HALF, at.y - (d.low ? UNDER_LOW : h * UNDER_SHARE), at.z - wide * HALF);
			sh.SetUniform("boxSize", wide, h, wide);
			sh.SetUniform("spot", spot ? 1 : 0);
			sh.SetUniform("feather", spot ? 0 : 1);
			sh.SetUniform("fall", d.fall[0], d.fall[1], d.fall[2]);     // DESIGN: x, y, z
			sh.SetUniform("sway", d.sway);
			sh.SetUniform("size", d.size);
			sh.SetUniform("stretch", d.stretch);
			sh.SetUniform("color", d.rgb[0], d.rgb[1], d.rgb[2], d.alpha * fade);   // DESIGN: the channels
			FxDraw::DrawFx(*gl[i], n);
			sh.Disable();
		}
	}

	std::vector<Layer> layers;
	std::vector<std::unique_ptr<FxDraw::FxGl>> gl;
	spring_time last;
	float clock = 0.0f, nextPoll = 0.0f, fade = 0.0f, scale = 1.0f;
	bool started = false, allowed = true, failed = false;
};

} // namespace

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(Weather, 7400, WeatherRule)

} // namespace KT1
