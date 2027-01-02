/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: FxFields (version 1), EFFECTS family: shields, cloaks, the extras of a blast and the depth charge looks
// (LUA-FREE D14).
//
// Replaces:   the draw halves of LuaRules/Gadgets/fx_blasts, fx_depth, fx_shields and fx_cloak with LuaRules/depth_fx,
//             cfx_particles_gl4, cfx_switches and LuaUI/fx/shield_fx, gl4_mesh
// Switch:     mod option kt1_fxfields, family kt1_fam_effects. Unsynced: draw only.
// Data:       data/kt1/fxfields.json (optional), fxroster; gamedata/cmb_values look.shield_impact_life
// Reads:      display events (FxEvents; Shields: ShieldState, ShieldHit), the snapshots WeaponFx, UnitDefFx, UnitFxSample and
//             ShotSample, DrawView
// Draws:      World. Genesis: the events since the last drawn frame
// Calls:      UnitFx::Blast and FxBuild::Hit for each drawn blast
// Lua:        Spring.KT1.FxFields (FxFieldsApi.h), for the dev scenes
// Doc:        game-build docs/engine/rules/fxfields.md

#include "Game/KT1/Draw/FxFields/FxFieldsSystem.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string_view>

#include "Game/Camera.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Core/IntelCoverage/FieldReach.h"
#include "Game/KT1/Core/UnitAnim/SonarPulse.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/FxBuild/FxBuildApi.h"
#include "Game/KT1/Draw/FxCommon/FxRoster.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/FxFields/FxFieldsApi.h"
#include "Game/KT1/Draw/UnitFx/PadFx.h"
#include "Game/KT1/Draw/UnitFx/UnitFxApi.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Rendering/GL/SceneTarget.h"
#include "Rendering/GlobalRendering.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace FxFields {
namespace {

using KT1::FxDraw::ParticlePoolConfig;
using KT1::FxDraw::Switch;
using KT1::FxDraw::SwitchState;

constexpr const char* NAME = "FxFields";
constexpr int DRAW_ORDER = 6550;             // DESIGN: under the unit effects, as the gadgets' layers 10 and 11 lay under 101
constexpr size_t EVENTS_MAX = 4096;          // DESIGN: events kept while no frame is drawn
constexpr float VIEW_GROW = 1.1f, CLOAK_VIEW = 1.5f;   // DESIGN: of the drawn radius
constexpr int32_t CLOAK_SEEDS = 61;          // DESIGN: fx_cloak.lua
constexpr std::string_view BREAKER = "shieldbreaker";  // DESIGN: the look whose hits ripple more (fx_looks/shieldbreaker.lua)
constexpr uint8_t BREAKER_RIPPLES = 2;       // DESIGN: its ripple 2.2, rounded

ParticlePoolConfig PoolOf(int max, const char* look, const char* texture = "", int frames = 1) {
	ParticlePoolConfig c;
	c.max = max;
	c.look = look;
	c.texture = texture;
	c.frames = frames;
	return c;
}

bool Limited(const SwitchState& s) { return s.limiting && s.guard; }
bool InView(const Core::Fx::Vec3& p, float r) { return camera->InView(float3(p.x, p.y, p.z), r); }
Core::Fx::Vec3 Of(const float3& v) { return {v.x, v.y, v.z}; }

} // namespace

System::System(): Rule({NAME, 1, false, "fx_blasts, fx_depth, fx_shields, fx_cloak (draw halves)", false, true}) {}

Data::Report System::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return Data::ParseInto(text, strictness, config);
}

const char* System::Name() const { return NAME; }
unsigned System::Phases() const { return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::World); }
int System::Order() const { return DRAW_ORDER; }
bool System::Active() const { return Enabled() && SwitchMode() == Mode::On; }
void System::PushLua(lua_State* L) { PushFxFieldsBridge(L); }

System* System::Running() {
	auto* s = static_cast<System*>(Registry::Get().Find(NAME));
	return (s != nullptr && s->Enabled()) ? s : nullptr;
}

template<class T> void System::Hear() {
	DisplaySink::Listen<T>([this](const T& m) {
		if (Enabled() && events.size() < EVENTS_MAX) events.emplace_back(m);
	});
}

