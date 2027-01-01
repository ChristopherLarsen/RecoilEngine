/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: FxBuild (version 1). The build, repair, reclaim and capture beams, welding arcs and sparks, the band
// and ghost of a unit under construction, the reclaim stream, the criteria effects (hit flash, death blasts, debris,
// plumes, dying model, camera shake) and the fog death puff (LUA-FREE D15).
//
// Replaces:   LuaRules/Gadgets/gfx_build_fx.lua, gfx_reclaim_particles.lua and the drawing halves of gfx_criteria_fx.lua
//             and gfx_fog_death_puff.lua; LuaUI/Widgets/gfx_criteria_shake.lua. With the rule on the gadgets forward what
//             other gadgets hand them; in capture mode (kt1_capture) they run whole with their draws gated.
// Switch:     mod option kt1_fxbuild (empty: the family's, kt1_fam_effects), default off. Unsynced: draw only.
// Config:     data/kt1/fxbuild.json (FxBuildConfig.h)
// Reads:      DrawView, FrameFacts, the EFFECTS family's snapshots (Core/FxEvents/FxSamples.h: the fxevents system must
//             be on) and its CritDeath and FogDeath events. No Sim/ include.
// Draws:      Genesis: the frame's step; World: puffs, dying models, particles, beams, ghosts, the stream. PreDraw: the
//             camera shake. In CProjectileDrawer's model passes: the chunks deaths throw (DrawThrownChunks).
// Lua:        Spring.KT1.FxBuild (FxBuildApi.h, FxBuildBridge.cpp)
// Timer:      KT1::FxBuild
// Doc:        game-build docs/engine/rules/fxbuild.md

#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "Game/Camera.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/Common/DrawFeed.h"
#include "Game/KT1/Draw/UnitMaterial/BlockMesh.h"
#include "Game/KT1/Draw/UnitMaterial/UnitArtShade.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace FxBuild {
namespace {

constexpr const char* NAME = "FxBuild";
constexpr int DRAW_ORDER = 6900;          // DESIGN: the system's run order is also its place among the draw systems
constexpr size_t ASKS_MAX = 4096;         // DESIGN: events kept while no frame is drawn; later ones are dropped
constexpr const char* POOL_NAMES[] = {"FxBuild.flash", "FxBuild.core", "FxBuild.spark", "FxBuild.smoke"};   // DESIGN
static_assert(std::size(POOL_NAMES) == static_cast<size_t>(CriteriaPool::Count));

// the mod option's text; nullptr: not set
const std::string* ModOption(const std::string& key) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(key);
	return it != options.end() ? &it->second : nullptr;
}

bool OptionIs(const std::string& key, const char* value) {
	const std::string* v = ModOption(key);
	return v != nullptr && *v == value;
}

} // namespace

System::System() : Rule({NAME, 1, false, "LuaRules/Gadgets/gfx_build_fx.lua", false, false}) {}

Data::Report System::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return Data::ParseInto(text, strictness, config);
}

void System::Start() {
	KT1::FxDraw::View().Init({});
	DrawPhases::Add(this);
	// Catch even a brief loss of sight between draws. UnitFinished alone is ally-only.
	using Kind = DrawFeed::Kind;
	DrawFeed::Listen(DrawFeed::Bit(Kind::UnitLeftLos) | DrawFeed::Bit(Kind::UnitRemoved) |
		DrawFeed::Bit(Kind::UnitTaken) | DrawFeed::Bit(Kind::UnitCloaked) | DrawFeed::Bit(Kind::UnitDestroyed),
		[this](const DrawFeed::Event& e) {
			if (e.kind == Kind::UnitLeftLos && (viewer.full || e.allyTeam != viewer.ally)) return;
			finishing.erase(e.id);
			if (e.kind == Kind::UnitRemoved) spent.erase(e.id);
		});
	// Use the queue's publication step. Never seed a pulse from a stale or replayed batch.
	DisplaySink::ListenRaw(Core::Fx::ReclaimEnd::TYPE, [this](const Core::SimHost::DisplayEvent& raw) {
		if (!Enabled() || !buildOn || viewer.step < 0 || raw.step <= viewer.step ||
				static_cast<int32_t>(reclaimEnds.size()) >= config.beams.max_beams) return;
		Core::Fx::ReclaimEnd cue;
		if (raw.Payload(cue) && Core::Fx::Sees(cue.seen, viewer.ally, viewer.full))
			reclaimEnds.push_back({cue, raw.step});
	});
	DisplaySink::Listen<Core::Fx::CritDeath>([this](const Core::Fx::CritDeath& m) { Push(m); });
	DisplaySink::Listen<Core::Fx::FogDeath>([this](const Core::Fx::FogDeath& m) { Push(m); });
	DisplaySink::Listen<Core::Fx::ShotStart>([this](const Core::Fx::ShotStart& m) { Push(FireAsk{m.pos, m.weaponDef}); });
}

void System::ConfigReloaded() {
	reclaimEnds.clear();
	finishing.clear();
	for (KT1::FxDraw::ParticleRenderer& r : particles) r.Kill();
	beamRenderer.Kill();
	floorRenderer.Kill();
	prepared = beamTextures = false;     // the pools are made again, empty
}

const char* System::Name() const { return NAME; }
unsigned System::Phases() const {
	return PhaseBit(DrawPhase::PreDraw) | PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::World);
}
int System::Order() const { return DRAW_ORDER; }

