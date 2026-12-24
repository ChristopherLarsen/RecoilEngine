/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: FxLights (version 1). Muzzle-flash lights: the engine's dynamic map and model lights and an additive
// glow on the ground for each new shot (LUA-FREE D04). The rules are LightList.h.
//
// Replaces:   LuaRules/Gadgets/gfx_fx_lights.lua (with LuaUI/fx/muzzle.lua; the test-only LuaUI/fx/spin_probe.lua has
//             no native form). That gadget stands down when this rule is on.
// Switch:     mod option kt1_fxlights (empty: the family's, kt1_fam_effects), default off. Unsynced: draw only.
// Config:     data/kt1/fxlights.json (LightsConfig). Player settings: KardashevFxLights (off: no new flash, the lights
//             showing go dark, the glows are not drawn), KardashevFxGuardLimiting "1" (no new flash), both read twice a
//             second of wall time, so a paused game follows them.
// Reads:      FrameFacts, the ShotStart and Impact (21-018: explosion flashes) display events and the WeaponFx and UnitFxSample snapshots (the fxevents system
//             must be on). No Sim/ include.
// Draws:      Genesis: the shots since the last drawn frame; WorldPreUnit: the glows
// Test:       mod option fxopt_test=1: the gadget's [FXLIGHT] counter line every 5 s and KardashevFxLightStats
// Timer:      KT1::FxLights
// Doc:        game-build docs/engine/rules/fxlights.md

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "System/TimeProfiler.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Core/SimHost/DisplayQueue.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"
#include "Game/KT1/Draw/FxCommon/FxRender.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/FxLights/LightList.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Rule.h"
#include "Map/BaseGroundDrawer.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/Light.h"
#include "Rendering/GL/LightHandler.h"
#include "Rendering/Units/UnitDrawer.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace FxLights {
namespace {

constexpr const char* NAME = "FxLights";
constexpr int DRAW_ORDER = 6510;                  // DESIGN: docs/engine/families/EFFECTS.spec.json
constexpr size_t SHOTS_WAITING = 4096;            // DESIGN: gfx_fx_lights.lua MAX_SCAN: shots kept for one drawn frame
constexpr int32_t SAMPLES_DUE_S = 10;             // DESIGN: warn when the samples are still missing after this
constexpr float POLL_MS = 500.0f;                 // DESIGN: LuaUI/fx/config.lua poll
constexpr float REPORT_S = 5.0f;                  // DESIGN: gfx_fx_lights.lua: the test line's period
constexpr const char* SWITCH_KEY = "KardashevFxLights";
constexpr const char* LIMITING_KEY = "KardashevFxGuardLimiting";
constexpr const char* STATS_KEY = "KardashevFxLightStats";

struct Waiting { int32_t step = 0; Core::Fx::ShotStart shot; bool hit = false; };   // hit: an explosion at shot.pos
struct Held { uint32_t id = 0; bool map = false; float until = 0.0f; };   // an engine light of ours that is showing

bool ModFlag(const char* key) {
	const auto& options = CGameSetup::GetModOptions();
	const auto at = options.find(key);
	return at != options.end() && at->second == "1";
}

// the setting's text, trimmed and in lower case, as the Lua read it; empty when unset
std::string Setting(const char* key) {
	if (configHandler == nullptr || !configHandler->IsSet(key)) return {};
	std::string v = configHandler->GetString(key);
	std::erase_if(v, [](unsigned char c) { return std::isspace(c) != 0; });
	std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return v;
}

bool InView(const CMatrix44f& viewProj, const Vec3& p) {
	const float4 c = viewProj * float4(p.x, p.y, p.z, 1.0f);
	return c.w > 0.0f && std::fabs(c.x) <= c.w && std::fabs(c.y) <= c.w;
}

GL::LightHandler* HandlerOf(bool map) {
	if (!map) return CUnitDrawer::GetLightHandler();
	return (readMap != nullptr) ? readMap->GetGroundDrawer()->GetLightHandler() : nullptr;
}

} // namespace

