/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: FxEvents (version 1). Turns sim happenings into display events and effect spawns and moves wrecks that slide
// down slopes or are pushed by explosions (game-build docs/engine/rules/fxevents.md).
//
// Replaces:   the synced halves of LuaRules/Gadgets/fx_core, fx_build_sets, fx_death_sets, fx_script_relay, fx_events and
//             fx_wreck_physics: when this is on their work is done here (fx_core, fx_build_sets, fx_death_sets and
//             fx_wreck_physics stay loaded to call the step's parts at their places)
// Switch:     mod option kt1_fxevents: 0, 1, check; not given: the family's kt1_fam_effects, else off
// Config:     data/kt1/fxevents.json (Core/FxEvents/FxConfig.h)
// Phases:     the step's four parts run from Spring.KT1.Fx.Run at their gadgets' GameFrame places once those call
//             Spring.KT1.Fx.Drive (FxEventsBridge.h); a part no gadget drives runs at FrameStart (order 4100)
//             FrameEnd   (order 4100) publishes the draw samples (FxEventsPublish.h); check mode: the step's compare
// Publishes:  Snapshot<T> of every def table (once, at Start) and sample (each step) of Core/FxEvents/FxSamples.h; not
//             in check mode (the draw side stays on the Lua). Outputs only, not in the sync checksum
// Events:     its own event client, before every Lua handle: each sim event is handled when it is raised, so units are
//             read as of the event (FxEventsWorld.cpp). A death's sets (synced draws) are queued from
//             fx_death_sets' UnitDestroyed (Spring.KT1.Fx.Died) once "deaths" is driven
// State:      Core FxState; everything that decides a later random draw or a wreck's place is in the sync checksum
// Writes:     wreck position, rotation, move control and draw flag, through SimContext::Write
// Random:     the synced generator, in the Lua's order and number per call (check mode: a copy of it)
// Check:      compute-only; FxRuleCheck.h says what is compared and what is not
// Timer:      KT1::FxEvents (the phases; event handling is not timed apart)

#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"

#include "Game/KT1/KT1Registry.h"

#include <string>
#include <string_view>
#include <utility>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxSave.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SyncState.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Rules/FxEvents/FxDefsBuild.h"
#include "Game/KT1/Rules/FxEvents/FxEventsBridge.h"
#include "Game/GameSetup.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/EventClient.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/Log/ILog.h"