void System::Resumed() {
	reclaimEnds.clear();
	finishing.clear();
	asks.clear();
	pairs.clear();
	sites.clear();
	race.Clear();
	beams.beams.items.clear();
	beams.cuts.clear();
	clock = {};
}

// what the Lua gadgets read once, as they load
void System::ReadSwitches() {
	frontend = OptionIs("frontend", "1");
	criteriaOn = !OptionIs(config.criteria.mod_option_off, "1");
	drawCull = !OptionIs("draw_cut", "0");
	int version = configHandler->IsSet(config.reclaim.setting)
		? configHandler->GetIntSafe(config.reclaim.setting, config.reclaim.version) : config.reclaim.version;
	if (const std::string* option = ModOption(config.reclaim.mod_option); option != nullptr && !option->empty()) {
		char* end = nullptr;
		const long v = std::strtol(option->c_str(), &end, 10);   // DESIGN: decimal
		if (end != nullptr && *end == '\0') version = static_cast<int>(v);
	}
	reclaimVersion = (version >= 1 && version <= RACE_LOOKS) ? version : 0;
}

bool System::Prepare() {
	if (prepared) return true;
	if (!Core::Rate::IsSet()) return false;
	ReadSwitches();
	InitCriteria(criteria, book, config.criteria);
	InitBeamsState(beams, config.beams);
	beamsMemory = {};
	InitReclaim(reclaim, config.reclaim);
	reclaimMemory = {};
	fog = {};
	pairs.clear();
	for (int i = 0; i < CRITERIA_POOLS; i++) {
		KT1::FxDraw::ParticlePool& pool = criteria.pools[i];
		drawable[i] = !pool.slots.empty() && particles[i].Init(POOL_NAMES[i], pool.config);
		if (drawable[i] || pool.slots.empty() || pool.config.texture.empty()) continue;
		pool.config.texture.clear();     // a textured pool that cannot be made: the look's own shader
		pool.config.frames = 1;
		drawable[i] = particles[i].Init(POOL_NAMES[i], pool.config);
	}
	UnitArtShade::RaceLooks looks{};           // by FactionTeamColor::Faction, one more than Core::Fx::Faction
	for (size_t i = 0; i + 1 < looks.size(); ++i)
		looks[i + 1] = static_cast<Core::UnitMaterial::BuildLook>(std::clamp(config.beams.site.look[i], 0, static_cast<int>(Core::UnitMaterial::BuildLook::Count) - 1));
	if (!floorRenderer.Init()) LOG_L(L_WARNING, "[KT1] FxBuild: no ground under the building sites (no renderer)");
	UnitArtShade::SetBuildLooks(looks);
	beamsDrawable = beamRenderer.Init("FxBuild.beams", beams.beams.max);
	if (!beamsDrawable) LOG_L(L_WARNING, "[KT1] FxBuild: build beams off (no beam renderer)");
	const BeamsConfig& b = config.beams;
	beamTextures = beamsDrawable && beamRenderer.SetTextures({b.tex_beam_human, b.tex_beam_arachnid, b.tex_beam_grey, b.tex_beam_hadean,
			b.tex_spark, b.tex_glow, b.tex_ring, b.tex_plasma});
	if (beamsDrawable && !beamTextures) {
		LOG_L(L_WARNING, "[KT1] FxBuild: the textured construction look is off (a texture is missing)");
		for (BeamForm& form : config.beams.forms) form.textured = false;
	}
	if (config.criteria.chunks.on) LoadChunkModels();
	prepared = true;
	return true;
}

void System::Draw(const DrawContext& ctx) {
	if (ctx.phase == DrawPhase::PreDraw) Shake(ctx);
	else if (ctx.phase == DrawPhase::Genesis) Step(ctx);
	else DrawWorldPhase(ctx);
}

void System::Kill() {
	BlockMesh::End();
	reclaimEnds.clear();
	finishing.clear();
	spent.clear();
	builders.clear();
	skins.clear();
	if (shaking) camera->posOffset = camera->tiltOffset = ZeroVector;
	for (KT1::FxDraw::ParticleRenderer& r : particles) r.Kill();
	beamRenderer.Kill();
	floorRenderer.Kill();
	floors.clear();
	embers.clear();
	criteria = {};
	book = {};
	beams = {};
	race = {};
	reclaim = {};
	fog = {};
	asks.clear();
	pairs.clear();
	sites.clear();
	unplaced.clear();
	clock = {};
	hitCalls = ghostsDrawn = 0;
	prepared = shaking = buildOn = beamTextures = false;
	view = nullptr;
	hosted = 0;
}

System* System::Installed() { return static_cast<System*>(Registry::Get().Find(NAME)); }

System* System::Running() {
	System* s = Installed();
	return (s != nullptr && s->Enabled()) ? s : nullptr;
}

void System::Push(const Ask& ask) {
	if (Enabled() && asks.size() < ASKS_MAX) asks.push_back(ask);
}

std::vector<DeathMarkAsk> System::TakeMarks() {
	std::vector<DeathMarkAsk> out;
	out.swap(unplaced);
	return out;
}

} // namespace FxBuild

KT1_REGISTER_SYSTEM(FxBuild, 6900, FxBuild::System)   // DESIGN: run order, docs/engine/families/EFFECTS.spec.json

} // namespace KT1