void System::Start() {
	if (Looks::FrontEnd()) return;
	roster = Data::Load<KT1::FxDraw::RosterConfig>("fxroster");
	if (const Data::Node* look = HudData::Combat().Find("look"); look != nullptr) {
		float life = 0.0f;
		const Data::Node* n = look->Find("shield_impact_life");
		if (n != nullptr && n->kind == Data::Node::Kind::Number) Data::ReadNumber(n->text, life);
		if (life > 0.0f) config.shields.ripple_life_s = life;
	}
	KT1::FxDraw::View().Init({});
	DrawPhases::Add(this);
	Hear<Core::Fx::Blast>();
	Hear<Core::Fx::DepthHit>();
	Hear<Core::Fx::DepthIntercept>();
	Hear<Core::Fx::DepthLaunch>();
	Hear<Core::Fx::ShieldState>();
	Hear<Core::Fx::ShieldHit>();
}

void System::ConfigReloaded() { Kill(); }
void System::Resumed() { lastStep = -1; }

void System::Kill() {
	for (auto& r: blastRenderers) r.Kill();
	for (auto& r: depthRenderers) r.Kill();
	shieldRenderer.Kill();
	cloakRenderer.Kill();
	shields = {};
	cloaks = {};
	blasts = {};
	depth = {};
	pings.clear();
	events.clear();
	mayCloak.clear();
	clock = {};
	lastStep = -1;
	prepared = failed = blastsOn = depthOn = shieldsOn = cloaksOn = false;
}

bool System::Prepare(const DrawView& view) {
	if (prepared) return true;
	const auto* defs = view.Snapshots<Core::Fx::UnitDefFx>();
	if (failed || !Core::Rate::IsSet() || defs == nullptr || !defs->Ready()) return false;
	const BlastConfig& b = config.blasts;
	struct Make { KT1::FxDraw::ParticlePool& pool; ParticlePoolConfig textured; };
	const Make pools[BLAST_POOLS] = {{blasts.smoke, PoolOf(b.smoke_max, "smoke", "bitmaps/sp_fx/fx3_puff.png", 8)},   // DESIGN: frames
		{blasts.fire, PoolOf(b.fire_max, "smoke", "bitmaps/sp_fx/fx3_explosion.png", 16)},                          // DESIGN: frames
		{blasts.bubble, PoolOf(b.bubble_max, "bubble")}, {blasts.spark, PoolOf(b.spark_max, "spark", "bitmaps/sp_fx/fx2_spark.png")}};
	static constexpr const char* NAMES[BLAST_POOLS] = {"FxFields.smoke", "FxFields.fire", "FxFields.bubble", "FxFields.spark"};
	blastsOn = true;
	for (int i = 0; i < BLAST_POOLS; ++i) {
		ParticlePoolConfig c = pools[i].textured;
		KT1::FxDraw::InitPool(pools[i].pool, c);
		if (blastRenderers[i].Init(NAMES[i], c, true)) continue;
		c.texture.clear();
		c.frames = 1;
		const bool fire = i == 1;
		if (fire) c.max = 0;                 // no sprite, no fire
		KT1::FxDraw::InitPool(pools[i].pool, c);
		blastsOn = (fire || blastRenderers[i].Init(NAMES[i], c)) && blastsOn;
	}
	const DepthConfig& d = config.depth;
	const ParticlePoolConfig depthPools[] = {PoolOf(d.glow_max, "glow"), PoolOf(d.bubble_max, "bubble"), PoolOf(d.spark_max, "spark"),
		PoolOf(d.smoke_max, "smoke")};
	static constexpr const char* DEPTH[] = {"FxFields.depth.glow", "FxFields.depth.bubble", "FxFields.depth.spark", "FxFields.depth.smoke"};
	depthOn = true;
	for (int i = 0; i < static_cast<int>(DepthPool::Count); ++i) {
		KT1::FxDraw::InitPool(depth.pools[i], depthPools[i]);
		depthOn = depthRenderers[i].Init(DEPTH[i], depthPools[i]) && depthOn;
	}
	InitShields(shields, config.shields, view.UnitCapacity());
	InitCloaks(cloaks, config.cloak, view.UnitCapacity());
	shieldsOn = shieldRenderer.Init(config.shields);
	cloaksOn = cloakRenderer.Init(config.cloak);
	if (!blastsOn || !depthOn || !shieldsOn || !cloaksOn) LOG_L(L_WARNING, "[KT1] FxFields: parts off: blasts %d depth %d shields %d cloaks %d",
		blastsOn, depthOn, shieldsOn, cloaksOn);
	ReadShieldLooks(view);
	mayCloak.assign(static_cast<size_t>(defs->Capacity()), 0);
	for (const int id: defs->Ids()) {
		const Core::Fx::UnitDefFx* def = defs->Current(id);
		if (def != nullptr && (def->flags & (Core::Fx::UnitDefFlag::CanCloak | Core::Fx::UnitDefFlag::CloakByDef)) != 0) mayCloak[id] = 1;
	}
	prepared = true;
	return true;
}