namespace KT1::Fx {

namespace {

constexpr int PHASE_ORDER = 4100;   // DESIGN: the rule's run order, inside the phase "after move" range

System* running = nullptr;

// the driven parts' names; the bits past the Core's parts are the rule's own
constexpr uint32_t BUDGET_BIT = Core::Fx::PartBit(Core::Fx::FxPart::Wrecks) << 1;
constexpr std::pair<std::string_view, uint32_t> PARTS[] = {{"budget", BUDGET_BIT},
	{"build", Core::Fx::PartBit(Core::Fx::FxPart::Build)}, {"deaths", Core::Fx::PartBit(Core::Fx::FxPart::Deaths)},
	{"wrecks", Core::Fx::PartBit(Core::Fx::FxPart::Wrecks)}};

constexpr uint32_t DRIVEN_MASK = (BUDGET_BIT << 1) - 1u;

std::array<sha512::raw_digest, 2> ArchiveIdentity() {
	return {archiveScanner->GetArchiveCompleteChecksumBytes(gameSetup->modName),
		archiveScanner->GetArchiveCompleteChecksumBytes(gameSetup->mapName)};
}

uint32_t BitOf(std::string_view part) {
	for (const auto& [name, bit]: PARTS)
		if (name == part) return bit;
	return 0;
}

} // namespace

System* Live() { return (running != nullptr && running->started && !running->checking) ? running : nullptr; }

System* Shadow() { return (running != nullptr && running->started && running->checking) ? running : nullptr; }

System* Held() { return running; }

void SetSystem(System* system) { running = system; }

System::System() = default;

System::~System() {
	if (running == this) running = nullptr;
}

void System::Start() {
	const auto& modOptions = CGameSetup::GetModOptions();
	options = Core::Fx::ReadFxOptions([&modOptions](const char* key) {
		const auto it = modOptions.find(key);
		return (it == modOptions.end()) ? std::string() : std::string(it->second.c_str());
	});
	Core::Fx::ApplyToConfig(options, config);
	Core::Fx::FxDrawDefs drawDefs;
	const std::string problem = LoadFxDefs(config, defs, checking ? nullptr : &drawDefs);
	if (!problem.empty()) LOG_L(L_ERROR, "[KT1] FxEvents: effect defs: %s", problem.c_str());
	publisher.reset();
	if (!checking) {
		publisher = std::make_unique<Publisher>();
		const Rule* follower = Registry::Get().Find("ShotFollower");
		publisher->Start(drawDefs, config.work, gs->frameNum, follower != nullptr && follower->SwitchMode() == Rule::Mode::On);
	}
	const Core::Fx::FxCapacity capacity = {MAX_UNITS, MAX_FEATURES, static_cast<int32_t>(weaponDefHandler->NumWeaponDefs())};
	Core::Fx::InitFx(state, config, capacity, options.hasScale ? options.scale : config.core.scale);
	SetupNames();
	SetupWorld();
	shadowRandom = gsRNG;
	client = MakeEventClient(*this);
	started = true;
}

Core::Fx::FxEnv System::Env() { return {config, defs, world, state, out, gs->frameNum}; }

const Core::Fx::SynWeapon* System::Weapon(int32_t weaponDef) const {
	if (weaponDef < 0 || weaponDef >= static_cast<int32_t>(defs.weapons.size())) return nullptr;
	return &defs.weapons[weaponDef];
}

bool System::MoveEffect(Core::Fx::MoveKind kind, Core::Fx::SizeBucket size, const Core::Fx::Vec3& pos, bool quadPads) {
	const auto report = [&](bool sent) {
		if (kind == Core::Fx::MoveKind::Dust || kind == Core::Fx::MoveKind::Downwash) {
			const auto& opts = CGameSetup::GetModOptions();
			const auto it = opts.find("probe_airface");
			if (it != opts.end() && it->second == "touchdown")
				LOG("[TD] move f=%d wash=%d ok=%d scale=%.2f bucket=%d quad=%d p=%.6f,%.6f,%.6f",
					gs->frameNum, int(kind == Core::Fx::MoveKind::Downwash), int(sent), state.budget.ScaleValue(),
					static_cast<int>(size), int(quadPads), pos.x, pos.y, pos.z);
		}
		return sent;
	};
	const size_t k = static_cast<size_t>(kind);
	if (k >= moveKnown.size() || !moveKnown[k] || state.budget.ScaleValue() < moveMinScale[k]) return report(false);
	// A small four-pad hover overlaps four rings per beat. Older game archives have only the shared wash.
	Core::Fx::EffectRef ref;
	if (quadPads && kind == Core::Fx::MoveKind::Downwash && size == Core::Fx::SizeBucket::S)
		ref = Ref("sp_mv_downwash_s_quad");
	if (ref.effect == Core::Fx::NO_EFFECT) ref = Ref(Core::Fx::MoveName(kind, size));
	return report(Run([&](const Core::Fx::FxEnv& env) {
		return Core::Fx::Spawn(env, ref, pos, {0.0f, 1.0f, 0.0f}, Core::Fx::Priority::State);
	}));
}

bool System::ForwardBlast(Core::Fx::BlastClass cls, Core::Fx::BlastFamily family, Core::Fx::Faction faction,
	const Core::Fx::Vec3& pos, int32_t weaponDef) {
	if (options.frontend || cls == Core::Fx::BlastClass::None || family == Core::Fx::BlastFamily::None) return false;
	const bool sent = Run([&](const Core::Fx::FxEnv& env) {
		return Core::Fx::ForwardBlast(env, cls, family, faction, pos, weaponDef);
	});
	++(sent ? forwarded : capped);
	return sent;
}

bool System::Drive(std::string_view part) {
	const uint32_t bit = BitOf(part);
	driven |= bit;
	return bit != 0;
}

bool System::RunPart(std::string_view part) {
	const uint32_t bit = BitOf(part);
	if (!started || (driven & bit) == 0) return false;
	if (checking) shadowRandom = gsRNG;   // the Lua draws the same numbers next
	Run([bit](const Core::Fx::FxEnv& env) {
		if (bit == BUDGET_BIT) {
			Core::Fx::StartStep(env);
			return;
		}
		for (const Core::Fx::FxPart p: {Core::Fx::FxPart::Build, Core::Fx::FxPart::Deaths, Core::Fx::FxPart::Wrecks})
			if (bit == Core::Fx::PartBit(p)) Core::Fx::StepPart(env, p);
	});
	return true;
}

void System::Died(const CUnit& unit) {
	if (!started || (driven & Core::Fx::PartBit(Core::Fx::FxPart::Deaths)) == 0) return;
	if (checking) shadowRandom = gsRNG;
	const Core::Fx::UnitGoneIn in = {unit.id, NowOf(unit), false, unit.goesQuietly};
	Run([&](const Core::Fx::FxEnv& env) { Core::Fx::OnDeathSets(env, in); });
}

void System::FrameStart(const SimContext& c) {
	if (!started) return;
	if (checking) {
		check.StartStep();
		shadowRandom = gsRNG;
	}
	Core::Fx::FxEnv env = Env();
	env.step = c.frame;
	if ((driven & BUDGET_BIT) == 0) Core::Fx::StartStep(env);
	if ((driven & Core::Fx::PartBit(Core::Fx::FxPart::Wrecks)) != 0)
		Core::Fx::StartWreckStep(state.wrecks, c.frame);   // pushes come before the wreck part runs
	Core::Fx::StepFx(env, driven);
	Deliver(c);   // the wreck writes land before anything reads a wreck again
}

void System::FrameEnd(const SimContext& c) {
	if (!started) return;
	Deliver(c);
	if (publisher != nullptr) publisher->Step(c.frame, world);   // after the step's own writes
	if (!checking) return;
	const Core::Fx::CheckResult r = check.Close(state.wrecks);
	Check::Add(NAME, r.compared, r.differed, r.detail.empty() ? nullptr : r.detail.c_str());
}

class FxEventsRule : public Rule {
public:
	// Off by default (the draw side of the family is still Lua); honours the check-mode contract.
	FxEventsRule() : Rule(Info()) { SetSystem(&system); }

