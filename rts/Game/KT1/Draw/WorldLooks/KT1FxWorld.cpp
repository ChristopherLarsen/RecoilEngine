/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: FxWorld (version 1), WORLDDRAW family: the map's atmosphere, the water switch and the build footprints.
//
// Replaces:   gfx_fx_world.lua, LuaUI/fx/atmosphere.lua, LuaUI/fx/gl4_ground.lua (its frame look). The widget stands down.
// Switch:     mod option kt1_fxworld, family kt1_fam_worlddraw. Unsynced, look only.
// Data:       gamedata/fx_world (a data set without it keeps every map's own atmosphere)
// Player:     KardashevFxAtmosphere, KardashevFxWater (off: the basic water), KardashevFxDecals; the guard skips new footprints.
// Draws:      WorldPreUnit: an outline in the owner's colour under each structure being built
// Doc:        game-build docs/engine/rules/worldlooks.md

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "LookConfig.h"

#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Core/TerrainTypes/TerrainView.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/Camera.h"
#include "Map/Ground.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/GlobalRendering.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "FxWorld";
constexpr float POLL_S = 0.5f;            // DESIGN: seconds between two reads of the settings
constexpr int WATER_DEFAULT = 4;          // DESIGN: bump-mapped water when the player had no other renderer remembered
constexpr int FOOT_MAX = 512;             // DESIGN: footprints alive at once
constexpr float FOOT_ALPHA = 0.8f;        // DESIGN
constexpr float FOOT_LIFT = 2.0f;         // DESIGN: elmos
constexpr int SCAN_EVERY = 4;             // DESIGN: drawn frames between two looks for new footprints
constexpr float HALF_SQUARE = 4.0f;       // REQ OUT-0001: elmos of half a footprint square

struct Sky { float3 fog, sky; float fogStart = 0.0f, fogEnd = 0.0f; };
// RND-002 v7 R6 distance fog: the share of the fog colour rises linearly with depth along the view direction beyond an onset
// just past the camera focus (fog_onset x focus), by fog_slope per fog end of depth, up to fog_cap; the water surface runs
// fog_water_lead_elmos ahead. The engine draws linear fog between start and end (far-plane shares); the fork shaders take depth,
// not eye distance, and cap the share (ISky fogCap, fogWaterLead). Values: gamedata/fx_world (terrain_fog.lua).
struct DistFog { float endElmos = 0.0f, slope = 0.0f, cap = 1.0f, onset = 0.0f, waterLead = 0.0f; };

class FxWorldRule: public Rule, public DrawSystem {
public:
	FxWorldRule(): Rule({NAME, 1, false, "gfx_fx_world", false, true}) {}

	void Start() override { if (!Looks::FrontEnd()) DrawPhases::Add(this); }
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::WorldPreUnit); }
	int Order() const override { return 7440; }   // DESIGN: WORLDDRAW
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	bool ReadsVisibleUnits() const override { return true; }
	void Resumed() override { scanIn = 0; }

	void Draw(const DrawContext& ctx) override {
		const auto now = spring_gettime();
		if (!started || (now - polled).toSecsf() >= POLL_S) {
			if (!started) Begin();
			polled = now;
			Poll();
		}
		Fog();
		Cap(now);
		if (!decals || !drawable) return;
		const float seconds = HudMatch::Seconds();
		Drop(ctx.view);
		if (--scanIn <= 0) {
			scanIn = SCAN_EVERY;
			for (const int id: ctx.facts.VisibleUnits()) Add(ctx.view, id, seconds);
		}
		if (feet.empty()) return;
		quads.items.clear();
		for (const auto& [id, quad]: feet) FxDraw::AddQuad(quads, quad);
		renderer.Draw(quads, ctx.facts, seconds);
	}
	void Kill() override {
		renderer.Kill();
		feet.clear();
		started = drawable = false;
	}