void System::ReadShieldLooks(const DrawView& view) {
	const auto* weapons = view.Snapshots<Core::Fx::WeaponFx>();
	if (weapons == nullptr) return;
	shields.ripples.assign(static_cast<size_t>(weapons->Capacity()), 1);
	for (const int id: weapons->Ids()) {
		const Core::Fx::WeaponFx* w = weapons->Current(id);
		if (w != nullptr && std::string_view(w->fxClass) == BREAKER) shields.ripples[id] = BREAKER_RIPPLES;
	}
}

// ---------------------------------------------------------------- events

void System::Genesis(const DrawContext& ctx) {
	if (!Prepare(ctx.view)) return;          // the events wait for the def tables (a shield that came up meanwhile)
	auto& view = KT1::FxDraw::View();
	view.Frame(ctx.facts);
	if (viewer.NeedsClear(view.LocalAllyTeam(), view.FullView(), ctx.facts.Step())) {
		for (auto* pool : {&blasts.smoke, &blasts.spark, &blasts.fire, &blasts.bubble}) KT1::FxDraw::ClearPool(*pool);
		for (auto& pool : depth.pools) KT1::FxDraw::ClearPool(pool);
		shocks.clear();
		pings.clear();
		for (auto& sh : shields.shields.Live(shields.units)) sh.ClearHits();
	}
	clock = KT1::FxDraw::TimeOf(ctx.facts, clock);
	const bool fresh = ctx.facts.Frame() != blasts.frame;
	if (fresh) {
		blasts.frame = ctx.facts.Frame();
		blasts.used = blasts.blastsThisFrame = 0;
	}
	std::vector<Event> now;
	now.swap(events);
	for (const Event& e: now) std::visit([&](const auto& m) { On(m, ctx); }, e);
	const int32_t step = ctx.facts.Step();
	if (step == lastStep) return;
	lastStep = step;
	FollowCharges(ctx);
	ScanCloaks(ctx);
	// owner 2026-12-18: no sonar/radar ping rings (the original shows none); the pulse sound stays in the rules
}

void System::On(const Core::Fx::Blast& m, const DrawContext& ctx) {
	if (!KT1::FxDraw::View().Sees(m.seen)) {
		++blasts.stats.skipView;
		return;
	}
	const auto* weapons = ctx.view.Snapshots<Core::Fx::WeaponFx>();
	const Core::Fx::WeaponFx* w = (weapons != nullptr && m.weaponDef >= 0) ? weapons->Current(m.weaponDef) : nullptr;
	const uint32_t flags = w != nullptr ? w->flags : 0;
	if ((flags & Core::Fx::WeaponFlag::Pooled) != 0) return;   // the shot follower draws its whole impact
	UnitFx::Blast(m.cls, m.pos.x, m.pos.y, m.pos.z, m.weaponDef);
	const bool death = m.cls == Core::Fx::BlastClass::BuildingDeath || m.cls == Core::Fx::BlastClass::ExperimentalDeath;
	if (!death && m.weaponDef >= 0) {
		const Core::Fx::Medium medium = MediumOf(config.blasts, m.pos.y, ctx.view.GroundHeight(m.pos.x, m.pos.z));
		FxBuild::Hit(m.pos.x, m.pos.y, m.pos.z, m.weaponDef, medium == Core::Fx::Medium::Underwater);
	}
	if (!HasExtras(m.cls, flags)) return;
	if ((flags & Core::Fx::WeaponFlag::Charged) == 0 && blastsOn) PlayBlast(m, ctx);
	AddShock(m);
}