class System final : public Rule, public DrawSystem {
public:
	System() : Rule({NAME, 1, false, "LuaRules/Gadgets/gfx_fx_lights.lua", false, false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}
	void ConfigReloaded() override {
		Dim();
		glow.Kill();
		prepared = false;
	}
	void Start() override {
		if (ModFlag("frontend")) return;      // DESIGN: the gadget is off on the front end
		test = ModFlag("fxopt_test");
		DrawPhases::Add(this);
		DisplaySink::ListenRaw(Core::Fx::ShotStart::TYPE, [this](const Core::SimHost::DisplayEvent& e) {
			Waiting w;
			w.step = e.step;
			if (Enabled() && waiting.size() < SHOTS_WAITING && e.Payload(w.shot)) waiting.push_back(w);
		});
		DisplaySink::ListenRaw(Core::Fx::Impact::TYPE, [this](const Core::SimHost::DisplayEvent& e) {
			Core::Fx::Impact hit;
			if (!Enabled() || waiting.size() >= SHOTS_WAITING || !e.Payload(hit)) return;
			Waiting w;
			w.step = e.step;
			w.hit = true;
			w.shot.weaponDef = hit.weaponDef;
			w.shot.pos = hit.pos;
			w.shot.seen = hit.seen;
			waiting.push_back(w);
		});
	}

	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::WorldPreUnit); }
	int Order() const override { return DRAW_ORDER; }
	// still active after a switch-off while lights of ours show, to darken them (a paused game decays none)
	bool Active() const override { return Enabled() || !held.empty(); }
	void Resumed() override {
		Clear();
	}
	void Draw(const DrawContext& ctx) override {
		if (!Enabled()) Clear();
		else if (ctx.phase == DrawPhase::Genesis) Genesis(ctx);
		else DrawGlows(ctx);
	}
	void Kill() override {
		Dim();
		glow.Kill();
		list = {};
		waiting.clear();
		held.clear();
		clock = {};
		prepared = warned = false;
		mapOffers = 0;
		nextPoll = spring_time();
		lastReport = 0;
	}