private:
	void Begin() {
		started = true;
		atmosphere = water = -1;
		FxDraw::InitQuads(quads, FOOT_MAX);
		drawable = renderer.Init("FxWorld", FxDraw::GroundLook::Frame, FOOT_MAX, FOOT_LIFT);
		if (const auto& sky = ISky::GetSky()) own = {float3(sky->fogColor), float3(sky->skyColor), sky->fogStart, sky->fogEnd};
		table = HudData::Table("gamedata/fx_world");
	}
	void Poll() {
		const int a = Looks::SettingOn("KardashevFxAtmosphere", true), w = Looks::SettingOn("KardashevFxWater", true);
		const bool requestFog = Looks::SettingOn("KardashevDistanceFog", false);
		if (a != atmosphere || requestFog != distanceFog) {
			distanceFog = requestFog;
			atmosphere = a;
			SetAtmosphere(a == 1);
		}
		if (w != water) {
			const bool first = water < 0;
			water = w;
			if (!first || w == 0) SetWater(w == 1);   // at start an "on" switch keeps the player's renderer as it is
		}
		if (const bool want = Looks::SettingOn("KardashevSky", true); want != skyOn) globalRendering->drawSky = skyOn = want;   // 20-081
		cap = std::atoi(HudMatch::Config("KardashevFrameCap").c_str());
		decals = Looks::SettingOn("KardashevFxDecals", true);
		if (!decals) feet.clear();
	}
	// 20-081: the frame cap: waits out what is left of the frame's share of a second
	void Cap(spring_time now) {
		if (cap > 0 && drawnAt.isTime()) {
			const float left = 1.0f / static_cast<float>(cap) - (now - drawnAt).toSecsf();
			if (left > 0.0f) spring_sleep(spring_secs(left));
		}
		drawnAt = spring_gettime();
	}
	static std::vector<float> Numbers(const Data::Node& node, const char* key) {
		std::vector<float> out;
		if (const auto* list = node.Find(key)) for (const auto& v: list->items) out.push_back(std::strtof(v.text.c_str(), nullptr));
		return out;
	}
	// RND-002 v7 R6: start = focus x (1 + onset), end = start + fog end / slope (share 1 there, capped at fog_cap by the shaders),
	// set every frame: the focus and the far plane move with the zoom.
	void Fog() const {
		// TER-008 v8 R8 (owner 2026-12-05: "Use TER-008"): no distance fog unless KardashevDistanceFog is set (RND-002 v7 R6, a reference fact)
		if (!Core::TerrainView::FogEnabled(atmosphere == 1, distanceFog, distFog.endElmos, distFog.slope)) return;
		const auto& sky = ISky::GetSky();
		const float farPlane = camera != nullptr ? camera->GetFarPlaneDist() : 0.0f;
		if (sky == nullptr || farPlane <= 0.0f) return;
		float focus = CGround::LineGroundCol(camera->GetPos(), camera->GetDir(), farPlane, false);
		if (focus < 0.0f) focus = std::max(0.0f, camera->GetPos().y);   // no ground under the centre: the eye height
		const float startElmos = focus * (1.0f + distFog.onset);
		const float start = startElmos / farPlane, end = (startElmos + distFog.endElmos / distFog.slope) / farPlane;
		sky->fogCap = distFog.cap;
		sky->fogWaterLead = distFog.waterLead;
		if (std::fabs(end - sky->fogEnd) <= end * 1e-3f && std::fabs(start - sky->fogStart) <= 1e-4f) return;
		sky->fogStart = start;
		sky->fogEnd = end;
		globalRendering->drawFog = true;   // the legacy GL fog the unit shader reads (off at load: the maps keep fogStart 1)
	}
	void SetAtmosphere(bool on) {
		const auto& sky = ISky::GetSky();
		if (sky == nullptr) return;
		distFog = {};
		sky->fogCap = 0.0f;          // TER-008 v8 R8: no distance fog (fog off, or a biome without a row); Fog() sets the RND-002 cap when KardashevDistanceFog is on
		sky->fogWaterLead = 0.0f;
		Sky want = own;
		if (table != nullptr) {
			if (const auto shares = Numbers(*table, "shares"); shares.size() == 2) {   // DESIGN: start, end: no distance fog either way (TER-008 v5 R8)
				want.fogStart = shares[0];
				want.fogEnd = shares[1];
			}
			const auto biome = Looks::ReadMapLook().ownBiome;
			const auto* biomes = table->Find("biomes");
			const auto* b = on && biomes != nullptr && !biome.empty() ? biomes->Find(biome.c_str()) : nullptr;
			if (b != nullptr) {
				const auto fog = Numbers(*b, "fog"), tint = Numbers(*b, "tint");
				if (fog.size() == 3) want.fog = {fog[0], fog[1], fog[2]};                // DESIGN: r, g, b
				const auto end = Numbers(*b, "fog_end_elmos"), curve = Numbers(*table, "fog_curve");   // slope, cap, onset, water lead (elmos)
				if (end.size() == 1 && curve.size() == 4 && end[0] > 0.0f && curve[0] > 0.0f) {
					distFog = {end[0], curve[0], curve[1], curve[2], curve[3]};
				}
				if (tint.size() == 3) want.sky = {own.sky.x * tint[0], own.sky.y * tint[1], own.sky.z * tint[2]};   // DESIGN: r, g, b
			}
		}
		sky->fogColor = want.fog;
		sky->skyColor = want.sky;
		sky->fogStart = want.fogStart;
		sky->fogEnd = want.fogEnd;
		// A biome may supply a distance curve even while fog is disabled.
		// Clear legacy fog together with the shader cap when turning it off.
		globalRendering->drawFog = Core::TerrainView::FogEnabled(on, distanceFog, distFog.endElmos, distFog.slope);
		sky->SetUpdated();
	}
	static int Level(const char* key) {
		const auto text = HudMatch::Config(key);
		return text.empty() ? WATER_DEFAULT : std::atoi(text.c_str());
	}
	static void SetWater(bool on) {
		const int now = Level("Water");
		if (on) {
			if (now != 0) return;
			const int kept = Level("KardashevFxWaterLevel");
			Looks::Command("water " + std::to_string(kept == 0 ? WATER_DEFAULT : kept));
		} else if (now != 0) {
			HudMatch::SetConfig("KardashevFxWaterLevel", std::to_string(now));
			Looks::Command("water 0");
		}
	}
	void Add(const DrawView& view, int id, float seconds) {
		if (feet.contains(id) || feet.size() >= FOOT_MAX || Looks::GuardLimits()) return;
		UnitStatus s;
		UnitDefView def;
		if (!view.Status(id, s) || !s.hasBuild || !s.beingBuilt || s.defId == 0 || !view.UnitDefInfo(s.defId, def)) return;
		if (!def.immobile && def.speed > 0.0f) return;
		float hx = def.xsize * HALF_SQUARE, hz = def.zsize * HALF_SQUARE;
		if (s.hasFront && std::fabs(s.front.x) > std::fabs(s.front.z)) std::swap(hx, hz);   // turned a quarter
		float c[4] = {1.0f, 1.0f, 1.0f, 1.0f};
		view.TeamColour(s.team, c);
		feet[id] = {{s.pos.x, s.pos.z, hx, hz}, {c[0], c[1], c[2], FOOT_ALPHA}, {seconds, 0.0f, 1.0f, 0.0f}};   // DESIGN: r, g, b
	}
	// finished, destroyed or out of sight
	void Drop(const DrawView& view) {
		UnitStatus s;
		std::erase_if(feet, [&](const auto& f) { return !view.Status(f.first, s) || !s.hasBuild || !s.beingBuilt; });
	}

	FxDraw::GroundQuadRenderer renderer;
	FxDraw::InstanceList<FxDraw::GroundQuad> quads;
	std::map<int, FxDraw::GroundQuad> feet;
	const Data::Node* table = nullptr;
	Sky own;
	DistFog distFog;
	spring_time polled, drawnAt;
	int atmosphere = -1, water = -1, scanIn = 0, cap = 0;
	bool skyOn = true, distanceFog = false;
	bool started = false, drawable = false, decals = true;
};

} // namespace

KT1_REGISTER_SYSTEM(FxWorld, 7440, FxWorldRule)

} // namespace KT1