// a large blast bends the picture behind it as its front spreads (heat haze and shockwave)
void System::AddShock(const Core::Fx::Blast& m) {
	const auto state = KT1::FxDraw::View().State(Switch::Blasts);
	if (!state.effects || !state.on || Limited(state)) return;
	float radius = 0.0f, life = 0.0f;
	if (m.cls == Core::Fx::BlastClass::Artillery) { radius = 70.0f; life = 0.35f; }                    // DESIGN: elmos, seconds
	else if (m.cls == Core::Fx::BlastClass::BuildingDeath) { radius = 150.0f; life = 0.6f; }           // DESIGN
	else if (m.cls == Core::Fx::BlastClass::ExperimentalDeath) { radius = 420.0f; life = 1.1f; }       // DESIGN
	if (radius <= 0.0f || shocks.size() >= MAX_SHOCKS) return;
	shocks.push_back({m.pos.x, m.pos.y, m.pos.z, radius, clock.now, life});
}

// the lens needs the picture behind it: on Low, without the switch or under the guard there is none, and the POP does without
bool BubbleAllowed() {
	const auto& view = KT1::FxDraw::View();
	const auto state = view.State(Switch::Abilities);
	return state.effects && state.on && !Limited(state) && !view.State(Switch::Cloak).limiting && view.Scale() >= 1.0f;   // DESIGN: Medium
}

bool System::GatherShocks() {
	const auto state = KT1::FxDraw::View().State(Switch::Blasts);
	const bool on = state.effects && state.on && !Limited(state);
	std::erase_if(shocks, [&](const Shock& s) {
		return clock.now - s.born >= s.life || !on || !DrawSight::PosSeen(s.x, s.y, s.z);
	});
	auto& list = cloaks.instances;
	bool any = false;
	for (const Shock& s: shocks) {
		if (!cloaksOn || static_cast<int32_t>(list.items.size()) >= list.max) break;
		const float age = std::max(clock.now - s.born, 0.0f) / s.life;
		const float r = s.radius * (0.15f + 0.85f * age);   // DESIGN: starts small
		if (!camera->InView(float3(s.x, s.y, s.z), r)) continue;
		list.items.push_back({{s.x, s.y, s.z, r},
			{r * 0.6f, SHOCK_MODE, 1.0f - age, 0.0f},   // DESIGN: flat
			{s.colour[0], s.colour[1], s.colour[2], 1.0f}});   // DESIGN: red, green, blue
		any = true;
	}
	return any;
}

// the part of the screen a sphere covers; false: it reaches round the camera, take the whole
bool PartOf(const float3& at, float radius, ScreenPart& out) {
	const float dist = camera->GetPos().distance(at);
	if (dist < radius * 3.0f) return false;
	const auto view = sceneTarget.DrawRect();   // the pixels drawn to, fewer than the window's with KT1SceneShare
	const int w = view[2], h = view[3];
	const float3 mid = camera->CalcViewPortCoordinates(at) * (static_cast<float>(h) / static_cast<float>(globalRendering->viewSizeY));
	const float r = radius / dist * 0.5f * static_cast<float>(h) / camera->GetTanHalfFov() * 1.2f + 4.0f;   // DESIGN: some room
	const int x0 = std::clamp(static_cast<int>(mid.x - r), 0, w), x1 = std::clamp(static_cast<int>(mid.x + r), 0, w);
	const int y0 = std::clamp(static_cast<int>(mid.y - r), 0, h), y1 = std::clamp(static_cast<int>(mid.y + r), 0, h);
	out = {x0, y0, x1 - x0, y1 - y0};
	return true;
}

bool System::GatherLenses() {
	lensParts.clear();
	if (!cloaksOn || !BubbleAllowed()) return false;
	auto& list = cloaks.instances;
	bool any = false, whole = false;
	for (const UnitFx::PadInstance& end: UnitFx::PadEnds()) {
		if (static_cast<int32_t>(list.items.size()) >= list.max) break;
		UnitFx::PadLens lens;
		if (!UnitFx::LensOf(end, lens)) continue;
		const float3 at(lens.at[0], lens.at[1], lens.at[2]);
		const float reach = std::max(lens.radius, lens.height);
		if (!camera->InView(at, reach)) continue;
		ScreenPart part;
		if (!PartOf(at, reach, part)) whole = true;
		else if (part.w > 0 && part.h > 0) lensParts.push_back(part);
		else continue;
		list.items.push_back({{at.x, at.y, at.z, lens.radius}, {lens.height, BUBBLE_MODE, lens.amount, lens.rim},
			{end.colour[0], end.colour[1], end.colour[2], 1.0f}});
		any = true;
	}
	if (whole) lensParts.clear();
	return any;
}

