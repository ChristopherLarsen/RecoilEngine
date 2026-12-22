/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: UnitFx (version 1). Unit and world effects: damage smoke and fire, lingering smoke, footfall dust,
// teleport, sacrifice, remnant, falling aircraft, charge glows, damage ticks, trails, structure ambience, craters, burning
// plants, heavy hits and unit wreck darkening (LUA-FREE D03).
//
// Replaces:   LuaRules/Gadgets/gfx_unit_fx.lua. With the rule on the gadget only forwards what other gadgets hand it; in
//             capture mode (kt1_capture) it runs whole with its draws gated.
// Switch:     mod option kt1_unitfx (empty: the family's, kt1_fam_effects), default off. Unsynced: draw only.
// Config:     data/kt1/unitfx.json (UnitFxConfig.h) and data/kt1/fxroster.json (Draw/FxCommon/FxRoster.h)
// Reads:      DrawView, FrameFacts, the EFFECTS family's snapshots (Core/FxEvents/FxSamples.h: the fxevents system must
//             be on) and display events. No Sim/ include.
// Draws:      Genesis: the sim steps since the last drawn frame; World: the particle pools
// Lua:        Spring.KT1.UnitFx (UnitFxApi.h, UnitFxBridge.cpp)
// Timer:      KT1::UnitFx
// Doc:        game-build docs/engine/rules/unitfx.md

#include "Game/KT1/Draw/UnitFx/UnitFxSystem.h"

#include <algorithm>
#include <cstdio>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/Decals/DecalsApi.h"
#include "Game/KT1/Draw/Decals/DecalSystem.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/UnitFx/UnitFxApi.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawWrites.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Rendering/Env/IGroundDecalDrawer.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace UnitFx {
namespace {

constexpr const char* NAME = "UnitFx";
constexpr int DRAW_ORDER = 6600;          // DESIGN: the system's run order is also its place among the draw systems
constexpr size_t ASKS_MAX = 4096;         // DESIGN: events kept while no frame is drawn; later ones are dropped
// the order of gfx_unit_fx.lua DrawWorld: alpha smoke and dust first, additive fire and glows over them
constexpr Pool DRAW_ORDER_OF[] = {Pool::Wreck, Pool::SpriteDust, Pool::SpriteSmoke, Pool::Smoke, Pool::SpriteFire,
	Pool::Glow, Pool::SpriteSpark, Pool::SpriteFlash, Pool::Spark};
static_assert(std::size(DRAW_ORDER_OF) == static_cast<size_t>(Pool::Count));
constexpr const char* BIOMES[] = {"meadow", "tundra", "dunes", "badlands", "ember"};   // DESIGN: our biomes, in gamedata/resources.lua graphics.scars order
constexpr int SCARS_PER_BIOME = 4;        // DESIGN: gamedata/resources.lua graphics.scars

bool IsBasePool(Pool p) { return p == Pool::Smoke || p == Pool::Spark || p == Pool::Glow; }

} // namespace

System::System() : Rule({NAME, 1, false, "LuaRules/Gadgets/gfx_unit_fx.lua", false, false}) {}

Data::Report System::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return Data::ParseInto(text, strictness, config);
}

void System::Start() {
	roster = Data::Load<KT1::FxDraw::RosterConfig>("fxroster");
	KT1::FxDraw::View().Init({});
	DrawPhases::Add(this);
	DisplaySink::Listen<Core::Fx::Teleport>([this](const Core::Fx::Teleport& m) { Push(m); });
	DisplaySink::Listen<Core::Fx::Sacrifice>([this](const Core::Fx::Sacrifice& m) { Push(m); });
	DisplaySink::Listen<Core::Fx::Remnant>([this](const Core::Fx::Remnant& m) { Push(m); });
	DisplaySink::Listen<Core::Fx::Crash>([this](const Core::Fx::Crash& m) { Push(m); });
	DisplaySink::Listen<Core::Fx::Death>([this](const Core::Fx::Death& m) { Push(m); });
	DisplaySink::Listen<Core::TimedRules::ChargeProgress>([this](const Core::TimedRules::ChargeProgress& m) { Push(m); });
	DisplaySink::Listen<Core::TimedRules::ChargeFired>([this](const Core::TimedRules::ChargeFired& m) { Push(m); });
	DisplaySink::Listen<Core::Damage::DotTick>([this](const Core::Damage::DotTick& m) { Push(m); });
}