private:
	void Clear() {
		waiting.clear();
		Dim();
		list.engineLights.clear();
		list.glows.items.clear();
	}

	bool Prepare(const DrawContext& ctx) {
		if (prepared) return true;
		if (!Core::Rate::IsSet()) return false;
		const auto* defs = ctx.view.Snapshots<Core::Fx::WeaponFx>();
		if (defs == nullptr || !defs->Ready()) {
			if (!warned && ctx.facts.Step() > SAMPLES_DUE_S * Core::Rate::StepsPerSecond()) {
				warned = true;
				LOG_L(L_WARNING, "[KT1] FxLights: no weapon samples are published (the fxevents system): no shot flashes");
			}
			return false;
		}
		// muzzle flashes by weapon def id, then the explosion flashes at the id plus `weapons`
		weapons = defs->Capacity();
		list.flashes.assign(static_cast<size_t>(weapons) * 2, {});   // DESIGN: two tables, shots then explosions
		unmoving.assign(static_cast<size_t>(weapons), false);
		for (const int id : defs->Ids()) {
			const Core::Fx::WeaponFx* def = defs->Current(id);
			if (def == nullptr) continue;
			list.flashes[id] = FlashOf(config, *def, Core::Rate::StepSeconds());
			list.flashes[weapons + id] = ImpactFlashOf(config, *def, Core::Rate::StepSeconds());
			// hit-scan projectiles stay at their start and carry the whole beam as their speed (WeaponDef::IsHitScanWeapon)
			unmoving[id] = def->type == Core::Fx::WeaponType::BeamLaser || def->type == Core::Fx::WeaponType::LightningCannon;
		}
		mapLights = std::clamp(configHandler->GetInt("MaxDynamicMapLights"), 0, std::max(config.engine_lights, 0));
		modelLights = std::clamp(configHandler->GetInt("MaxDynamicModelLights"), 0, std::max(config.engine_lights, 0));
		InitLights(list, config, std::max(mapLights, modelLights));
		held.clear();
		drawable = glow.Init("FxLights.glow", KT1::FxDraw::GroundLook::Glow, config.glows_alive, config.quad_lift);
		if (!drawable) LOG_L(L_WARNING, "[KT1] FxLights: ground glow off (the quads cannot be drawn)");
		gate = ZoomGates::Gate(config.gate);
		LOG("[FXLIGHT] ready: engine map lights %d, model lights %d, ground glow %s", mapLights, modelLights,
			drawable ? "on" : "off");
		prepared = true;
		return true;
	}

	// the player's switch and the frame rate guard; switched off, the lights showing go dark at once. Test mode reads them
	// every drawn frame, as the gadget does.
	void Poll() {
		if (!test && spring_gettime() < nextPoll) return;
		nextPoll = spring_gettime() + spring_msecs(POLL_MS);
		const std::string value = Setting(SWITCH_KEY);
		const bool was = on;
		on = value != "0" && value != "false";
		limiting = Setting(LIMITING_KEY) == "1";
		if (was && !on) Clear();
	}

	void Genesis(const DrawContext& ctx) {
		if (!Prepare(ctx)) {
			waiting.clear();
			return;
		}
		Poll();
		const auto& view = KT1::FxDraw::View();
		if (viewer.NeedsClear(view.LocalAllyTeam(), view.FullView(), ctx.facts.Step())) Clear();
		clock = KT1::FxDraw::TimeOf(ctx.facts, clock);
		const float stepS = Core::Rate::StepSeconds();
		const bool nothing = mapLights == 0 && modelLights == 0 && !drawable;
		if (test || (on && !nothing)) {
			// one plan for each sim step's shots, in order
			for (size_t first = 0; first < waiting.size();) {
				const int32_t step = waiting[first].step;
				shots.clear();
				size_t i = first;
				for (; i < waiting.size() && waiting[i].step == step; i++) {
					const Core::Fx::ShotStart& s = waiting[i].shot;
					if (waiting[i].hit) {
						if (HitWanted(ctx, s)) shots.push_back({s.pos, weapons + s.weaponDef});
					} else if (Wanted(ctx, s)) shots.push_back({At(s), s.weaponDef});
				}
				first = i;
				RunStep(ctx, static_cast<float>(step) * stepS, ctx.facts.Step() - step);
			}
		}
		waiting.clear();
		ExpireLights(list, clock.now);
		std::erase_if(held, [&](const Held& h) { return h.until <= clock.now; });
		if (test) Report(ctx.facts.Step());
	}

	// Where the gadget put the flash: it saw a shot one step after it was made and stepped back along the velocity. A
	// moving shot then lands on its first position. A hit-scan shot never moved, so the gadget put its flash one beam
	// length behind the muzzle (ported as it is; correction note D04-1 in docs/engine/families/EFFECTS.md).
	Vec3 At(const Core::Fx::ShotStart& s) const {
		return unmoving[s.weaponDef] ? MuzzleOf(s.pos, s.vel) : s.pos;
	}

	// The ground glow is drawn independently of the engine light's LOS test.
	bool Wanted(const DrawContext& ctx, const Core::Fx::ShotStart& s) const {
		if (s.weaponDef < 0 || s.weaponDef >= weapons || !list.flashes[s.weaponDef].on) return false;
		if (!InView(ctx.facts.Camera().viewProj, s.pos) || !KT1::FxDraw::View().Sees(s.seen)) return false;
		if (s.owner < 0) return true;
		const auto* units = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
		const Core::Fx::UnitFxSample* owner = (units != nullptr) ? units->Current(s.owner) : nullptr;
		return owner == nullptr || JustFired(config, s.pos, s.vel, owner->pos, owner->radius);
	}

	// an explosion in view that the viewer can see
	bool HitWanted(const DrawContext& ctx, const Core::Fx::ShotStart& s) const {
		if (s.weaponDef < 0 || s.weaponDef >= weapons || !list.flashes[weapons + s.weaponDef].on) return false;
		return InView(ctx.facts.Camera().viewProj, s.pos) && KT1::FxDraw::View().Sees(s.seen);
	}

	void RunStep(const DrawContext& ctx, float born, int32_t elapsed) {
		if (shots.empty()) return;
		const uint32_t count = static_cast<uint32_t>(shots.size());
		list.stats.shots += count;
		if (!on) return;
		if (limiting) {
			list.stats.skipped += count;
			return;
		}
		ExpireLights(list, born);        // the engine's slots free by then
		const float3& cam = ctx.facts.Camera().pos;
		const int32_t dropped = PlanFlashes(config, list, shots, static_cast<int32_t>(Core::Rate::Budget30(static_cast<float>(config.glow_budget))), {cam.x, cam.y, cam.z}, list.plan);
		list.stats.dropped += static_cast<uint32_t>(dropped);
		list.stats.merged += count - static_cast<uint32_t>(list.plan.size()) - static_cast<uint32_t>(dropped);
		AddFlashes(list, config, list.plan, born);
		// the list ends with this plan's offers, those of its first entries
		const size_t offers = std::min(list.plan.size(), list.engineLights.capacity());
		mapOffers += static_cast<uint32_t>(std::min(offers, static_cast<size_t>(mapLights)));   // what the gadget counted
		for (size_t j = 0; j < offers; j++) {
			const Light& l = list.engineLights[list.engineLights.size() - offers + j];
			const Flash& f = list.flashes[list.plan[j].weaponDef];
			const auto tail = RemainingLight(f, Core::Rate::StepSeconds(), elapsed);
			if (tail.steps == 0) continue;
			if (static_cast<int>(j) < mapLights) Shine(true, l, f, tail);
			if (static_cast<int>(j) < modelLights) Shine(false, l, f, tail);
		}
	}

	void Shine(bool map, const Light& l, const Flash& f, LightTail tail) {
		GL::LightHandler* handler = HandlerOf(map);
		if (handler == nullptr) return;
		const float3 color(l.color.r * tail.gain, l.color.g * tail.gain, l.color.b * tail.gain);
		const float position[3] = {l.pos.x, l.pos.y, l.pos.z};
		const float decay[3] = {f.decayPerStep, f.decayPerStep, f.decayPerStep};
		const float keep[3] = {1.0f, 1.0f, 1.0f};     // DESIGN: factors of 1; 1 as the decay type: multiply each step
		GL::Light light;
		light.SetPosition(position);
		light.SetDiffuseColor(color);
		light.SetSpecularColor(color * config.light_specular);
		light.SetDiffuseDecayRate(decay);
		light.SetSpecularDecayRate(decay);
		light.SetAmbientDecayRate(keep);
		light.SetDecayFunctionType(keep);
		light.SetRadius(l.radius);
		light.SetTTL(static_cast<unsigned>(tail.steps));
		light.SetPriority(0);            // DESIGN: the gadget's priority below 1 reads as 0
		light.SetIgnoreLOS(false);
		const unsigned id = handler->AddLight(light);
		if (id != static_cast<unsigned>(-1)) held.push_back({id, map, l.born + l.life});
	}

	// the engine decays a light by the sim step, so on a paused game a light stays lit until it is darkened
	void Dim() {
		for (const Held& h : held) {
			GL::LightHandler* handler = HandlerOf(h.map);
			GL::Light* light = (handler != nullptr) ? handler->GetLight(h.id) : nullptr;
			if (light == nullptr) continue;
			const float3 dark(0.0f, 0.0f, 0.0f);
			light->SetDiffuseColor(dark);
			light->SetSpecularColor(dark);
			light->SetAmbientColor(dark);
		}
		held.clear();
	}

	void Report(int32_t step) {
		const LightStats& s = list.stats;
		char text[96];
		std::snprintf(text, sizeof(text), "%u %u %u %u %u", s.shots, s.flashes, s.skipped, mapOffers, s.glows);
		configHandler->SetString(STATS_KEY, text, true);
		const int32_t period = Core::Rate::Every(REPORT_S);
		if (step / period == lastReport) return;
		lastReport = step / period;
		LOG("[FXLIGHT] frame %d on %s limiting %s shots %u flashes %u merged %u engine %u glows %u skipped %u dropped %u", step,
			on ? "true" : "false", limiting ? "true" : "false", s.shots, s.flashes, s.merged, mapOffers, s.glows, s.skipped,
			s.dropped);
	}

	void DrawGlows(const DrawContext& ctx) {
		if (!prepared || !on || !drawable || !ZoomGates::GateOpen(gate)) return;
		glow.Draw(list.glows, ctx.facts, clock.now);
	}

	LightsConfig config;
	LightList list;
	KT1::FxDraw::GroundQuadRenderer glow;
	std::vector<Waiting> waiting;
	std::vector<ShotLight> shots;
	std::vector<Held> held;
	std::vector<bool> unmoving;                   // by weapon def id
	KT1::FxDraw::FxTime clock;
	KT1::FxDraw::EffectView viewer;
	spring_time nextPoll;
	ZoomGates::GateId gate = ZoomGates::NO_GATE;
	int32_t lastReport = 0;
	uint32_t mapOffers = 0;
	int mapLights = 0, modelLights = 0;
	int32_t weapons = 0;
	bool prepared = false, drawable = false, warned = false, test = false, on = true, limiting = false;
};

} // namespace FxLights

KT1_REGISTER_SYSTEM(FxLights, 6510, FxLights::System)   // DESIGN: run order, docs/engine/families/EFFECTS.spec.json

} // namespace KT1