// a working sonar's pulse leaves on the step Core::SonarPulse::Due says (the rules raise the sound on the same step)
void System::ScanPings(const DrawContext& ctx) {
	const auto* samples = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	if (samples == nullptr || !cloaksOn) return;
	const int32_t period = Core::SonarPulse::PeriodSteps(Core::Rate::StepsPerSecond());
	UnitView u;
	for (const int id: ctx.view.UnitIds()) {
		if (pings.size() >= MAX_PINGS) break;
		const Core::Fx::UnitFxSample* s = samples->Current(id);
		if (s == nullptr || (s->flags & Core::Fx::UnitFlag::SonarWorks) == 0 || !Core::SonarPulse::Due(lastStep, id, true, period)) continue;
		if (!ctx.view.Unit(id, u) || !u.inLos || u.hidden) continue;
		const auto who = ctx.view.Viewer();
		pings.push_back({u.drawPos.x, u.drawPos.y, u.drawPos.z, clock.now, id, who.allyTeam, who.fullView});
	}
}

bool System::GatherPings(const DrawContext& ctx) {
	const auto who = ctx.view.Viewer();
	std::erase_if(pings, [&](const Ping& p) {
		UnitView u;
		return clock.now < p.born || clock.now - p.born >= Core::SonarPulse::RING_LIFE_S
			|| who.allyTeam != p.observer || who.fullView != p.fullView
			|| !ctx.view.Unit(p.unit, u) || !u.inLos || u.hidden;
	});
	auto& list = cloaks.instances;
	bool any = false;
	for (const Ping& p: pings) {
		if (!cloaksOn || static_cast<int32_t>(list.items.size()) >= list.max) break;
		const float age = Core::SonarPulse::RingAge(clock.now - p.born, Core::SonarPulse::RING_LIFE_S);
		const float r = Core::SonarPulse::RingRadius(PING_RADIUS, age);
		if (!camera->InView(float3(p.x, p.y, p.z), r)) continue;
		list.items.push_back({{p.x, p.y, p.z, r}, {Core::SonarPulse::RING_HEIGHT, PING_MODE, Core::SonarPulse::RingAmount(age), 0.0f},
			{0.55f, 0.85f, 1.0f, 1.0f}});   // DESIGN: flat, cool blue-green
		any = true;
	}
	return any;
}

void System::PlayBlast(const Core::Fx::Blast& m, const DrawContext& ctx) {
	BlastStats& st = blasts.stats;
	const int cls = static_cast<int>(m.cls) - 1;
	++st.blasts;
	if (cls < 0 || cls >= BLAST_CLASSES) return;
	if (!InView(m.pos, config.blasts.view_pad + config.blasts.classes[cls].smoke_size * 2.0f)) {   // DESIGN: twice the size
		++st.skipView;
		return;
	}
	const SwitchState s = KT1::FxDraw::View().State(Switch::Blasts);
	const KT1::FxDraw::FactionLook& faction = KT1::FxDraw::LookOfFaction(roster, m.faction);
	BlastView v{s.effects, s.on, s.limiting, s.guard, ctx.facts.Camera().pos.distance(float3(m.pos.x, m.pos.y, m.pos.z)), faction.hit_smoke};
	const Core::Fx::Medium medium = MediumOf(config.blasts, m.pos.y, ctx.view.GroundHeight(m.pos.x, m.pos.z));
	BlastPlan plan = PlanBlast(config.blasts, m.cls, m.family, medium, v);
	if (plan.skipped != nullptr) {
		const std::string_view why = plan.skipped;
		++(why == "guard" ? st.skipGuard : why == "switch" ? st.skipSwitch : why == "far" ? st.skipFar : st.skipOff);
		return;
	}
	if (++blasts.blastsThisFrame > config.blasts.blasts_per_frame) {
		++st.skipCap;
		return;
	}
	const bool death = m.cls == Core::Fx::BlastClass::BuildingDeath || m.cls == Core::Fx::BlastClass::ExperimentalDeath;
	plan.fire = death || !FxBuild::CriteriaOn();
	blasts.random.SeedFrom(std::bit_cast<uint32_t>(m.pos.x), std::bit_cast<uint32_t>(m.pos.z), static_cast<uint32_t>(clock.step));
	EmitBlast(blasts, config.blasts, m, plan, medium, faction, clock.now, ctx.facts.Frame());
}