void System::ConfigReloaded() {
	for (KT1::FxDraw::ParticleRenderer& r : renderers) r.Kill();
	contrailRenderer.Kill();
	contrailDrawable = false;
	prepared = failed = false;     // the pools are made again, empty
}

const char* System::Name() const { return NAME; }
unsigned System::Phases() const { return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::World); }
int System::Order() const { return DRAW_ORDER; }

void System::Resumed() {
	lastStep = -1;
	asks.clear();
	wrecksKnown = false;     // wrecks made meanwhile are tinted, not scorched
	wrecks.clear();
}

void System::ReadMap() {
	biome = KT1::FxDecals::Engine::MapBiome(BIOMES[0]);
	terrainBiomes.clear();
	const auto* roster = HudData::Table("gamedata/fx_env_roster");
	const auto* types = roster != nullptr ? roster->Find("terrain_types") : nullptr;
	const auto* rows = types != nullptr ? types->Find("rows") : nullptr;
	if (rows != nullptr) {
		// The roster's ids do not correspond to SMF indices. Match by surface name.
		for (const auto& row : rows->items) {
			if (row.items.size() < 3 || row.items[0].text.empty()) continue;
			const auto palette = Core::TerrainTypes::EffectBiome(row.items[2].text);
			if (!palette.empty()) terrainBiomes.emplace(row.items[0].text, palette);
		}
	}
	int index = 0;     // a biome without scars of its own takes the first's
	for (int i = 0; i < static_cast<int>(std::size(BIOMES)); i++)
		if (biome == BIOMES[i]) index = i;
	scars.clear();
	if (groundDecals == nullptr) return;
	const std::vector<std::string> known = groundDecals->GetDecalTextures(true);
	for (int k = 1; k <= SCARS_PER_BIOME; k++) {
		const std::string name = "mainscar_" + std::to_string(index * SCARS_PER_BIOME + k);
		if (std::find(known.begin(), known.end(), name) != known.end()) scars.push_back(name);
	}
}

// the three analytic pools must be made; a textured pool that cannot be drawn is emptied, so its parts use the analytic one
bool System::MakeRenderers() {
	for (int i = 0; i < POOLS; i++) {
		KT1::FxDraw::ParticlePool& pool = state.pools[i];
		const Pool which = static_cast<Pool>(i);
		drawable[i] = false;
		if (pool.slots.empty()) {
			if (!IsBasePool(which)) continue;
			LOG_L(L_WARNING, "[KT1] UnitFx off: unitfx.json has no pool %s", PoolName(which));
			return false;
		}
		const std::string name = std::string("UnitFx.") + PoolName(which);
		drawable[i] = renderers[i].Init(name.c_str(), pool.config);
		if (drawable[i]) continue;
		if (IsBasePool(which)) return false;
		KT1::FxDraw::ParticlePoolConfig none;
		none.max = 0;
		KT1::FxDraw::InitPool(pool, none);
	}
	// contrails are not needed for the rest: without their renderer they are left out
	contrailDrawable = !state.contrails.slots.empty() && contrailRenderer.Init("UnitFx.contrails", state.contrails.config);
	return true;
}

bool System::Prepare(const DrawView& view) {
	if (prepared) return true;
	if (failed || !Core::Rate::IsSet()) return false;
	book = MakeBook(config);
	for (const std::string& name : book.missing) LOG_L(L_WARNING, "[KT1] UnitFx: unitfx.json lacks the recipe %s", name.c_str());
	InitState(state, config, view.UnitCapacity());
	walkers = {};
	pulsing.clear();
	if (!MakeRenderers()) {
		failed = true;
		LOG_L(L_WARNING, "[KT1] UnitFx: unit effects off (no particle pools)");
		return false;
	}
	ReadMap();
	zoomFull = ZoomGates::Gate(config.gate_full);
	zoomAny = ZoomGates::Gate(config.gate_any);
	prepared = true;
	return true;
}