	static RuleInfo Info() {
		RuleInfo info{"FxEvents", 1, true,
			"LuaRules/Gadgets/fx_core, fx_build_sets, fx_death_sets, fx_script_relay, fx_events, fx_wreck_physics (synced halves)",
			false, true};
		info.persist = Core::Registry::Persist::Saved;
		return info;
	}

	// gamedata/kt1/fxfacts.lua holds the game's look facts (LoadFxDefs reads it), not tunables: when the registry hands
	// the rule that table, the values are still the .json file's
	void LoadConfig(const LuaTable&) override {
		std::string text;
		if (!Data::ReadText(Key(), text)) text = "{}";
		Data::Log(Key(), ReadConfig(text, Data::GameStrictness()));
	}

	// game setup, enabled only
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		Data::Report report = Data::ParseInto(text, strictness, system.config);
		if (SwitchMode() != Mode::Off && !registered) Register();
		return report;
	}

	void Start() override {
		system.checking = (SwitchMode() == Mode::Check);
		system.Start();
	}

	uint32_t SaveVersion() const override { return Core::Fx::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::Fx::MIN_SAVE_VERSION; }

	void Save(Core::Registry::Writer& out) const override {
		// Wreck geometry and pending effect indices require the same map, game and dependencies.
		for (const auto& digest : ArchiveIdentity())
			for (const uint8_t byte : digest) out.U8(byte);
		out.U32(system.driven);
		out.U32(system.forwarded);
		out.U32(system.capped);
		Core::Fx::SaveFxState(system.state, out, System::FeatureHiddenAtSave);
	}

	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version < MinLoadVersion() || version > SaveVersion() || !system.started) return false;
		for (const auto& digest : ArchiveIdentity()) {
			for (const uint8_t byte : digest) {
				if (!in.Ok() || in.U8() != byte) {
					LOG_L(L_ERROR, "[KT1] FxEvents: saved game or map archive checksum differs");
					return false;
				}
			}
		}
		const uint32_t driven = in.U32();
		const uint32_t forwarded = in.U32();
		const uint32_t capped = in.U32();
		if (!in.Ok() || (driven & ~DRIVEN_MASK) != 0 || !Core::Fx::LoadFxState(system.state, in, system.config, system.defs, version))
			return false;
		system.driven = driven;
		system.forwarded = forwarded;
		system.capped = capped;
		// Start registered the engine listeners and initialized empty draw snapshots. Only the synced
		// continuation and this rule's omitted draw flags need to be restored into the loaded world.
		system.out.Clear();
		system.check.Clear();
		system.shadowRandom = gsRNG;
		system.RestoreHiddenFeatures();
		LOG("[KT1] FxEvents: restored save v%u; moving wrecks=%d", version, system.state.wrecks.moving.Size());
		return true;
	}

	void PushLua(lua_State* L) override {
		PushFxBridge(L);      // sets Spring.KT1.Fx; leaves this rule's table on top
		PushCheckTable(L);    // this rule's own functions
	}

private:
	void Register() {
		registered = true;
		Phases::Add(NAME, Core::SimHost::Phase::FrameStart, PHASE_ORDER, 0, [this](const SimContext& c) { system.FrameStart(c); });
		Phases::Add(NAME, Core::SimHost::Phase::FrameEnd, PHASE_ORDER, 0, [this](const SimContext& c) { system.FrameEnd(c); });
		SyncState::Add(NAME, "state", [this](Core::SimHost::StateHash& h) { Core::Fx::HashFxState(system.state, h); });
	}

	System system;
	bool registered = false;
};

} // namespace KT1::Fx

namespace KT1 {
KT1_REGISTER_SYSTEM(FxEvents, 4100, Fx::FxEventsRule)
} // namespace KT1