bool System::DepthAllowed(const Core::Fx::Vec3& at, bool seen) const {
	const SwitchState s = KT1::FxDraw::View().State(Switch::Blasts);
	return depthOn && s.effects && s.on && !Limited(s) && seen && InView({at.x, std::max(at.y, 0.0f), at.z}, config.depth.view_pad);
}

void System::On(const Core::Fx::DepthHit& m, const DrawContext& ctx) {
	++depth.stats.hits;
	if (!DepthAllowed(m.pos, KT1::FxDraw::View().Sees(m.seen))) {
		++depth.stats.skipped;
		return;
	}
	HitPlan(config.depth, m.pos, ctx.view.GroundHeight(m.pos.x, m.pos.z), m.tier, depth.random, depth.plan);
	EmitDepth(depth, config.depth, clock.now, ctx.facts.Frame());
}

void System::On(const Core::Fx::DepthIntercept& m, const DrawContext& ctx) {
	++depth.stats.intercepts;
	if (!DepthAllowed(m.pos, KT1::FxDraw::View().Sees(m.seen))) {
		++depth.stats.skipped;
		return;
	}
	InterceptPlan(config.depth, m.hasFrom != 0 ? &m.from : nullptr, m.pos, ctx.view.GroundHeight(m.pos.x, m.pos.z), depth.random, depth.plan);
	EmitDepth(depth, config.depth, clock.now, ctx.facts.Frame());
}

void System::On(const Core::Fx::DepthLaunch& m, const DrawContext& ctx) {
	++depth.stats.launches;
	if (DepthMediumOf(config.depth, m.pos.y, ctx.view.GroundHeight(m.pos.x, m.pos.z)) == DepthMedium::Under) return;   // a sub's
	if (m.pos.y > 0.0f) depth.charges.push_back({m.projectile, m.pos});
	if (!DepthAllowed(m.pos, KT1::FxDraw::View().Sees(m.seen))) return;
	LaunchPlan(config.depth, m.pos, depth.random, depth.plan);
	EmitDepth(depth, config.depth, clock.now, ctx.facts.Frame());
}

// a ship's charge on its way to the water: the splash where it goes in
void System::FollowCharges(const DrawContext& ctx) {
	if (depth.charges.empty()) return;
	const auto* shots = ctx.view.Snapshots<Core::Fx::ShotSample>();
	std::erase_if(depth.charges, [&](const FollowedCharge& f) {
		const Core::Fx::ShotSample* s = shots != nullptr ? shots->Current(f.projectile) : nullptr;
		if (s == nullptr) return true;
		if (s->pos.y > config.depth.entry_height) return false;
		++depth.stats.entries;
		if (DepthAllowed({s->pos.x, 0.0f, s->pos.z}, DrawSight::PosSeen(s->pos.x, 0.0f, s->pos.z)))
			EntryPlan(config.depth, s->pos.x, s->pos.z, depth.random, depth.plan);
		return true;
	});
	EmitDepth(depth, config.depth, clock.now, ctx.facts.Frame());
}

void System::On(const Core::Fx::ShieldState& m, const DrawContext& ctx) {
	Core::Fx::ShieldState e = m;
	if (m.up >= 0 && !shields.units.Has(m.unit)) {
		UnitView u;
		const auto* defs = ctx.view.Snapshots<Core::Fx::UnitDefFx>();
		if (ctx.view.Unit(m.unit, u)) {
			if (const Core::Fx::UnitDefFx* def = defs != nullptr ? defs->Current(u.defId) : nullptr) e.faction = def->faction;
		}
		std::string named;                    // the test scenes' override
		if (ctx.view.UnitRulesParamText(m.unit, "fx_faction", named)) {
			using Core::Fx::Faction;
			e.faction = named == "arachnid" ? Faction::Arachnid : named == "gry" ? Faction::Grey
				: named == "hadean" ? Faction::Hadean : Faction::Human;
		}
	}
	OnShieldState(shields, config.shields, e, clock.now);
}