void System::DrawPools(const DrawContext& ctx) {
	if (!prepared) return;
	for (const Pool p : DRAW_ORDER_OF) {
		const int i = static_cast<int>(p);
		if (drawable[i]) renderers[i].Draw(state.pools[i], ctx.facts, clock.now);
	}
	if (contrailDrawable) contrailRenderer.Draw(state.contrails, ctx.facts, clock.now, clock.simNow);
}

void System::Draw(const DrawContext& ctx) {
	if (ctx.phase == DrawPhase::Genesis) Genesis(ctx);
	else if (!hosted) DrawPools(ctx);
}

bool System::DrawHosted() {
	if (!hosted || view == nullptr) return false;
	DrawPools(DrawContext{DrawPhase::World, *view, DrawPhases::Facts()});
	return true;
}

void System::Kill() {
	DecalOut out;
	for (const Crater& c : state.craters)
		if (c.decal > 0) out.removed.push_back(c.decal);
	Apply(out);
	for (KT1::FxDraw::ParticleRenderer& r : renderers) r.Kill();
	contrailRenderer.Kill();
	contrailDrawable = false;
	state.craters.clear();     // the next Prepare makes the rest again
	walkers = {};
	asks.clear();
	pulsing.clear();
	wrecks.clear();
	clock = {};
	lastStep = -1;
	prepared = failed = wrecksKnown = false;
	view = nullptr;
	hosted = false;
}

System* System::Installed() { return static_cast<System*>(Registry::Get().Find(NAME)); }

System* System::Running() {
	System* s = Installed();
	return (s != nullptr && s->Enabled()) ? s : nullptr;
}

void System::Push(const Ask& ask) {
	if (Enabled() && asks.size() < ASKS_MAX) asks.push_back(ask);
}

int32_t System::HealthBandOfUnit(int32_t unit) const {
	if (!prepared) return 0;
	const Core::DenseIndex::Slot slot = state.damaged.SlotOf(unit);
	return slot == Core::DenseIndex::NONE ? 0 : static_cast<int32_t>(state.key[slot].health);
}

uint32_t System::Particles() const {
	uint32_t n = 0;
	for (const KT1::FxDraw::ParticlePool& p : state.pools) n += p.added;
	return n;
}

// a wreck's burnt look is made by the model shader, which knows it by the per-object tint's fourth number: 2 plus the
// faction (ModelFragProgGL4.glsl kt1WreckColor); the tint multiplies the finished look. The old pass (an A/B shot) shows the model without it
void System::Tint(const Wreck& wreck) const {
	constexpr int TINT_SLOT = 12;     // DESIGN: the first of the four user uniforms the GL4 model shaders tint by (Rnd005 ModelTint)
	std::array<float, 4> tint = {1.0f, 1.0f, 1.0f, 0.0f};   // DESIGN: off
	constexpr float BURNT = 2.0f;     // DESIGN: above 1.5 the shader draws a wreck (kt1Wreck)
	if (!oldWreckPass)     // DESIGN: red, green, blue, and burnt with the faction
		tint = {config.wreck_tint[0], config.wreck_tint[1], config.wreck_tint[2], BURNT + static_cast<float>(wreck.look)};
	DrawWrite::SetFeatureUniforms(wreck.feature, TINT_SLOT, tint);
}

void System::SetWreckPass(bool oldPass) {
	if (oldWreckPass == oldPass) return;
	oldWreckPass = oldPass;
	for (const Wreck& w : wrecks) Tint(w);
}

void System::Apply(const DecalOut& out) {
	for (const int32_t handle : out.removed) {
		KT1::FxDecals::DecalRequest r;
		r.op = KT1::FxDecals::DecalOp::Remove;
		r.handle = static_cast<uint32_t>(handle);
		KT1::FxDecals::Submit(r);
	}
	for (const MarkWant& w : out.wanted) {
		const uint32_t handle = KT1::FxDecals::Submit(w.request);
		if (w.ring >= 0 && w.ring < static_cast<int32_t>(state.craters.size()))
			state.craters[w.ring].decal = static_cast<int32_t>(handle);
	}
}

} // namespace UnitFx

KT1_REGISTER_SYSTEM(UnitFx, 6600, UnitFx::System)   // DESIGN: run order, docs/engine/families/EFFECTS.spec.json

} // namespace KT1