void System::On(const Core::Fx::ShieldHit& m, const DrawContext& ctx) {
	const Core::DenseIndex::Slot at = shields.units.SlotOf(m.unit);
	UnitView u;
	const SwitchState s = KT1::FxDraw::View().State(Switch::Shields);
	if (at == Core::DenseIndex::NONE || !s.on || !s.effects || !ctx.view.Unit(m.unit, u) || !u.inLos || u.hidden) return;
	const Shield& sh = shields.shields[at];
	const ShieldAxes axes{Of(u.axisX), Of(u.axisY), Of(u.axisZ)};
	const auto centre = ShieldCentre(sh, Of(u.drawPos), Of(u.drawMidPos), axes);
	const bool known = m.weaponDef >= 0 && m.weaponDef < static_cast<int32_t>(shields.ripples.size());
	const int ripples = known ? shields.ripples[m.weaponDef] : 1;
	if (ripples > 1) ++shields.stats.breaker;
	if (!OnShieldHit(shields, config.shields, m.unit, clock.now)) return;
	int shown = 0;
	for (int i = 0; i < ripples; ++i) {
		if (Limited(s) || !KT1::FxDraw::View().Admit(Core::Fx::Priority::Shield)) ++shields.stats.skipped;
		else ++shown;
	}
	AddPatch(shields, config.shields, m.unit, m.pos, centre, clock.now, shown, axes);
}

// ---------------------------------------------------------------- cloaks

void System::ScanCloaks(const DrawContext& ctx) {
	if (clock.simNow < cloaks.nextScan && cloaks.nextScan - clock.simNow <= config.cloak.scan_s) return;
	cloaks.nextScan = clock.simNow + config.cloak.scan_s;
	const auto* samples = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	if (samples == nullptr) return;
	const SwitchState s = KT1::FxDraw::View().State(Switch::Cloak);
	std::vector<int> gone;
	for (const int id: cloaks.units.SlotIds())
		if (!ctx.view.Alive(id)) gone.push_back(id);
	for (const int id: gone) ForgetCloak(cloaks, id);
	UnitView u;
	for (const int id: ctx.view.UnitIds()) {
		if (!ctx.view.Unit(id, u) || u.defId < 0) continue;
		const Core::Fx::UnitFxSample* sample = samples->Current(id);
		if (sample == nullptr) continue;
		const bool inField = (sample->flags & Core::Fx::UnitFlag::InCloakField) != 0;   // 12-006: the field's look on any unit in it
		const bool mayOwn = u.defId < static_cast<int>(mayCloak.size()) && mayCloak[u.defId] != 0;
		if (!mayOwn && !inField && cloaks.units.SlotOf(id) == Core::DenseIndex::NONE) continue;   // a unit that left the field is still tracked, to fade
		const bool own = mayOwn && (sample->flags & Core::Fx::UnitFlag::Cloaked) != 0;
		const bool cloaked = Core::IntelCoverage::CloakShown(own, inField);
		const Core::DenseIndex::Slot at = cloaks.units.SlotOf(id);
		if (at == Core::DenseIndex::NONE) {
			TrackCloak(cloaks, id, cloaked, clock.simNow, config.cloak);
			continue;
		}
		Cloak& c = cloaks.cloaks[at];
		if (SetCloaked(c, clock.simNow, cloaked) != CloakChange::Decloak) continue;
		c.flash = s.on && !s.limiting;
		++(c.flash ? cloaks.stats.flashes : cloaks.stats.skipped);
	}
}

bool System::GatherCloaks(const DrawContext& ctx) {
	auto& list = cloaks.instances;
	list.items.clear();
	if (!cloaksOn || !KT1::FxDraw::View().State(Switch::Cloak).on) return false;
	const KT1::FxDraw::FxView& v = KT1::FxDraw::View();
	const auto* samples = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	bool haze = false;
	UnitView u;
	for (Core::DenseIndex::Slot i = 0; i < cloaks.units.Size() && static_cast<int32_t>(list.items.size()) < list.max; ++i) {
		const int id = cloaks.units.IdOf(i);
		if (!ctx.view.Unit(id, u) || u.hidden || !u.inLos) continue;
		const Relation rel = RelationOf(u.team, u.allyTeam, v.LocalTeam(), v.LocalAllyTeam(), v.FullView());
		const CloakDrawing d = DrawingOf(config.cloak, cloaks.cloaks[i], clock.now, rel, rel != Relation::Enemy || u.inLos);
		if (d.mode == CloakMode::None || !camera->InView(u.drawPos, u.radius * CLOAK_VIEW)) continue;
		const Core::Fx::UnitFxSample* s = samples != nullptr ? samples->Current(id) : nullptr;
		const float h = s != nullptr ? s->height : u.radius;
		float team[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DESIGN: red, green, blue, alpha
		ctx.view.TeamColour(u.team, team);
		list.items.push_back({{u.drawPos.x, u.drawPos.y + h * 0.5f, u.drawPos.z, u.radius * 1.3f},   // DESIGN: fx_cloak.lua
			{std::max(h * 0.8f, u.radius * 0.7f), static_cast<float>(d.mode), d.amount,              // DESIGN: fx_cloak.lua
				static_cast<float>(id % CLOAK_SEEDS) / static_cast<float>(CLOAK_SEEDS)}, {team[0], team[1], team[2], 1.0f}});   // DESIGN: red, green, blue
		haze = haze || d.mode == CloakMode::Haze;
		if (d.mode == CloakMode::Haze) ++cloaks.stats.haze;
		else if (d.mode == CloakMode::Outline) ++cloaks.stats.outline;
	}
	cloaks.stats.drawn = static_cast<uint32_t>(list.items.size());
	return haze;
}

// ---------------------------------------------------------------- drawing

void System::GatherShields(const DrawContext& ctx) {
	auto& list = shields.instances;
	list.items.clear();
	shields.texels.clear();
	shields.stats.drawn = 0;
	if (!shieldsOn || shields.hidden || KT1::FxDraw::View().Scale() <= 0.0f) return;
	const bool detail = KT1::FxDraw::View().State(Switch::Shields).on;
	UnitView u;
	for (Core::DenseIndex::Slot i = 0; i < shields.units.Size() && static_cast<int32_t>(list.items.size()) < list.max; ++i) {
		const Shield& sh = shields.shields[i];
		if (!sh.up || !ctx.view.Unit(shields.units.IdOf(i), u) || !u.inLos || u.hidden) continue;
		float team[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DESIGN: red, green, blue, alpha
		ctx.view.TeamColour(u.team, team);
		const ShieldPlace place{Of(u.drawPos), Of(u.drawMidPos), u.radius, {team[0], team[1], team[2]},   // DESIGN: red, green, blue
			{Of(u.axisX), Of(u.axisY), Of(u.axisZ)}};
		ShieldInstance o = PackShield(config.shields, sh, place, clock.now, detail);
		if (!camera->InView(float3(o.posRad[0], o.posRad[1], o.posRad[2]), o.posRad[3] * VIEW_GROW)) continue;   // DESIGN: x, y, z, radius
		if (detail) PackHits(config.shields, sh, clock.now, shields.texels, o);
		list.items.push_back(o);
	}
	shields.stats.drawn = static_cast<uint32_t>(list.items.size());
	if (!list.items.empty()) ++shields.stats.draws;
}

void System::World(const DrawContext& ctx) {
	if (!prepared) return;
	if (blastsOn) {
		KT1::FxDraw::ParticlePool* const pools[BLAST_POOLS] = {&blasts.smoke, &blasts.fire, &blasts.bubble, &blasts.spark};
		for (int i = 0; i < BLAST_POOLS; ++i)
			if (!pools[i]->slots.empty()) blastRenderers[i].Draw(*pools[i], ctx.facts, clock.now);
	}
	GatherShields(ctx);
	shieldRenderer.Draw(shields.instances, shields.texels, ctx.facts, clock.now);
	if (depthOn) {
		for (const DepthPool p: {DepthPool::Smoke, DepthPool::Bubble, DepthPool::Spark, DepthPool::Glow}) {
			const int i = static_cast<int>(p);
			depthRenderers[i].Draw(depth.pools[i], ctx.facts, clock.now);
		}
	}
	GatherCloaks(ctx);   // cloaks never refract: the original draws a translucent skin (owner 2026-12-19)
	const bool haze = GatherShocks(), lenses = GatherLenses();
	if (haze) lensParts.clear();   // a blast's front bends more: the whole screen is copied
	// GatherPings: off, owner 2026-12-18 (see ScanPings)
	const bool refract = (haze || lenses) && !KT1::FxDraw::View().State(Switch::Cloak).limiting;
	if (refract) ++cloaks.stats.refract;
	cloakRenderer.Draw(cloaks.instances, ctx.facts, clock.now, refract, lensParts);
}

void System::Draw(const DrawContext& ctx) {
	if (ctx.phase == DrawPhase::Genesis) Genesis(ctx);
	else World(ctx);
}

} // namespace FxFields

KT1_REGISTER_SYSTEM(FxFields, 6550, FxFields::System)   // DESIGN: run order, under UnitFx

} // namespace KT1
