/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: UnitAnim (version 2). The per-unit tick of the Lua unit script framework (scripts/pm/anim.lua Loop: Sense,
// pm/loco.lua Tick, pm/aim.lua Tick) for the units it can take, and the piece polls of pm/aim.lua AimWeapon (ANM-001, ANM-002,
// CMB-002). The scripts register the units and keep their call-ins. The optional tick has a Lua fallback.
//
// Replaces:   the Loop thread of scripts/pm/anim.lua for "engine units" (ground treads, wheels, legs or fixed, and rotor or jet aircraft;
//             body static, level, follow_terrain or bank; no work, link, unpack, charge or tilt); the poll of pm/aim.lua AimWeapon for those units
// Switch:     kt1_unitanim (default on) controls the optional locomotion, aim and work. Ram, radar, link and death keep their
//             native piece calls in both game modes.
// Config:     gamedata/kt1/unitanim.lua or, with kt1_jsonconfig, data/kt1/unitanim.json (UnitAnimConfig.h)
//               idle_ticks   still ticks before an idle unit backs off (DESIGN 2)
//               rest_delay_s seconds with no aim before a mount turns to rest (or rest_delay, frames at 30 Hz; DESIGN 90)
//               rest_rate    rad/s back to rest (DESIGN 1.5)
//               roll_eps     degrees: the body Turn is re-issued past this change (DESIGN 0.05)
//               wake_every   ticks between dust events of a moving unit (PLACEHOLDER 3)
//               spin_rate    cycles per second turning on the spot (DESIGN 0.6)
//               full_units, max_ms   the tick length: 100 ms up to full_units units, stretching in proportion, at most max_ms (DESIGN 250, 500; pm_tick.lua)
// Unit data:  none: the script sends the parsed descriptor with Add (Lua API below); C++ never names a unit
// Timer:      KT1::UnitAnim
// Lua:        Spring.KT1.UnitAnim.Add(unitID, spec) -> true | Remove(unitID) | Wake(unitID) | Aimed(unitID, w)
//             Spring.KT1.UnitAnim.AimWait(unitID, w, heading, pitch) -> frames to sleep, 0 = ready
//             Spring.KT1.UnitAnim.State(unitID) -> probes | Events() -> { unitID, x, y, z, ... } dust (a negated unitID: rotor downwash) | Config()
//             Spring.KT1.UnitAnim.HasRequiredPresentation() -> true when ram, link and death run independently of the switch.
//             Spring.KT1.UnitAnim.AddRam(unitID, pieces) -> true | RamState(unitID) -> probes: the extractor ram look of pm/ram.lua (S36),
//             for any unit (its own list, ticked every frame; Core/UnitAnim/Ram.h).
//             HasRamImpactEvents() -> true | Run(ms, count[, impact]): synced impact(id, frame, x, y, z) callback.
//             AddRam(unitID, pieces) also returns a wake frame. UseRamWake(id) commits the ticket driver; RamWake(id[, impact]) advances it.
//             The engine accepts old registrations which it still advances through Run or its frame fallback.
//             AddRadar(unitID, pieces, active) -> true, wait, value | RadarWake(unitID, active) -> wait, value | RadarState(id):
//             the S36 radar. Its original Lua script waits and supplies canonical upkeep. Two-argument AddRadar keeps the older sweep.
//             Spring.KT1.UnitAnim.LinkBindingVersion() -> 1: AddLink(unitID) binds the model pieces and definition footprint.
//             AddLink(unitID, pieces, cell) remains available. LinkTick(unitID, heading) and LinkState(unitID) are unchanged;
//             the neighbour-link look of pm/link.lua (S36; Core/UnitAnim/Link.h) still ticks at the Lua Loop's Link.Tick.
//             Spring.KT1.UnitAnim.AddStages(unitID, { piece, group, ... }) -> true | StageTick(unitID) | StageState(unitID) -> probes: the
//             build stages of pm/work.lua StageUpdate (S36; Core/UnitAnim/Stage.h), ticked from the Lua Loop where Work.Tick ran
//             Spring.KT1.UnitAnim.AddFunc(unitID, pieces, spec) -> true | FuncTick(unitID, dt, workActive, aimed, agl) | FuncState(unitID):
//             the door, activation, deploy, lights, cargo door, carried pose and gear of pm/work.lua (S36; Core/UnitAnim/Function.h);
//             with system Economy on only when it has activation or lights (Operating reads the upkeep).
//             AddRequiredFunc, FuncBeforeShield and FuncAfterShield use the original Lua build and operating samples.
//             FuncPieceVisible(unitID, modelPiece) reads the actual script visibility flag from the given 1-based model piece.
//             Spring.KT1.UnitAnim.AddMisc(unitID, pieces, spec) -> true | MiscTick(unitID, workTarget, t, busy) | MiscState(unitID): the
//             upgrade, sensor, spinners and dock cranes of pm/work.lua (S36; Core/UnitAnim/Misc.h); with Economy on when it has a sensor
//             Spring.KT1.UnitAnim.AddWork(unitID, pieces, spec) -> true | WorkTick(unitID, dt, heading, t) -> state, target | WorkState(unitID):
//             the work block of pm/work.lua (S36; Core/UnitAnim/Work.h): work state, arm, pad product and work cycle
//             Spring.KT1.UnitAnim.AddShield(unitID, pieces, look) -> true | ShieldTick(unitID, up, frac, events) | ShieldState(unitID): the
//             shield look of pm/work.lua ShieldTick (S36; Core/UnitAnim/Shield.h); the look rules come as data (shield_fx, cmb_values)
//             Spring.KT1.UnitAnim.DeathPlay(unitID, pieces, thrown, spec): the animation part of pm/death.lua Killed (S36;
//             Core/UnitAnim/Death.h), called from Killed where the Lua made the piece calls; no state
// Rule, each frame, over registered unit ids in ascending order: a unit whose wake frame is due ticks as the Lua Loop did (Sense, cycle,
// body, aim rest, dust), then sleeps as the Lua did (the pm tick length, the idle back-off, the first tick staggered by id).
// Determinism: ascending ids over a sorted list; float maths (the engine Lua number is float) in the Lua's expression order, cast to float at Turn/Move as the Lua
// binding does; per-unit state reset when an id is reused; no clock, thread or hash order.
// Save:       Persist::Saved: every registered unit's record and the rule-wide tick state (Core/UnitAnim/UnitAnimSave.h)
// Doc:        game-build docs/engine/rules/unitanim.md

#include <limits>
#include "Game/KT1/Core/UnitScript/AimRest.h"
#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Data/Check.h"
#include "streflop_cond.h"   // math:: as the Lua math library (lmathlib): a pose is the same float either way
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "Game/KT1/KT1Config.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Recoil/RecoilTilt.h"   // 03-089: TurnRoll, the turn bank on the rocking piece
#include "Game/KT1/Core/UnitAnim/Death.h"
#include "Game/KT1/Core/UnitAnim/Function.h"
#include "Game/KT1/Core/UnitAnim/Link.h"
#include "Game/KT1/Core/UnitAnim/Misc.h"
#include "Game/KT1/Core/UnitAnim/Shield.h"
#include "Game/KT1/Core/UnitAnim/Radar.h"
#include "Game/KT1/Core/UnitAnim/Ram.h"
#include "Game/KT1/Core/UnitAnim/Stage.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"
#include "Game/KT1/Core/UnitScript/Locomotion.h"
#include "Game/KT1/Core/UnitAnim/Work.h"
#include "Game/KT1/Rules/Common/FactoryDeck.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/UnitAnim/UnitAnimConfig.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {
	// KT1 lint: allow frame-literal speeds of scripts/pm/loco.lua, not frame counts
	constexpr float PROP_MAX = 30;     // DESIGN: loco.lua prop spin cap, rad/s
	// KT1 lint: allow frame-literal speeds of scripts/pm/loco.lua, not frame counts
	constexpr float TILT_DEG_S = 30;   // DESIGN: loco.lua nacelle tilt speed, degrees per second

constexpr float TAU = 2.0f * 3.14159265358979323846f;   // math.pi in Lua is the same float; DESIGN: math constant
constexpr float PI = TAU / 2.0f;   // DESIGN: math constant

float Wrap(float a) { while (a > PI) a -= TAU; while (a < -PI) a += TAU; return a; }
float LuaMod(float a, float b) { return a - math::floor(a / b) * b; }   // Lua's %
float Rad(float d) { return d * math::DEG_TO_RAD; }                         // math.rad
float Deg(float r) { return r / math::DEG_TO_RAD; }                         // math.deg

// the per-unit record and its kinds (Core/UnitAnim/UnitAnimState.h): the saved game keeps them (UnitAnimSave.h). Named one by
// one, so that they sit in this namespace as they did before the move (a using-directive would put them at KT1 scope)
using Core::UnitAnim::UnitState;
using Core::UnitAnim::Weapon;
using Core::UnitAnim::L_FIXED; using Core::UnitAnim::L_TREADS; using Core::UnitAnim::L_WHEELS; using Core::UnitAnim::L_LEGS;
using Core::UnitAnim::L_ROTOR; using Core::UnitAnim::L_JET; using Core::UnitAnim::L_HOVER; using Core::UnitAnim::L_WAKE;
using Core::UnitAnim::T_DUST; using Core::UnitAnim::T_TREADS; using Core::UnitAnim::T_FEET; using Core::UnitAnim::T_SPRAY;
using Core::UnitAnim::T_SILT; using Core::UnitAnim::T_BUBBLES; using Core::UnitAnim::T_CONTRAIL; using Core::UnitAnim::N_TRAIL;
using Core::UnitAnim::B_STATIC; using Core::UnitAnim::B_TERRAIN; using Core::UnitAnim::B_BANK; using Core::UnitAnim::B_ROCK;
using Core::UnitAnim::Y_AIR; using Core::UnitAnim::Y_LAND; using Core::UnitAnim::Y_SURFACE; using Core::UnitAnim::Y_UNDER;
using Core::UnitAnim::Y_FLOOR;
using Core::UnitAnim::EVENT_SIZE; using Core::UnitAnim::MAX_EVENTS;
// effect events (Events, events = 2): code, unitID, x, y, z; the codes follow loco.lua Trails' fxMove kinds and order
enum Fx { FX_DUST = 1, FX_DOWNWASH = 2, FX_SPRAY = 3, FX_BUBBLES = 4, FX_SILT = 5 };   // DESIGN: event codes

using Core::UnitAnim::RamCall; using Core::UnitAnim::RamSaved; using Core::UnitAnim::RamState;
using Core::UnitAnim::RadarCall; using Core::UnitAnim::RadarSaved; using Core::UnitAnim::RadarState;
struct RadarUnit : RadarSaved {
	CUnit* owner = nullptr;
};
struct RamUnit : RamSaved {
	CUnit* owner = nullptr;
};
using Core::UnitAnim::LinkCall; using Core::UnitAnim::LinkSaved; using Core::UnitAnim::LinkState;
struct LinkUnit : LinkSaved {
	CUnit* owner = nullptr;
};
using Core::UnitAnim::StageCall; using Core::UnitAnim::StageSaved;
struct StageUnit : StageSaved {
	CUnit* owner = nullptr;
};
using Core::UnitAnim::FuncCall; using Core::UnitAnim::FuncSaved;
struct FuncUnit : FuncSaved {
	CUnit* owner = nullptr;
};
using Core::UnitAnim::WorkSaved;
struct WorkUnit : WorkSaved {
	CUnit* owner = nullptr;
};
// a unit's upgrade, sensor, spinners and cranes (Core/UnitAnim/Misc.h); the spec is re-sent by the Lua after a load (not saved)
struct MiscUnit : Core::UnitAnim::MiscSaved {
	CUnit* owner = nullptr;
	int32_t upg = -1, sensor = -1;
	bool hasUpg = false, sensorSpin = false, hasSensor = false, hasSpinners = false, dock = false;
	float h = 0;
	std::vector<int32_t> spinPieces, spinAxes;
	std::vector<float> spinRads;
	int32_t yaw[Core::UnitAnim::Misc::N_CRANE] = {-1, -1, -1, -1}, arm[Core::UnitAnim::Misc::N_CRANE] = {-1, -1, -1, -1};
	// probes
	float upgProgress = 0;
	bool sensorOn = false;
};

// a unit's shield look (Core/UnitAnim/Shield.h); not saved, as MiscUnit: after a load the Lua adds the unit again with a fresh look
struct ShieldUnit {
	CUnit* owner = nullptr;
	int32_t piece = -1;
	Core::UnitAnim::ShieldLook look;
	Core::UnitAnim::ShieldTrack t;
};

struct Unit : UnitState {
	CUnit* owner = nullptr;   // the unit this record belongs to (by id; a reused id gets a fresh record at Add)
};

class UnitAnim : public Rule {
public:
	UnitAnim() : Rule({"UnitAnim", 2, true, "scripts/pm/anim.lua (Loop), pm/loco.lua, pm/aim.lua (Tick, poll)", true, false, false,
	                       Core::Registry::Persist::Saved, true}) {}

	bool PresentationActive() const {
		return Enabled() && Core::Registry::WritesWorld(SwitchMode(), Info().runWhenOff);
	}

	bool OptionalActive() const {
		return Enabled() && Core::Registry::WritesWorld(SwitchMode());
	}

	// KT1 lint: allow-file file-size the .lua loader and its compare (LoadConfig, ConfigValues) go in the wave 4 data sweep
	void LoadConfig(const LuaTable& t) override {
		idleTicksN = std::max(1, t.GetInt("idle_ticks", 2));
		restDelay = KT1::ConfigFrames(t, "rest_delay_s", "rest_delay", 90);   // DESIGN: the default of the old key, frames at 30 Hz, which KT1::ConfigFrames converts
		restRate = t.GetFloat("rest_rate", 1.5f);
		rollEps = t.GetFloat("roll_eps", 0.05f);
		wakeEvery = std::max(1, t.GetInt("wake_every", 3));
		spinRate = t.GetFloat("spin_rate", 0.6f);
		fullUnits = std::max(1, t.GetInt("full_units", 250));
		maxMs = t.GetInt("max_ms", 500);
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("idle_ticks", idleTicksN);
		v.Add("rest_delay", restDelay);
		v.Add("rest_rate", restRate);
		v.Add("roll_eps", rollEps);
		v.Add("wake_every", wakeEvery);
		v.Add("spin_rate", spinRate);
		v.Add("full_units", fullUnits);
		v.Add("max_ms", maxMs);
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		const Data::Report report = Data::ParseInto(text, strictness, cfg);
		idleTicksN = cfg.idleTicks;
		restDelay = Core::Rate::Steps(cfg.restDelayS);
		restRate = cfg.restRate;
		rollEps = cfg.rollEps;
		wakeEvery = cfg.wakeEvery;
		spinRate = cfg.spinRate;
		fullUnits = cfg.fullUnits;
		maxMs = static_cast<int>(std::lround(cfg.maxTickS * 1000.0f));   // DESIGN: milliseconds a second
		return report;
	}

	// Without Lua driving (an older game), the rule ticks here with its own count. With Run (pm framework 2026-11-27), the ticks run
	// where the Lua Loop threads would wake (the unit script framework's GameFrame) with the Lua's own tick length and unit count.
	void GameFrame(int frame) override {
		if (!PresentationActive()) return;
		const bool optional = OptionalActive();
		if (optional && frame > 0 && frame % (GAME_SPEED * 10) == 0) Report(frame);   // DESIGN: one count line every 10 s (proof subject)
		if (!luaDriven) {
			RamDue(frame);
			if (optional) RadarDue(frame);
		}
		if (!optional || luaDriven || ids.empty()) return;
		const int n = (int)unitHandler.GetActiveUnits().size();
		tickMs = (n <= fullUnits) ? 100 : std::min(maxMs, (int)math::floor(100.0f * n / fullUnits));   // DESIGN: the 100 ms tick (gamedata/kt1/unitanim.lua full_units, pm_tick.lua)
		unitCount = n;
		TickDue(frame);
	}
	// [KT1] UnitAnim count line: what the rule animates now and the ticks it has run, by the classes the steps add (log only)
	void Report(int frame) const {
		int n = 0, hover = 0, wake = 0, air = 0, gear = 0, tilt = 0;
		for (const int id : ids) {
			const Unit& U = units[id];
			if (U.owner == nullptr) continue;
			++n;
			hover += U.loco == L_HOVER; wake += U.loco == L_WAKE; air += U.air; gear += U.gear; tilt += U.tilt;
		}
		LOG("[KT1] UnitAnim count f=%d units=%d ticks=%lld hover=%d wake=%d air=%d gear=%d tilt=%d", frame, n, (long long)ticks,
		    hover, wake, air, gear, tilt);
	}
	void TickDue(int frame) {
		for (size_t i = 0; i < ids.size(); ) {
			const int id = ids[i];
			Unit& U = units[id];
			CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr || u != U.owner || u->script == nullptr) { U.owner = nullptr; ids.erase(ids.begin() + i); continue; }
			++i;
			if (frame < U.wakeAt) continue;
			Tick(U, u, frame);
		}
	}

	void Start() override {
		if (!PresentationActive()) return;
		SimHooks::AddRamImpact("UnitAnim", 0, [this](const RamImpactEvent& event) { ForwardRamImpact(event); });
		SimHooks::AddUnitDeleted("UnitAnim", 0, [this](int id) {
			if (id >= 0 && id < static_cast<int>(units.size()) && units[id].owner != nullptr) {
				auto it = std::lower_bound(ids.begin(), ids.end(), id);
				if (it != ids.end() && *it == id) ids.erase(it);
				units[id].owner = nullptr;
			}
			rams.erase(id);
			radars.erase(id);
			links.erase(id);
			stages.erase(id);
			funcs.erase(id);
			miscs.erase(id);
			works.erase(id);
			shields.erase(id);
		});
		// Radar's WaitForMove/WaitForTurn wake after the frame's piece animation, as in Lua.
		if (OptionalActive()) {
			Phases::Add("UnitAnim", Core::SimHost::Phase::FrameEnd, 0, 0, [this](const SimContext& c) { if (!c.check) RadarDue(c.frame, true); });
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Add", LAdd);
		LuaPushRawNamedCFunc(L, "Remove", LRemove);
		LuaPushRawNamedCFunc(L, "Wake", LWake);
		LuaPushRawNamedCFunc(L, "Start", LStart);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "Aimed", LAimed);
		LuaPushRawNamedCFunc(L, "AimWait", LAimWait);
		LuaPushRawNamedCFunc(L, "Charge", LCharge);
		LuaPushRawNamedCFunc(L, "State", LState);
		LuaPushRawNamedCFunc(L, "Events", LEvents);
		LuaPushRawNamedCFunc(L, "Config", LConfig);
		LuaPushRawNamedCFunc(L, "HasRequiredPresentation", LHasRequiredPresentation);
		LuaPushRawNamedCFunc(L, "AddRam", LAddRam);
		LuaPushRawNamedCFunc(L, "RamState", LRamState);
		LuaPushRawNamedCFunc(L, "RamWake", LRamWake);
		LuaPushRawNamedCFunc(L, "UseRamWake", LUseRamWake);
		LuaPushRawNamedCFunc(L, "HasRamImpactEvents", LHasRequiredPresentation);
		LuaPushRawNamedCFunc(L, "AddRadar", LAddRadar);
		LuaPushRawNamedCFunc(L, "RadarWake", LRadarWake);
		LuaPushRawNamedCFunc(L, "RadarState", LRadarState);
		LuaPushRawNamedCFunc(L, "LinkBindingVersion", LLinkBindingVersion);
		LuaPushRawNamedCFunc(L, "AddLink", LAddLink);
		LuaPushRawNamedCFunc(L, "LinkTick", LLinkTick);
		LuaPushRawNamedCFunc(L, "LinkState", LLinkState);
		LuaPushRawNamedCFunc(L, "AddStages", LAddStages);
		LuaPushRawNamedCFunc(L, "StageTick", LStageTick);
		LuaPushRawNamedCFunc(L, "StageState", LStageState);
		LuaPushRawNamedCFunc(L, "AddFunc", LAddFunc);
		LuaPushRawNamedCFunc(L, "AddRequiredFunc", LAddRequiredFunc);
		LuaPushRawNamedCFunc(L, "FuncBeforeShield", LFuncBeforeShield);
		LuaPushRawNamedCFunc(L, "FuncAfterShield", LFuncAfterShield);
		LuaPushRawNamedCFunc(L, "FuncTick", LFuncTick);
		LuaPushRawNamedCFunc(L, "FuncState", LFuncState);
		LuaPushRawNamedCFunc(L, "FuncPieceVisible", LFuncPieceVisible);
		LuaPushRawNamedCFunc(L, "DeathPlay", LDeathPlay);
		LuaPushRawNamedCFunc(L, "AddMisc", LAddMisc);
		LuaPushRawNamedCFunc(L, "MiscTick", LMiscTick);
		LuaPushRawNamedCFunc(L, "MiscState", LMiscState);
		LuaPushRawNamedCFunc(L, "AddWork", LAddWork);
		LuaPushRawNamedCFunc(L, "WorkTick", LWorkTick);
		LuaPushRawNamedCFunc(L, "WorkState", LWorkState);
		LuaPushRawNamedCFunc(L, "AddShield", LAddShield);
		LuaPushRawNamedCFunc(L, "ShieldTick", LShieldTick);
		LuaPushRawNamedCFunc(L, "ShieldState", LShieldState);
	}

	// LUA-FREE H06 part 2 (Core/UnitAnim/UnitAnimSave.h): the saved Lua unit scripts keep X.engine for their units and never
	// call Add again, so every value kept between calls is saved: each registered unit's record (by ascending id), whether
	// Run drives the ticks, Run's last tick length and unit count, the tick counter and the events not yet pulled. The config
	// is not: it is read again from the game's files before Start.
	uint32_t SaveVersion() const override { return Core::UnitAnim::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::UnitAnim::MIN_REGISTRY_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		Core::UnitAnim::Saved s;
		s.luaDriven = luaDriven;
		s.tickMs = tickMs;
		s.unitCount = unitCount;
		s.ticks = ticks;
		s.events = events;
		for (const int id : ids) {
			const Unit& U = units[id];
			// gone since the last tick (TickDue would drop it unticked; Get already refuses it): left out
			if (U.owner == nullptr || unitHandler.GetUnit(id) != U.owner) continue;
			s.ids.push_back(id);
			s.units.push_back(U);   // the UnitState part; the owner is found again by id
		}
		for (const auto& [id, M] : rams) {   // ascending ids (std::map)
			if (M.owner == nullptr || unitHandler.GetUnit(id) != M.owner) continue;
			s.ramIds.push_back(id);
			s.rams.push_back(M);
		}
		for (const auto& [id, M] : radars) {
			if (M.owner == nullptr || unitHandler.GetUnit(id) != M.owner) continue;
			s.radarIds.push_back(id);
			s.radars.push_back(M);
		}
		for (const auto& [id, M] : links) {
			if (M.owner == nullptr || unitHandler.GetUnit(id) != M.owner) continue;
			s.linkIds.push_back(id);
			s.links.push_back(M);
		}
		for (const auto& [id, M] : stages) {
			if (M.owner == nullptr || unitHandler.GetUnit(id) != M.owner) continue;
			s.stageIds.push_back(id);
			s.stages.push_back(M);
		}
		for (const auto& [id, M] : works) {
			if (M.owner == nullptr || unitHandler.GetUnit(id) != M.owner) continue;
			s.workIds.push_back(id);
			s.works.push_back(M);
		}
		for (const auto& [id, M] : funcs) {
			if (M.owner == nullptr || unitHandler.GetUnit(id) != M.owner) continue;
			s.funcIds.push_back(id);
			s.funcs.push_back(M);
		}
		Core::UnitAnim::Save(s, out);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		const Core::UnitAnim::Saved none;   // nothing from before the load stays, whatever the outcome
		luaDriven = none.luaDriven; tickMs = none.tickMs; unitCount = none.unitCount; ticks = none.ticks;
		events.clear(); ids.clear(); units.clear(); rams.clear(); radars.clear(); links.clear(); stages.clear(); funcs.clear(); miscs.clear(); works.clear(); shields.clear();
		if (version < MinLoadVersion() || version > SaveVersion()) return false;
		Core::UnitAnim::Saved s;
		if (!Core::UnitAnim::Load(s, in, static_cast<int32_t>(unitHandler.MaxUnits()), version)) return false;
		for (size_t i = 0; i < s.ramIds.size(); ++i)
			if (unitHandler.GetUnit(s.ramIds[i]) == nullptr) return false;   // a saved unit the loaded game does not have
		for (size_t i = 0; i < s.radarIds.size(); ++i)
			if (unitHandler.GetUnit(s.radarIds[i]) == nullptr) return false;
		for (size_t i = 0; i < s.linkIds.size(); ++i)
			if (unitHandler.GetUnit(s.linkIds[i]) == nullptr) return false;
		for (size_t i = 0; i < s.stageIds.size(); ++i)
			if (unitHandler.GetUnit(s.stageIds[i]) == nullptr) return false;
		for (size_t i = 0; i < s.funcIds.size(); ++i)
			if (unitHandler.GetUnit(s.funcIds[i]) == nullptr) return false;
		for (size_t i = 0; i < s.workIds.size(); ++i)
			if (unitHandler.GetUnit(s.workIds[i]) == nullptr) return false;
		std::vector<CUnit*> owners(s.ids.size(), nullptr);
		for (size_t i = 0; i < s.ids.size(); ++i)
			if ((owners[i] = unitHandler.GetUnit(s.ids[i])) == nullptr) return false;   // a saved unit the loaded game does not have
		if (!s.ids.empty()) units.assign(unitHandler.MaxUnits(), Unit());   // as Add sizes it
		for (size_t i = 0; i < s.ids.size(); ++i) {
			Unit& U = units[s.ids[i]];
			static_cast<UnitState&>(U) = std::move(s.units[i]);
			U.owner = owners[i];
		}
		ids.assign(s.ids.begin(), s.ids.end());
		luaDriven = s.luaDriven; tickMs = s.tickMs; unitCount = s.unitCount; ticks = s.ticks;
		events = std::move(s.events);
		for (size_t i = 0; i < s.ramIds.size(); ++i) {
			RamUnit& M = rams[s.ramIds[i]];
			static_cast<RamSaved&>(M) = s.rams[i];
			M.owner = unitHandler.GetUnit(s.ramIds[i]);
		}
		for (size_t i = 0; i < s.radarIds.size(); ++i) {
			RadarUnit& M = radars[s.radarIds[i]];
			static_cast<RadarSaved&>(M) = s.radars[i];
			M.owner = unitHandler.GetUnit(s.radarIds[i]);
		}
		for (size_t i = 0; i < s.linkIds.size(); ++i) {
			LinkUnit& M = links[s.linkIds[i]];
			static_cast<LinkSaved&>(M) = s.links[i];
			M.owner = unitHandler.GetUnit(s.linkIds[i]);
		}
		for (size_t i = 0; i < s.stageIds.size(); ++i) {
			StageUnit& M = stages[s.stageIds[i]];
			static_cast<StageSaved&>(M) = s.stages[i];
			M.owner = unitHandler.GetUnit(s.stageIds[i]);
		}
		for (size_t i = 0; i < s.funcIds.size(); ++i) {
			FuncUnit& M = funcs[s.funcIds[i]];
			static_cast<FuncSaved&>(M) = s.funcs[i];
			M.owner = unitHandler.GetUnit(s.funcIds[i]);
		}
		for (size_t i = 0; i < s.workIds.size(); ++i) {
			WorkUnit& M = works[s.workIds[i]];
			static_cast<WorkSaved&>(M) = s.works[i];
			M.owner = unitHandler.GetUnit(s.workIds[i]);
		}
		return true;
	}

private:
	// ---- the ram look (pm/ram.lua; Core/UnitAnim/Ram.h) ------------------------------------------------------------------
	bool RamIssue(RamUnit& M, CUnit* u, const std::vector<RamCall>& calls, int f) {
		CUnitScript* S = u->script;
		bool impact = false;
		for (const RamCall& c : calls) {
			if (c.op == Core::UnitAnim::RO_IMPACT) {   // Spring.SetUnitRulesParam(unitID, "ram_impact_frame", f), private
				LuaRulesParams::Param& rp = u->modParams["ram_impact_frame"];
				rp.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;
				rp.value.emplace<float>((float)f);
				impact = true;
				continue;
			}
			const int p = M.pieces[c.piece];
			if (p < 0) continue;   // the Lua skips a piece the model does not have
			switch (c.op) {
				case Core::UnitAnim::RO_SHOW: S->SetVisibility(p, true); break;
				case Core::UnitAnim::RO_HIDE: S->SetVisibility(p, false); break;
				case Core::UnitAnim::RO_MOVE_NOW: S->MoveNow(p, 1, c.dest); break;
				case Core::UnitAnim::RO_MOVE: S->Move(p, 1, c.speed, c.dest); break;
				default: break;
			}
		}
		return impact;
	}
	// The Lua bridge is a real native listener. The active sink belongs to this synchronous call only.
	void ForwardRamImpact(const RamImpactEvent& impact) {
		lua_State* L = ramImpactLua;
		if (L == nullptr) return;
		lua_pushvalue(L, ramImpactCallback);
		lua_pushnumber(L, impact.unitID);
		lua_pushnumber(L, impact.frame);
		lua_pushnumber(L, impact.x);
		lua_pushnumber(L, impact.y);
		lua_pushnumber(L, impact.z);
		if (lua_pcall(L, 5, 0, 0) != 0) lua_pop(L, 1);   // as the Lua's protected subscribers
	}

	bool AdvanceRam(int id, RamUnit& ram, CUnit* unit, int f, lua_State* L, int callback) {
		ramCalls.clear();
		Core::UnitAnim::Ram::Step(ram.s, f, unit->beingBuilt, FRAME_MS, ramCalls);
		if (!RamIssue(ram, unit, ramCalls, f)) return false;

		const RamImpactEvent impact{id, f, unit->pos.x, unit->pos.y, unit->pos.z};
		const bool fake = Fakes::Is(unit);
		dispatchingRamImpact = true;
		ramImpactLua = L;
		ramImpactCallback = callback;
		SimHookCalls::RamImpact(impact, fake);
		ramImpactLua = nullptr;
		dispatchingRamImpact = false;
		return true;
	}

	// Compatibility path for pre-ticket registrations, including old Lua saves.
	void RamDue(int f, lua_State* L = nullptr, int callback = 0) {
		for (auto it = rams.begin(); it != rams.end(); ) {
			const int id = it->first;
			RamUnit& ram = it->second;
			CUnit* unit = unitHandler.GetUnit(id);
			if (unit == nullptr || unit != ram.owner || unit->script == nullptr) { it = rams.erase(it); continue; }
			if (ram.orderedWake || unit->isDead || f < ram.s.wakeAt) { ++it; continue; }
			if (AdvanceRam(id, ram, unit, f, L, callback)) it = rams.upper_bound(id);
			else ++it;
		}
	}

	// ---- the radar look (pm/radar.lua; Core/UnitAnim/Radar.h) --------------------------------------------------------------
	// Work-part activation retains its existing input until its own fallback is qualified.
	static bool Operating(const CUnit* u) {
		if (u->beingBuilt || !u->activated) return false;
		static const Core::SimHost::EventBatch NONE;
		const SimContext c{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, false};
		float energy = 0;
		if (!Economy::UpkeepEnergy(c, u->id, energy)) return true;   // no upkeep
		return Economy::UpkeepOn(c, u->id);
	}
	// Only the pre-script-wake radar registrations read the live native Economy directly.
	static bool RadarActive(const CUnit* u) {
		if (u->beingBuilt || !u->activated) return false;
		static const Core::SimHost::EventBatch NONE;
		const SimContext c{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, false};
		return !Economy::UpkeepBlocksWork(c, u->id);
	}
	void RadarIssue(RadarUnit& M, CUnit* u, const std::vector<RadarCall>& calls) {
		CUnitScript* S = u->script;
		for (const RadarCall& c : calls) {
			const int p = M.pieces[c.slot];
			if (p < 0) continue;
			switch (c.op) {
				case Core::UnitAnim::DO_MOVE: S->Move(p, c.axis, c.speed, c.a); break;
				case Core::UnitAnim::DO_TURN_NOW: S->TurnNow(p, c.axis, c.a); break;
				case Core::UnitAnim::DO_TURN: S->Turn(p, c.axis, c.speed, c.a); break;
				case Core::UnitAnim::DO_SPIN: S->Spin(p, c.axis, c.a, 0); break;
				case Core::UnitAnim::DO_STOP_SPIN: S->StopSpin(p, c.axis, 0); break;
			}
		}
	}
	// sleeps: where the Lua sleepers wake (anim = false); waits on a piece: at FrameEnd, after the frame's animation (anim = true)
	void RadarDue(int f, bool anim = false) {
		for (auto it = radars.begin(); it != radars.end(); ) {
			RadarUnit& M = it->second;
			CUnit* u = unitHandler.GetUnit(it->first);
			if (u == nullptr || u != M.owner || u->script == nullptr) { it = radars.erase(it); continue; }
			if (M.scriptWake || u->isDead) { ++it; continue; }
			radarCalls.clear();
			if (!anim) {
				if (M.s.wait == Core::UnitAnim::DW_SLEEP && f >= M.s.wakeAt) Core::UnitAnim::Radar::StepSleep(M.s, f, RadarActive(u), FRAME_MS, radarCalls);
			} else if (M.s.wait != Core::UnitAnim::DW_SLEEP) {
				const int p = M.pieces[M.s.waitSlot];
				const bool done = p < 0 || !u->script->IsInAnimation(M.s.wait == Core::UnitAnim::DW_MOVE ? CUnitScript::AMove : CUnitScript::ATurn, p, 1);
				Core::UnitAnim::Radar::StepAnim(M.s, f, RadarActive(u), done, FRAME_MS, radarCalls);
			}
			RadarIssue(M, u, radarCalls);
			++it;
		}
	}

	void Event(int code, int id, float x, float y, float z) {
		if (events.size() + EVENT_SIZE > MAX_EVENTS) return;   // beyond the cap effects are dropped (look only)
		events.push_back((float)code); events.push_back((float)id); events.push_back(x); events.push_back(y); events.push_back(z);
	}

	static constexpr int FRAME_MS = 1000 / GAME_SPEED;   // base unit_script.lua Sleep: floor(1000 / gameSpeed), 33 at 30 Hz; DESIGN: milliseconds per second (base unit_script.lua Sleep)
	static constexpr double FRAME_LEN = double(int(1000000.0 / GAME_SPEED)) / 1000.0;   // the stagger frame length, ms to 3 decimals: 33.333 at 30 Hz (the old literal), 100 at 10 (anim.lua: floor(1000000 / Game.gameSpeed) / 1000); KT1 lint: allow double,number-label a compile-time ms constant rounded as anim.lua, narrowed to float where used; DESIGN: microseconds and milliseconds
	static int SleepFrames(float ms) { return std::max(1, (int)math::floor(ms / float(FRAME_MS))); }   // base unit_script.lua Sleep

	// ---- the tick (anim.lua Loop body) ----------------------------------------------------------------------------------------
	void Tick(Unit& U, CUnit* u, int f) {
		CUnitScript* S = u->script;
		++ticks;
		U.sleeping = false;   // anim.lua Loop: every pass starts awake; only this pass's idle test sleeps it again
		Sense(U, u, f);
		Loco(U, S);
		if (U.gear) Gear(U, S);   // anim.lua Loop: Loco.Tick, Work.Tick (only its gear part reaches an engine unit), Aim.Tick
		AimTick(U, S, f, u->IsStunned());   // DS-000044: a stun holds the mount
		// sleep (anim.lua Loop tail)
		float ms = U.quiet ? 1000.0f : (float)tickMs;   // PLACEHOLDER: idle back-off thresholds and times of scripts/pm/anim.lua (no label there)
		if (U.canIdle && ms > 100) {   // PLACEHOLDER: idle back-off thresholds and times of scripts/pm/anim.lua (no label there)
			if (math::fabs(U.vs) <= 0.3f && math::fabs(U.turn) <= 0.05f && AimIdle(U) && !u->beingBuilt   // PLACEHOLDER: idle back-off thresholds and times of scripts/pm/anim.lua (no label there)
				&& (!U.air || (U.tiltStill && U.land && U.agl <= 1 && U.liftSpin < 0.02f && math::fabs(U.pitch) < 0.05f && math::fabs(U.roll) < 0.05f)))   // an aircraft idles landed, spun down, nacelles still; PLACEHOLDER: idle back-off thresholds and times of scripts/pm/anim.lua (no label there)
				++U.idleTicks; else U.idleTicks = 0;
			if (U.idleTicks >= idleTicksN) {
				ms = std::min(8000.0f, std::max(2000.0f, 2.0f * unitCount));   // PLACEHOLDER: idle back-off thresholds and times of scripts/pm/anim.lua (no label there)
				U.sleeping = true;
			}
		} else if (U.slowIdle && ms > 100) {   // DESIGN: anim.lua slowIdle (100 ms): a still rocking hull ticks at most once a second
			if (math::fabs(U.vs) <= 0.3f && math::fabs(U.turn) <= 0.05f && AimIdle(U) && !u->beingBuilt) ms = std::max(ms, 1000.0f);   // PLACEHOLDER: idle back-off thresholds and times of scripts/pm/anim.lua (no label there)
		}
		if (U.first) {
			U.first = false;
			const int frames = (int)math::floor(ms / float(FRAME_LEN));
			if (frames > 1) ms = std::max(1.0f, ms - (U.owner->id % frames) * float(FRAME_LEN));
		}
		U.wakeAt = f + SleepFrames(ms);
	}

	// pm/work.lua Tick, a_gear: the gear is down below GEAR_LOW above the ground, and every tick turns it there again
	static void Gear(Unit& U, CUnitScript* S) {
		U.gearDown = U.agl < 14;   // DESIGN: GEAR_LOW of scripts/pm/work.lua (elmos)
		for (const int p : U.gears) S->Turn(p, 0, 3.0f, U.gearDown ? 0.0f : -1.5f);   // DESIGN: animation tuning of scripts/pm/work.lua
	}

	void Sense(Unit& U, CUnit* u, int f) {
		const float dt = std::max(1, f - U.lastFrame) / float(GAME_SPEED);
		U.dt = dt;
		U.lastFrame = f;
		const float x = u->pos.x, y = u->pos.y, z = u->pos.z;
		const float hd = (float)u->heading * TAU / 65536.0f;   // DESIGN: engine heading units per turn
		if (!U.sensed) { U.sensed = true; U.px = x; U.py = y; U.pz = z; U.hd = hd; U.vs = 0; }
		const float dx = x - U.px, dz = z - U.pz;
		const float dist = math::sqrt(dx * dx + dz * dz);
		const float along = dx * math::sin(hd) + dz * math::cos(hd);
		const float vsPrev = U.vs;
		U.vsPrev = vsPrev;
		U.vs = (along >= 0 ? dist : -dist) / dt;
		U.speed = dist / dt;
		U.turn = Wrap(hd - U.hd) / dt;
		U.acc = (U.vs - vsPrev) / dt;
		U.px = x; U.py = y; U.pz = z; U.hd = hd;
		if (!U.ghSet || dx != 0 || dz != 0) { U.gh = (float)CGround::GetHeightReal((float)x, (float)z, true); U.ghSet = true; }
		U.agl = y - U.gh;
		U.inAir = U.air && U.agl > 3;                // anim.lua Sense: canFly and agl > 3 is "air", else gh >= 0 is "land"; PLACEHOLDER: air threshold of scripts/pm/anim.lua Sense (no label there)
		U.land = !U.inAir && U.gh >= 0;
		// below that, y < -2.5 is "sea floor" (agl < 3) or "under water", else "water surface"; DESIGN: layer thresholds of scripts/pm/anim.lua Sense
		U.layer = U.inAir ? Y_AIR : (U.land ? Y_LAND : (y < -2.5f ? (U.agl < 3 ? Y_FLOOR : Y_UNDER) : Y_SURFACE));
	}

	void GroundTilt(Unit& U, float& p, float& r) {
		if (U.tiltSet && U.tiltX == U.px && U.tiltZ == U.pz && U.tiltH == U.hd) { p = U.tiltP; r = U.tiltR; return; }
		const float3 n = CGround::GetSmoothNormal((float)U.px, (float)U.pz, true);
		const float nx = n.x, ny = n.y, nz = n.z;
		if (ny < 0.01f) { p = 0; r = 0; }   // DESIGN: animation tuning of scripts/pm/loco.lua
		else {
			const float fx = math::sin(U.hd), fz = math::cos(U.hd);
			const float rx = -math::cos(U.hd), rz = math::sin(U.hd);
			const float up = -(nx * fx + nz * fz) / ny;
			const float right = -(nx * rx + nz * rz) / ny;
			p = Deg(math::atan(up)); r = Deg(math::atan(-right));
		}
		U.tiltSet = true; U.tiltX = U.px; U.tiltZ = U.pz; U.tiltH = U.hd; U.tiltP = p; U.tiltR = r;
	}

	// loco.lua SpinTo: a Spin only when the target moved by SPIN_EPS (0.5 rad/s), or to stop
	static void SpinTo(CUnitScript* S, int p, int axis, float speed, float acc, float& last, char& set) {
		if (p < 0) return;
		if (set && math::fabs(last - speed) < 0.5f && (speed != 0 || last == 0)) return;   // DESIGN: animation tuning of scripts/pm/loco.lua
		if (speed == 0) S->StopSpin(p, axis, acc); else S->Spin(p, axis, speed, acc);
		last = speed; set = 1;
	}

	// pm/loco.lua Tick, the parts an engine unit has (Turn(p, axis, dest, speed) in Lua is S->Turn(p, axis, speed, dest))
	// KT1 lint: allow function-size one ported block, scripts/pm/loco.lua Tick
	void Loco(Unit& U, CUnitScript* S) {
		const float dt = U.dt;
		U.t += dt;
		const bool moving = math::fabs(U.vs) > 0.3f;   // DESIGN: animation tuning of scripts/pm/loco.lua
		const bool turning = math::fabs(U.turn) > 0.05f;   // DESIGN: animation tuning of scripts/pm/loco.lua
		const bool rolling = U.loco == L_TREADS || U.loco == L_WHEELS;
		if (rolling || U.loco == L_LEGS) {
			float rate = 0, sl = 0, sr = 0;
			if (moving) { rate = (U.loco == L_LEGS ? math::fabs(U.vs) : U.vs) / U.stride; sl = rate; sr = rate; }   // recheck 03-061 #2: unsigned speed for the leg cycle
			else if (U.spin && turning) {
				const float s = U.turn > 0 ? 1 : -1;
				rate = s * spinRate; sl = -s * spinRate; sr = s * spinRate;
			}
			U.phase = LuaMod(U.phase + rate * dt, 1.0f);
			U.cycle = U.cycle + rate * dt;
			U.rate = rate; U.sl = sl; U.sr = sr;
			if (rolling) {
				for (size_t i = 0; i < U.wheels.size(); ++i) {
					const float side = U.wside[i] > 0 ? sl : sr;
					if (side == 0) continue;
					U.wang[i] = U.wang[i] + side * dt * (U.stride / U.wr);
					S->Turn(U.wheels[i], 0, 40.0f, (float)(-U.wang[i]));   // DESIGN: animation tuning of scripts/pm/loco.lua
				}
			} else {
				float bobAmp = 0;
				if (rate != 0) {
					for (size_t i = 0; i < U.legs.size(); ++i) {
						const float ph = LuaMod(U.phase + U.legOff[i], 1.0f);
						const float a = math::sin(ph * TAU) * U.swing;
						S->Turn(U.legs[i], 0, (float)std::max(1.0f, math::fabs(a - U.legAng[i]) / dt * 1.2f), (float)a);   // DESIGN: animation tuning of scripts/pm/loco.lua
						U.legAng[i] = a;
						if (i < U.feet.size() && U.feet[i] >= 0) {
							const float l = std::max(0.0f, math::cos(ph * 2.0f * PI)) * U.lift;   // Gait.Lift: cos(ph * 2 * math.pi), two roundings; DESIGN: animation tuning of scripts/pm/loco.lua
							S->Turn(U.feet[i], 0, (float)std::max(1.0f, math::fabs(l) / dt * 1.5f), (float)l);   // DESIGN: animation tuning of scripts/pm/loco.lua
						}
					}
					bobAmp = U.bob * U.h * math::fabs(math::sin(U.phase * TAU * U.bobMul));
				} else {
					// recheck 03-061 #1: stopped: the legs and feet settle back to rest (the original drops the walk animator)
					for (size_t i = 0; i < U.legs.size(); ++i) {
						if (U.legAng[i] == 0.0f) continue;
						S->Turn(U.legs[i], 0, Rad(120.0f), 0.0f);   // DESIGN: how fast a stopped walker's legs settle to rest
						if (i < U.feet.size() && U.feet[i] >= 0) S->Turn(U.feet[i], 0, Rad(120.0f), 0.0f);   // DESIGN: same
						U.legAng[i] = 0.0f;
					}
				}
				if (U.base >= 0) S->Move(U.base, 1, 20.0f, (float)bobAmp);   // DESIGN: animation tuning of scripts/pm/loco.lua
			}
		}
		// the body (R8)
		float tp = 0, tr = 0;
		if (U.body == B_TERRAIN && U.land) GroundTilt(U, tp, tr);
		else if (Core::UnitScript::RockBody(U)) {                  // gentle rock (R5, R7): ROCK[band], more while moving
			const float a = U.rockAmp * (moving ? 1.3f : 1.0f);   // DESIGN: animation tuning of scripts/pm/loco.lua
			tr = a * math::sin(U.t * 1.7f); tp = a * 0.6f * math::sin(U.t * 1.2f + 1);   // DESIGN: animation tuning of scripts/pm/loco.lua
			tr += Core::Recoil::TurnRoll(U.turn, U.cap, U.bankRate);   // 03-089: bank into the turn on the piece, atop the rock (cap/bank_rate from the Add descriptor)
		}
		else if (U.body == B_BANK) {
			const float share = std::min(1.0f, math::fabs(U.turn) / U.bankRate);
			tr = (U.turn > 0 ? -1 : 1) * U.cap * share;
			if (math::fabs(U.turn) < 0.01f) tr = 0;   // DESIGN: animation tuning of scripts/pm/loco.lua
		}
		if (U.pfwd && U.loco == L_ROTOR) {                // nose down while speeding up
			const float pit = (U.acc > 0.5f) ? -std::min(U.cap > 0 ? U.cap : 10.0f, U.acc * 1.2f) : 0.0f;   // DESIGN: animation tuning of scripts/pm/loco.lua
			tp = tp + pit;
		}
		const float k = std::min(1.0f, dt / 0.25f);   // DESIGN: animation tuning of scripts/pm/loco.lua
		U.pitch = U.pitch + (tp - U.pitch) * k;
		U.roll = U.roll + (tr - U.roll) * k;
		if (U.base >= 0) {
			if (!(U.rollSentSet && math::fabs(U.roll - U.rollSent) < rollEps && math::fabs(U.pitch - U.pitchSent) < rollEps)) {
				U.rollSentSet = true; U.rollSent = U.roll; U.pitchSent = U.pitch;
				S->Turn(U.base, 2, 6.0f, (float)Rad(U.roll));   // DESIGN: animation tuning of scripts/pm/loco.lua
				S->Turn(U.base, 0, 6.0f, (float)(-Rad(U.pitch)));   // DESIGN: animation tuning of scripts/pm/loco.lua
			}
		}
		// parts per kind (loco.lua Tick): hover (R5), rotor and jet aircraft (R6), ships (R7)
		if (U.loco == L_HOVER) {
			if (U.base >= 0) S->Move(U.base, 1, 6.0f, (float)(U.hoverH * (1 + 0.5f * math::sin(U.t * (moving ? 5.0f : 2.4f)))));   // DESIGN: animation tuning of scripts/pm/loco.lua
			for (size_t i = 0; i < U.fans.size(); ++i)
				SpinTo(S, U.fans[i], 1, moving ? 40.0f : 14.0f, 10.0f, U.fanSpun[i], U.fanSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
		} else if (U.loco == L_WAKE) {
			if (U.base >= 0 && U.body != B_ROCK)
				S->Turn(U.base, 2, 1.0f, (float)Rad(U.layer == Y_SURFACE ? 0.8f * math::sin(U.t * 1.3f) : 0.0f));   // the wake sway 0.8; DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.prop >= 0)
				SpinTo(S, U.prop, 2, moving ? (U.vs >= 0 ? std::min(PROP_MAX, 6 + math::fabs(U.vs) * 0.9f) : -10.0f) : 0.0f, 8.0f, U.propSpun, U.propSet);   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.wakeP >= 0) S->SetVisibility(U.wakeP, Core::UnitScript::ShowWake(U, moving));
		}
		if (U.loco == L_ROTOR || U.loco == L_JET) {
			const bool up = U.inAir || U.agl > 1;
			const float target = up ? 1.0f : 0.0f;
			U.liftSpin = U.liftSpin + (target - U.liftSpin) * std::min(1.0f, dt / (up ? 0.4f : 1.5f));   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.tilt) {
				// descriptor tilt=x:<deg> (owner 2026-11-05): the rotor pieces are nacelles that never spin; below 25% of vmax, or
				// landed, they swing <deg> about x at 30 deg/s (PLACEHOLDER: the owner's bug report, no requirement id)
				const bool slow = (!up) || U.speed < 0.25f * std::max(U.vmax, 1.0f);   // PLACEHOLDER: as loco.lua
				const float want = slow ? U.tiltWant : 0.0f;
				const float step = TILT_DEG_S * dt;   // PLACEHOLDER: as loco.lua
				if (!U.tiltDegSet) { U.tiltDeg = want; U.tiltDegSet = true; }
				U.tiltDeg = U.tiltDeg + std::max(-step, std::min(step, want - U.tiltDeg));
				U.tiltStill = (U.tiltDeg == want);
				for (size_t i = 0; i < U.rotors.size(); ++i) {
					SpinTo(S, U.rotors[i], 1, 0.0f, 6.0f, U.rotSpun[i], U.rotSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
					S->Turn(U.rotors[i], 0, (float)Rad(TILT_DEG_S), (float)Rad(U.tiltDeg));   // DESIGN: animation tuning of scripts/pm/loco.lua
				}
			} else for (size_t i = 0; i < U.rotors.size(); ++i)
				SpinTo(S, U.rotors[i], 1, U.liftSpin > 0.02f ? 38 * U.liftSpin : 0.0f, U.liftSpin > 0.02f ? 8.0f : 6.0f, U.rotSpun[i], U.rotSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
			for (size_t i = 0; i < U.jets.size(); ++i)
				SpinTo(S, U.jets[i], 2, moving ? 60.0f : 8.0f, 20.0f, U.jetSpun[i], U.jetSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.wings && up) {
				const float a = Rad(28) * math::sin(U.t * (moving ? 9 : 6));   // DESIGN: animation tuning of scripts/pm/loco.lua
				S->Turn(U.wingL, 2, 8.0f, (float)a);   // DESIGN: animation tuning of scripts/pm/loco.lua
				S->Turn(U.wingR, 2, 8.0f, (float)(-a));   // DESIGN: animation tuning of scripts/pm/loco.lua
			}
		}
		// trails (loco.lua Trails): the active kinds, then dust and rotor downwash every wake_every moving ticks
		int on = 0;
		for (int b = 0; b < N_TRAIL; ++b) {
			const int kind = 1 << b;
			if (!(U.trails & kind)) continue;
			bool ok = false;
			if (kind == T_DUST || kind == T_TREADS || kind == T_FEET) ok = U.land;
			else if (kind == T_SPRAY) ok = U.layer == Y_SURFACE;
			else if (kind == T_SILT) ok = U.layer == Y_FLOOR;
			else if (kind == T_BUBBLES) ok = U.layer == Y_UNDER || U.layer == Y_FLOOR;
			else if (kind == T_CONTRAIL) ok = U.inAir && U.speed > 0.5f * std::max(U.vmax, 10.0f);   // DESIGN: animation tuning of scripts/pm/loco.lua
			else ok = U.inAir;   // exhaust, thruster_glow
			if (ok) {
				if (moving) U.trailTk[b] = U.t;
				if (U.t - U.trailTk[b] < 1.0f) on |= kind;
			}
		}
		U.trailOn = on;
		if (moving) {
			++U.wakeTick;
			if (U.wakeTick % wakeEvery == 0) {   // loco.lua Trails' fxMove order: dust, spray (and wake), bubbles, silt, downwash
				if (on & T_DUST) Event(FX_DUST, U.owner->id, U.px, U.gh, U.pz);
				if (on & T_SPRAY) { Event(FX_SPRAY, U.owner->id, U.px, 0, U.pz); ++U.wakes; }
				if (on & T_BUBBLES) { Event(FX_BUBBLES, U.owner->id, U.px, -6, U.pz); ++U.bubbles; }   // DESIGN: bubble depth of scripts/pm/loco.lua
				if (on & T_SILT) Event(FX_SILT, U.owner->id, U.px, U.gh + 3, U.pz);   // DESIGN: silt height of scripts/pm/loco.lua
				if (U.loco == L_ROTOR && U.inAir && U.agl < U.washAgl) Event(FX_DOWNWASH, U.owner->id, U.px, U.gh, U.pz);
			}
		}
	}

	// pm/aim.lua Tick: the rest pose (R9)
	void AimTick(Unit& U, CUnitScript* S, int f, bool stunned) {
		// PARITY:AIM-REST-1: structures hold their last aim; mobile mounts go home at the weapon's own turret rates
		const bool holds = U.owner->unitDef->IsImmobileUnit();
		const auto delayOf = [this](const Weapon& w) { return KT1::Core::UnitScript::RestDelayFor(w.restDelayS > 0 ? KT1::Core::Rate::Steps(w.restDelayS) : 0, restDelay); };
		for (size_t i = 0; i < U.W.size(); ++i) {
			Weapon& w = U.W[i];
			if (w.glow >= 0) S->SetVisibility(w.glow, w.charging);   // R8: the glow shows while charging
			const KT1::Core::UnitScript::AimRestStep step = KT1::Core::UnitScript::AimRestTick(f, w.aimFrame, w.rested, delayOf(w), stunned);
			if (step == KT1::Core::UnitScript::AimRestStep::Rest) {
				if (KT1::Core::UnitScript::MountInUse(U.W, i, f, delayOf)) continue;   // N45: the other gun has the mount
				w.rested = true;   // a holding structure still counts as rested, so its tick backs off
				if (holds) continue;
				const float yr = w.yawRate > 0 ? w.yawRate : restRate, pr = w.pitchRate > 0 ? w.pitchRate : restRate;
				if (w.turret >= 0) S->Turn(w.turret, 1, yr, 0.0f);
				if (w.barrel >= 0) S->Turn(w.barrel, 0, pr, 0.0f);
				if (w.barrelb >= 0) S->Turn(w.barrelb, 0, pr, 0.0f);
			} else if (step == KT1::Core::UnitScript::AimRestStep::Clear) w.rested = false;
		}
	}
	static bool AimIdle(const Unit& U) {
		for (const Weapon& w : U.W) if (!(w.rested || w.aimFrame <= -9000) || w.charging) return false;   // DESIGN: never-aimed sentinel
		return true;
	}

	// a wake (Lua Wake: Signal, then StartThread(Loop)) ticks at once, as the new Loop thread runs to its first Sleep inside the call
	// (exactness 2026-11-27: waiting for the rule's next GameFrame put the tick a frame late when the wake came after it)
	void WakeUnit(Unit& U) {
		if (!U.sleeping) return;
		U.sleeping = false; U.idleTicks = 0;
		U.first = true;   // the new Lua Loop thread starts with first = true: its first sleep is staggered by id again
		CUnit* u = U.owner;
		if (u != nullptr && u->script != nullptr) Tick(U, u, gs->frameNum);
		else U.wakeAt = gs->frameNum;
	}

	// ---- Lua ---------------------------------------------------------------------------------------------------------------
	static UnitAnim* Self() { return static_cast<UnitAnim*>(Registry::Get().Find("UnitAnim")); }
	static UnitAnim* Synced(lua_State* L) {
		UnitAnim* r = Self();
		return (r != nullptr && r->OptionalActive() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static UnitAnim* SyncedPresentation(lua_State* L) {
		UnitAnim* r = Self();
		return (r != nullptr && r->PresentationActive() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static int LHasRequiredPresentation(lua_State* L) {
		const UnitAnim* r = Self();
		lua_pushboolean(L, r != nullptr && r->PresentationActive());
		return 1;
	}
	Unit* Get(int id) {
		if (id < 0 || id >= (int)units.size()) return nullptr;
		Unit& U = units[id];
		if (U.owner == nullptr || unitHandler.GetUnit(id) != U.owner) return nullptr;
		return &U;
	}

	static float Num(lua_State* L, int t, const char* k, float d) {
		lua_getfield(L, t, k);
		const float v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : d;
		lua_pop(L, 1);
		return v;
	}
	static bool Flag(lua_State* L, int t, const char* k) {
		lua_getfield(L, t, k);
		const bool v = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return v;
	}
	static int Str(lua_State* L, int t, const char* k, const char* const* names, int n, int d) {
		lua_getfield(L, t, k);
		int v = d;
		if (lua_isstring(L, -1)) { const char* s = lua_tostring(L, -1); for (int i = 0; i < n; ++i) if (strcmp(s, names[i]) == 0) v = i; }
		lua_pop(L, 1);
		return v;
	}
	static void List(lua_State* L, int t, const char* k, std::vector<float>& out, float sub) {
		out.clear();
		lua_getfield(L, t, k);
		if (lua_istable(L, -1)) {
			const int n = (int)lua_objlen(L, -1);
			for (int i = 1; i <= n; ++i) { lua_rawgeti(L, -1, i); out.push_back(lua_isnumber(L, -1) ? lua_tonumber(L, -1) - sub : -1 - sub); lua_pop(L, 1); }
		}
		lua_pop(L, 1);
	}
	static void Pieces(lua_State* L, int t, const char* k, std::vector<int>& out) {
		std::vector<float> d; List(L, t, k, d, 1.0f); out.assign(d.begin(), d.end());
		for (int& p : out) if (p < 0) p = -1;
	}

	static int LAdd(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr) return 0;
		if (id >= (int)r->units.size()) r->units.resize(std::max<size_t>(id + 1, unitHandler.MaxUnits()));
		Unit& U = r->units[id];
		U = Unit();
		U.owner = u;
		static const char* LOCO[] = {"fixed", "treads", "wheels", "legs", "rotor", "jet", "hover", "wake"};
		static const char* BODY[] = {"static", "follow_terrain", "bank", "rock"};
		U.loco = Str(L, 2, "loco", LOCO, 8, L_FIXED);   // DESIGN: Lua stack index and name table size
		U.body = Str(L, 2, "body", BODY, 4, B_STATIC);   // DESIGN: Lua stack index and name table size
		Pieces(L, 2, "fans", U.fans);   // DESIGN: Lua stack index
		U.fanSpun.assign(U.fans.size(), 0); U.fanSet.assign(U.fans.size(), 0);
		U.prop = (int)Num(L, 2, "prop", 0) - 1; U.wakeP = (int)Num(L, 2, "wake", 0) - 1;   // DESIGN: Lua stack index; Lua counts pieces from 1
		U.rockAmp = Num(L, 2, "rock_amp", 0); U.hoverH = Num(L, 2, "hover_h", 0.5f);   // DESIGN: Lua stack index; PLACEHOLDER: loco.lua's hover_h default
		lua_getfield(L, 2, "tilt");   // DESIGN: Lua stack index
		U.tilt = lua_isnumber(L, -1) != 0; U.tiltWant = U.tilt ? lua_tonumber(L, -1) : 0.0f;
		lua_pop(L, 1);
		U.spin = Flag(L, 2, "spin"); U.dust = Flag(L, 2, "dust"); U.quiet = Flag(L, 2, "quiet");   // DESIGN: Lua stack index
		U.air = Flag(L, 2, "air"); U.pfwd = Flag(L, 2, "pfwd"); U.wings = Flag(L, 2, "wings");   // DESIGN: Lua stack index
		U.gear = Flag(L, 2, "gear"); Pieces(L, 2, "gears", U.gears);   // DESIGN: Lua stack index
		// anim.lua canIdle: land locos (not a banking body) and aircraft; slowIdle: a hover or wake hull with a rock body
		const bool hull = U.loco == L_HOVER || U.loco == L_WAKE;
		U.canIdle = !hull && (U.air ? U.body != B_ROCK : (U.body != B_BANK && U.body != B_ROCK));   // anim.lua: rock never idles, air or land
		U.slowIdle = hull && U.body == B_ROCK;
		U.trails = (int)Num(L, 2, "trail", 0);   // DESIGN: Lua stack index
		if (U.dust) U.trails |= T_DUST;             // an older script sends only the dust flag
		U.vmax = Num(L, 2, "vmax", 0); U.washAgl = Num(L, 2, "wash_agl", 0);   // DESIGN: Lua stack index; 0 when the descriptor gives none
		U.wingL = (int)Num(L, 2, "wing_l", 0) - 1; U.wingR = (int)Num(L, 2, "wing_r", 0) - 1;   // DESIGN: Lua stack index; Lua counts pieces from 1
		Pieces(L, 2, "rotors", U.rotors); Pieces(L, 2, "jets", U.jets);   // DESIGN: Lua stack index
		U.rotSpun.assign(U.rotors.size(), 0); U.rotSet.assign(U.rotors.size(), 0);
		U.jetSpun.assign(U.jets.size(), 0); U.jetSet.assign(U.jets.size(), 0);
		U.base = (int)Num(L, 2, "base", 0) - 1;   // DESIGN: Lua stack index; Lua counts pieces from 1
		Pieces(L, 2, "wheels", U.wheels); Pieces(L, 2, "legs", U.legs); Pieces(L, 2, "feet", U.feet);   // DESIGN: Lua stack index
		List(L, 2, "wside", U.wside, 0); List(L, 2, "leg_off", U.legOff, 0);   // DESIGN: Lua stack index
		U.wside.resize(U.wheels.size(), 1); U.wang.assign(U.wheels.size(), 0);
		U.legOff.resize(U.legs.size(), 0); U.legAng.assign(U.legs.size(), 0);
		U.plantHip.assign(U.legs.size(), 0); U.kneeAng.assign(U.legs.size(), 0);
		U.stride = Num(L, 2, "stride", 1); U.wr = Num(L, 2, "wr", 1); U.swing = Num(L, 2, "swing", 0); U.lift = Num(L, 2, "lift", 0);   // PLACEHOLDER: value for a descriptor that gives none
		U.bob = Num(L, 2, "bob", 0); U.h = Num(L, 2, "h", 4); U.bobMul = Num(L, 2, "bob_mul", 1);   // PLACEHOLDER: value for a descriptor that gives none
		U.cap = Num(L, 2, "cap", 0); U.bankRate = Num(L, 2, "bank_rate", 1);   // PLACEHOLDER: value for a descriptor that gives none
		U.t = Num(L, 2, "t", 0);   // PLACEHOLDER: value for a descriptor that gives none
		U.lastFrame = gs->frameNum;
		U.wakeAt = std::numeric_limits<int>::max();   // Start (from script.Create) runs the first tick, as the Lua Create starts the Loop
		lua_getfield(L, 2, "weapons");
		if (lua_istable(L, -1)) {
			const int w = lua_gettop(L);
			const int n = (int)lua_objlen(L, w);
			U.W.resize(n);
			for (int i = 1; i <= n; ++i) {
				lua_rawgeti(L, w, i);
				if (lua_istable(L, -1)) {
					const int e = lua_gettop(L);
					Weapon& W = U.W[i - 1];
					W.yaw = (int)Num(L, e, "yaw", 0) - 1; W.pit = (int)Num(L, e, "pit", 0) - 1;
					W.turret = (int)Num(L, e, "turret", 0) - 1; W.barrel = (int)Num(L, e, "barrel", 0) - 1; W.barrelb = (int)Num(L, e, "barrelb", 0) - 1;
					W.rest = Num(L, e, "rest", 0); W.yawRate = Num(L, e, "yaw_rate", 1); W.pitchRate = Num(L, e, "pitch_rate", 1); W.tol = Num(L, e, "tol", 0);
					W.glow = (int)Num(L, e, "glow", 0) - 1;   // Lua counts pieces from 1
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		auto it = std::lower_bound(r->ids.begin(), r->ids.end(), id);
		if (it == r->ids.end() || *it != id) r->ids.insert(it, id);
		lua_pushboolean(L, 1);
		return 1;
	}
	static int LRemove(lua_State* L) {
		const char* scope = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
		const bool removePresentation = scope == nullptr && lua_toboolean(L, 2);
		const bool removeWork = scope != nullptr && (std::strcmp(scope, "stages") == 0 || std::strcmp(scope, "work") == 0);
		UnitAnim* r = (removePresentation || removeWork) ? SyncedPresentation(L) : Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		if (scope != nullptr) {   // Remove(unitID, "work") (or "stages"): after work.lua's Killed has snapshotted probes
			if (removeWork) { r->stages.erase(id); r->funcs.erase(id); r->miscs.erase(id); r->works.erase(id); r->shields.erase(id); }
			return 0;
		}
		if (removePresentation) { r->rams.erase(id); r->radars.erase(id); r->links.erase(id); return 0; }   // Remove(unitID, true): only its ram, radar and link looks (Killed)
		auto it = std::lower_bound(r->ids.begin(), r->ids.end(), id);
		if (it != r->ids.end() && *it == id) r->ids.erase(it);
		if (id >= 0 && id < (int)r->units.size()) r->units[id].owner = nullptr;
		return 0;
	}
	// script.Create: the first tick now (the Lua Loop thread started in Create runs its first tick before Create returns)
	static int LStart(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		Unit* U = r->Get(luaL_checkint(L, 1));
		if (U == nullptr || U->owner->script == nullptr) return 0;
		r->Tick(*U, U->owner, gs->frameNum);
		return 0;
	}
	// GG.pmTick's ms and n, from the unit script framework's GameFrame: the due ticks now
	static int LRun(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr || r->dispatchingRamImpact) return 0;
		const int tickMs = (int)luaL_checknumber(L, 1);
		const int unitCount = (int)luaL_checknumber(L, 2);
		constexpr int IMPACT_CALLBACK = 3;   // DESIGN (GG.pmTick): optional third Lua argument
		const bool callback = lua_isfunction(L, IMPACT_CALLBACK);
		if (callback) luaL_checkstack(L, 6, __func__);
		r->luaDriven = true;
		r->tickMs = tickMs;
		r->unitCount = unitCount;
		r->RamDue(gs->frameNum, callback ? L : nullptr, IMPACT_CALLBACK);
		if (!r->OptionalActive()) return 0;
		r->RadarDue(gs->frameNum);
		if (!r->ids.empty()) r->TickDue(gs->frameNum);
		return 0;
	}
	// pm/ram.lua Start, from script.Create: { ram, ring_hot, band_hot, ring_glow, band_glow } piece numbers (a missing one: nil);
	// the thread's first run now, as StartThread runs it before Create returns. Its unit dies with it (Killed: RemoveRam)
	static int LAddRam(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		static const char* const NAMES[Core::UnitAnim::N_RAM_PIECE] = {"ram", "ring_hot", "band_hot", "ring_glow", "band_glow"};
		RamUnit M;
		for (int i = 0; i < Core::UnitAnim::N_RAM_PIECE; ++i) M.pieces[i] = (int)Num(L, 2, NAMES[i], 0) - 1;   // Lua piece numbers count from 1
		if (M.pieces[Core::UnitAnim::RP_RAM] < 0) return 0;   // pm/ram.lua Run: a model without the ram piece stays as it is
		M.owner = u;
		r->ramCalls.clear();
		Core::UnitAnim::Ram::Start(M.s, gs->frameNum, u->beingBuilt, FRAME_MS, r->ramCalls);
		r->RamIssue(M, u, r->ramCalls, gs->frameNum);
		r->rams[id] = M;
		lua_pushboolean(L, 1);
		lua_pushnumber(L, M.s.wakeAt);
		return 2;
	}
	// The game commits queue ownership only after the base framework accepted the first ticket.
	static int LUseRamWake(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		const auto it = r->rams.find(luaL_checkint(L, 1));
		if (it != r->rams.end()) it->second.orderedWake = true;
		return 0;
	}

	static int LRamWake(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr || r->dispatchingRamImpact) return 0;
		const int id = luaL_checkint(L, 1);
		auto it = r->rams.find(id);
		CUnit* unit = unitHandler.GetUnit(id);
		if (it == r->rams.end() || !it->second.orderedWake || unit == nullptr
				|| unit != it->second.owner || unit->isDead || unit->script == nullptr) return 0;
		constexpr int IMPACT_CALLBACK = 2;   // DESIGN (UnitAnim.RamWake): optional second Lua argument
		const bool callback = lua_isfunction(L, IMPACT_CALLBACK);
		if (callback) luaL_checkstack(L, 6, __func__);
		if (gs->frameNum >= it->second.s.wakeAt) {
			r->AdvanceRam(id, it->second, unit, gs->frameNum, callback ? L : nullptr, IMPACT_CALLBACK);
			it = r->rams.find(id);
			if (it == r->rams.end() || it->second.owner != unit) return 0;
		}
		lua_pushnumber(L, it->second.s.wakeAt);
		return 1;
	}
	// The script uses its real Sleep / WaitForMove / WaitForTurn call sites for the next native step.
	static int PushRadarWait(lua_State* L, const RadarUnit& M) {
		if (M.s.wait == Core::UnitAnim::DW_SLEEP) {
			lua_pushliteral(L, "sleep");
			lua_pushnumber(L, (M.s.wakeAt - gs->frameNum) * FRAME_MS);
		} else {
			lua_pushstring(L, M.s.wait == Core::UnitAnim::DW_MOVE ? "move" : "turn");
			lua_pushnumber(L, M.pieces[M.s.waitSlot] + 1);
		}
		return 2;
	}
	static int LAddRadar(lua_State* L) {
		const bool scriptWake = lua_isboolean(L, 3);
		UnitAnim* r = scriptWake ? SyncedPresentation(L) : Synced(L);
		if (r == nullptr || (!scriptWake && !Economy::Active())) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		static const char* const NAMES[Core::UnitAnim::N_RADAR_PIECE] = {"mast1", "mast2", "mast3", "spin1", "petal1", "petal2", "petal3", "petal4", "petal5", "petal6"};
		RadarUnit M;
		for (int i = 0; i < Core::UnitAnim::N_RADAR_PIECE; ++i) {
			M.pieces[i] = (int)Num(L, 2, NAMES[i], 0) - 1;   // Lua piece numbers count from 1
			if (M.pieces[i] < 0 || M.pieces[i] >= static_cast<int>(u->script->pieces.size())) return 0;
		}
		M.owner = u;
		M.scriptWake = scriptWake;
		r->radarCalls.clear();
		const bool active = scriptWake ? lua_toboolean(L, 3) : RadarActive(u);
		Core::UnitAnim::Radar::Start(M.s, gs->frameNum, active, FRAME_MS, r->radarCalls);
		r->RadarIssue(M, u, r->radarCalls);
		r->radars[id] = M;
		lua_pushboolean(L, 1);
		return scriptWake ? 1 + PushRadarWait(L, M) : 1;
	}
	static int LRadarWake(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TBOOLEAN);
		const auto it = r->radars.find(id);
		CUnit* u = unitHandler.GetUnit(id);
		if (it == r->radars.end() || !it->second.scriptWake || u == nullptr
				|| u != it->second.owner || u->isDead || u->script == nullptr) return 0;
		RadarUnit& M = it->second;
		const bool active = lua_toboolean(L, 2);
		r->radarCalls.clear();
		if (M.s.wait == Core::UnitAnim::DW_SLEEP) {
			Core::UnitAnim::Radar::StepSleep(M.s, gs->frameNum, active, FRAME_MS, r->radarCalls);
		} else {
			// The script's WaitFor returned. Cancellation also wakes the original Lua at this point.
			Core::UnitAnim::Radar::StepAnim(M.s, gs->frameNum, active, true, FRAME_MS, r->radarCalls);
		}
		r->RadarIssue(M, u, r->radarCalls);
		return PushRadarWait(L, M);
	}
	// pm/radar.lua's probes: phase, masts, petals, sweep and the frame of each step
	static int LRadarState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->PresentationActive()) return 0;
		const auto it = r->radars.find(luaL_checkint(L, 1));
		if (it == r->radars.end()) return 0;
		const RadarState& s = it->second.s;
		static const char* const PHASES[Core::UnitAnim::N_RADAR_PHASE] = {"stowed", "deploying", "deployed", "stowing"};
		lua_newtable(L);
		lua_pushstring(L, PHASES[s.phase]); lua_setfield(L, -2, "phase");
		lua_pushnumber(L, s.masts); lua_setfield(L, -2, "masts");
		lua_pushnumber(L, s.petals); lua_setfield(L, -2, "petals");
		lua_pushnumber(L, s.sweeping ? 1 : 0); lua_setfield(L, -2, "sweep");
		const int32_t t[] = {s.tDeploy, s.tMasts, s.tPetals, s.tSweep, s.tStow, s.tFwd, s.tClosed, s.tStowed};
		static const char* const T[] = {"t_deploy", "t_masts", "t_petals", "t_sweep", "t_stow", "t_fwd", "t_closed", "t_stowed"};
		for (int i = 0; i < 8; ++i) { lua_pushnumber(L, t[i]); lua_setfield(L, -2, T[i]); }   // DESIGN: the eight step frames
		return 1;
	}
	static int LLinkBindingVersion(lua_State* L) {
		lua_pushinteger(L, 1);   // DESIGN: first version of the AddLink(unitID) overload
		return 1;
	}

	// Registration still happens from the first Link.Tick. Only LinkTick issues the piece calls.
	static int LAddLink(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		const bool bindModel = lua_isnone(L, 2);
		if (!bindModel) luaL_checktype(L, 2, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;

		LinkUnit M;
		namespace Link = Core::UnitAnim::Link;
		if (bindModel) {
			if (u->unitDef == nullptr) return 0;
			const auto& pieces = u->localModel.pieces;
			const auto scriptSlot = [&pieces, script = u->script](int32_t index) {
				const auto* piece = &pieces[index];
				const int mapped = script->ModelToScript(index);
				if (mapped >= 0 && script->SafeGetPiece(mapped) == piece) return mapped;
				// A Lua script's flat slots match the model even if an earlier COB script supplied the reverse map.
				return script->SafeGetPiece(index) == piece ? index : -1;
			};
			for (size_t i = 0; i < pieces.size(); ++i)
				Link::BindPiece(M, pieces[i].original->name, static_cast<int32_t>(i), scriptSlot);
			M.cell = Link::Cell(u->unitDef->xsize);   // UnitDefs.xsize is always exported from the unrotated definition
		} else {
			// Lua GetUnitPieceMap numbers count from 1; a missing piece is nil and maps to -1.
			for (int i = 0; i < Core::UnitAnim::N_LINK_PIECE; ++i)
				M.pieces[i] = static_cast<int32_t>(Num(L, 2, Link::PIECE_NAMES[i], 0)) - 1;
			M.cell = luaL_checkfloat(L, 3);
		}
		M.owner = u;
		r->links[id] = M;
		lua_pushboolean(L, 1);
		return 1;
	}
	// pm/link.lua NeighbourOn: a finished, living unit of the same kind (not this one) whose centre is within the radius of the cell
	// beside the side (Spring.GetUnitsInCylinder in synced code: every unit, by midPos, 2D)
	static bool LinkNeighbour(const CUnit* u, float cx, float cz, float radius) {
		const float radSqr = radius * radius;
		QuadFieldQuery qfQuery;
		quadField.GetUnitsExactMid(qfQuery, float3(cx - radius, 0.0f, cz - radius), float3(cx + radius, 0.0f, cz + radius));
		for (const CUnit* o : *qfQuery.units) {
			if (o == u || o->unitDef != u->unitDef || o->isDead || o->beingBuilt) continue;
			if (o->midPos.SqDistance2D(float3(cx, 0.0f, cz)) <= radSqr) return true;
		}
		return false;
	}
	// pm/link.lua Link.Tick, from the unit's Loop tick: heading is the Loop's X.hd (radians)
	static int LLinkTick(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		const float hd = luaL_optfloat(L, 2, 0.0f);
		const auto it = r->links.find(id);
		if (it == r->links.end()) return 0;
		LinkUnit& M = it->second;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u != M.owner || u->script == nullptr) { r->links.erase(it); return 0; }
		const int c = (int)math::floor(math::cos(hd) + 0.5f), sn = (int)math::floor(math::sin(hd) + 0.5f);   // structures turn in quarter steps; DESIGN: + 0.5 rounds to the nearest, as the Lua
		const float radius = Core::UnitAnim::Link::Radius(M.cell);
		bool want[Core::UnitAnim::N_LINK_SIDE];
		for (int k = 0; k < Core::UnitAnim::N_LINK_SIDE; ++k) {
			float wx = 0, wz = 0;
			Core::UnitAnim::Link::Offset(k, c, sn, M.cell, wx, wz);
			want[k] = !u->beingBuilt && LinkNeighbour(u, u->pos.x + wx, u->pos.z + wz, radius);
		}
		r->linkCalls.clear();
		Core::UnitAnim::Link::Tick(M.s, want, r->linkCalls);
		CUnitScript* S = u->script;
		for (const LinkCall& lc : r->linkCalls) {
			const int p = M.pieces[lc.piece];
			if (p < 0) continue;   // the Lua skips a piece the model does not have
			switch (lc.op) {
				case Core::UnitAnim::LK_MOVE_NOW: S->MoveNow(p, lc.axis, lc.dest); break;
				case Core::UnitAnim::LK_MOVE: S->Move(p, lc.axis, lc.speed, lc.dest); break;
				case Core::UnitAnim::LK_SHOW: S->SetVisibility(p, true); break;
				case Core::UnitAnim::LK_HIDE: S->SetVisibility(p, false); break;
			}
		}
		return 0;
	}
	// pm/work.lua, from the first Work.Tick: { piece, group, ... } (Lua piece numbers, group 1 or 2) of a structure's staged pieces
	static int LAddStages(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		StageUnit M;
		const int n = (int)lua_objlen(L, 2);
		for (int i = 1; i + 1 <= n; i += 2) {   // DESIGN: piece, group pairs
			lua_rawgeti(L, 2, i); const int p = (int)lua_tonumber(L, -1) - 1; lua_pop(L, 1);   // Lua piece numbers count from 1
			lua_rawgeti(L, 2, i + 1); const int g = (int)lua_tonumber(L, -1); lua_pop(L, 1);
			if (p < 0 || p >= (int)u->script->pieces.size() || g < 1 || g > Core::UnitAnim::Stage::LAST_GROUP) return 0;
			M.pieces.push_back(p); M.groups.push_back(g);
		}
		M.owner = u;
		r->stages[id] = M;
		lua_pushboolean(L, 1);
		return 1;
	}
	// pm/work.lua StageUpdate, from the unit's Work.Tick
	static int LStageTick(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		const auto it = r->stages.find(id);
		if (it == r->stages.end()) return 0;
		StageUnit& M = it->second;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u != M.owner || u->script == nullptr) { r->stages.erase(it); return 0; }
		r->stageCalls.clear();
		Core::UnitAnim::Stage::Update(M.s, Core::UnitAnim::Stage::Of(u->beingBuilt, u->buildProgress), M.pieces, M.groups, r->stageCalls);
		for (const StageCall& c : r->stageCalls) u->script->SetVisibility(c.piece, c.show);
		return 0;
	}
	// pm/work.lua's build probes: stage, hidden
	static int LStageState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->OptionalActive()) return 0;
		const auto it = r->stages.find(luaL_checkint(L, 1));
		if (it == r->stages.end()) return 0;
		lua_newtable(L);
		lua_pushnumber(L, it->second.s.probeStage); lua_setfield(L, -2, "stage");
		lua_pushnumber(L, it->second.s.hidden); lua_setfield(L, -2, "hidden");
		return 1;
	}
	// Spring.GetUnitCurrentCommand(unitID): the first command, of a factory's queue for new units
	static const Command* FirstCommand(const CUnit* u) {
		const CCommandAI* cai = u->commandAI;
		if (cai == nullptr) return nullptr;
		const CFactoryCAI* fcai = dynamic_cast<const CFactoryCAI*>(cai);
		const CCommandQueue& q = (fcai == nullptr) ? cai->commandQue : fcai->newUnitCommands;
		return q.empty() ? nullptr : &q.front();
	}
	static bool ParamIs1(const CUnit* u, const char* name) {   // (Spring.GetUnitRulesParam(unitID, name) or 0) == 1
		const auto it = u->modParams.find(name);
		if (it == u->modParams.end()) return false;
		const float* f = std::get_if<float>(&it->second.value);
		return f != nullptr && *f == 1.0f;
	}
	// pm/work.lua, from the first Work.Tick: { door1, act1, dep1, lamp1, cdoor, gear1, gear2 } piece numbers (a missing one: nil; the
	// gears as work.lua's ipairs walks them) and { open = "none" | "opens_once" | other, actv, depl, lights, dock, wcyc, carrier, cpose,
	// gear, h }. Refused with system Economy off when it has activation or lights
	static int LAddFunc(lua_State* L) { return AddFunc(L, Synced(L), false); }
	static int LAddRequiredFunc(lua_State* L) { return AddFunc(L, SyncedPresentation(L), true); }
	static int AddFunc(lua_State* L, UnitAnim* r, bool readLuaOperating) {
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		luaL_checktype(L, 3, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		static const char* const NAMES[Core::UnitAnim::N_FUNC_PIECE] = {"door1", "act1", "dep1", "lamp1", "cdoor", "gear1", "gear2"};
		FuncUnit M;
		for (int i = 0; i < Core::UnitAnim::N_FUNC_PIECE; ++i) {
			M.pieces[i] = (int)Num(L, 2, NAMES[i], 0) - 1;   // Lua piece numbers count from 1
			if (M.pieces[i] >= (int)u->script->pieces.size()) return 0;
		}
		Core::UnitAnim::FuncSpec& d = M.d;
		lua_getfield(L, 3, "open");
		const char* open = lua_isstring(L, -1) ? lua_tostring(L, -1) : "none";
		d.open = std::strcmp(open, "none") == 0 ? Core::UnitAnim::FN_OPEN_NONE : (std::strcmp(open, "opens_once") == 0 ? Core::UnitAnim::FN_OPEN_ONCE : Core::UnitAnim::FN_OPEN_FUNCTION);
		lua_pop(L, 1);
		d.actv = Flag(L, 3, "actv"); d.depl = Flag(L, 3, "depl"); d.lights = Flag(L, 3, "lights"); d.dock = Flag(L, 3, "dock");
		d.wcyc = Flag(L, 3, "wcyc"); d.carrier = Flag(L, 3, "carrier"); d.cpose = Flag(L, 3, "cpose"); d.gear = Flag(L, 3, "gear");
		d.h = Num(L, 3, "h", 0);
		d.openS = std::max(0.0f, static_cast<float>(Num(L, 3, "open_s", 0)));
		if (!readLuaOperating && (d.actv || d.lights) && !Economy::Active()) return 0;
		M.owner = u;
		r->funcs[id] = M;
		lua_pushboolean(L, 1);
		return 1;
	}
	// work.lua Tick's function parts, from the unit's Work.Tick: dt (X.dt), work active (X.workState == "active"), a weapon aimed in
	// the last 45 frames (X.W aimFrame), agl (X.agl)
	static int LFuncTick(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		FuncUnit* func = r->FindFunc(id);
		if (func == nullptr) return 0;
		FuncUnit& M = *func;
		const CUnit* u = M.owner;
		Core::UnitAnim::FuncIn in;
		in.dt = luaL_checkfloat(L, 2);
		in.workActive = lua_toboolean(L, 3) != 0;
		in.aimed = lua_toboolean(L, 4) != 0;
		in.agl = luaL_optfloat(L, 5, 0.0f);
		const Core::UnitAnim::FuncSpec& d = M.d;
		in.built = !u->beingBuilt;
		if (d.actv || d.lights) in.operating = Operating(u);
		if (d.open == Core::UnitAnim::FN_OPEN_FUNCTION && !in.workActive) in.fnParam = ParamIs1(u, "anm_function");
		if (d.depl) in.deployed = ParamIs1(u, "anm_deployed");
		if (d.carrier) {
			const Command* fc = FirstCommand(u);
			const int cmd = fc != nullptr ? fc->GetID() : 0;
			in.cargoOp = cmd == CMD_LOAD_UNITS || cmd == CMD_UNLOAD_UNITS || cmd == CMD_UNLOAD_UNIT || ParamIs1(u, "anm_cargo_op");
		}
		if (d.cpose) in.carried = u->GetTransporter() != nullptr;
		r->funcCalls.clear();
		Core::UnitAnim::Function::Tick(M.s, d, in, r->funcCalls);
		r->ApplyFuncCalls(M);
		return 0;
	}
	FuncUnit* FindFunc(int id) {
		const auto it = funcs.find(id);
		if (it == funcs.end()) return nullptr;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u != it->second.owner || u->script == nullptr) { funcs.erase(it); return nullptr; }
		return &it->second;
	}
	void ApplyFuncCalls(const FuncUnit& M) {
		CUnitScript* S = M.owner->script;
		for (const FuncCall& c : funcCalls) {
			const int p = M.pieces[c.piece];
			if (p < 0) continue;   // the Lua skips a piece the model does not have
			switch (c.op) {
				case Core::UnitAnim::FUNC_MOVE: S->Move(p, c.axis, c.speed, c.dest); break;
				case Core::UnitAnim::FUNC_TURN: S->Turn(p, c.axis, c.speed, c.dest); break;
				case Core::UnitAnim::FUNC_SHOW: S->SetVisibility(p, true); break;
				case Core::UnitAnim::FUNC_HIDE: S->SetVisibility(p, false); break;
			}
		}
	}
	// Required work uses the original Lua samples. Call the two parts around ShieldTick in Work.Tick.
	static int LFuncBeforeShield(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		FuncUnit* M = r->FindFunc(luaL_checkint(L, 1));
		if (M == nullptr) return 0;
		Core::UnitAnim::FuncIn in;
		in.dt = luaL_checkfloat(L, 2);
		in.built = lua_toboolean(L, 3);
		in.operating = lua_toboolean(L, 4);
		in.workActive = lua_toboolean(L, 5);  // resolved active work, function param, or unexpired aim
		in.deployed = lua_toboolean(L, 6);
		r->funcCalls.clear();
		Core::UnitAnim::Function::BeforeShield(M->s, M->d, in, r->funcCalls);
		r->ApplyFuncCalls(*M);
		lua_pushboolean(L, true);
		return 1;
	}
	static int LFuncAfterShield(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		FuncUnit* M = r->FindFunc(luaL_checkint(L, 1));
		if (M == nullptr) return 0;
		Core::UnitAnim::FuncIn in;
		in.built = lua_toboolean(L, 2);
		in.operating = lua_toboolean(L, 3);
		in.cargoOp = lua_toboolean(L, 4);
		in.carried = lua_toboolean(L, 5);
		in.agl = luaL_checkfloat(L, 6);
		r->funcCalls.clear();
		Core::UnitAnim::Function::AfterShield(M->s, M->d, in, r->funcCalls);
		r->ApplyFuncCalls(*M);
		return 0;
	}
	// Read the physical piece independently of the registered function slots.
	static int LFuncPieceVisible(lua_State* L) {
		if (SyncedPresentation(L) == nullptr) return 0;
		const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
		const int modelIndex = luaL_checkint(L, 2);
		if (u == nullptr || modelIndex <= 0 || !u->localModel.HasPiece(modelIndex - 1)) return 0;
		lua_pushboolean(L, u->localModel.GetPiece(modelIndex - 1)->GetScriptVisible());
		return 1;
	}
	// work.lua's function probes: door, activate, deploy, lights (a boolean, as the Lua's), cargo_door, carried_pose, gear_down
	static int LFuncState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->PresentationActive()) return 0;
		const int id = luaL_checkint(L, 1);
		const auto it = r->funcs.find(id);
		if (it == r->funcs.end() || it->second.owner == nullptr || unitHandler.GetUnit(id) != it->second.owner) return 0;
		const Core::UnitAnim::FuncState& s = it->second.s;
		lua_newtable(L);
		lua_pushnumber(L, s.doorOpen); lua_setfield(L, -2, "door");
		lua_pushnumber(L, s.actv); lua_setfield(L, -2, "activate");
		lua_pushnumber(L, s.depl); lua_setfield(L, -2, "deploy");
		lua_pushboolean(L, s.lights); lua_setfield(L, -2, "lights");
		lua_pushnumber(L, s.cargo); lua_setfield(L, -2, "cargo_door");
		lua_pushnumber(L, s.carried); lua_setfield(L, -2, "carried_pose");
		lua_pushnumber(L, s.gearDown); lua_setfield(L, -2, "gear_down");
		return 1;
	}
	static bool PieceList(lua_State* L, int t, int nPieces, std::vector<int32_t>& out) {   // a Lua array of piece numbers (from 1)
		out.clear();
		const int n = (int)lua_objlen(L, t);
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, t, i);
			const int p = (int)lua_tonumber(L, -1) - 1;
			lua_pop(L, 1);
			if (p < 0 || p >= nPieces) return false;
			out.push_back(p);
		}
		return true;
	}
	// pm/death.lua Killed: { pieces in pairs(X.map) order }, { pieces M.Throw throws, in order }, { class = a_dclass, variant, delay,
	// base, h, crit, shatter = SFX flags, throw = SFX flags }. Returns true when it made the calls (the Lua then makes none)
	static int LDeathPlay(lua_State* L) {
		UnitAnim* r = SyncedPresentation(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		luaL_checktype(L, 3, LUA_TTABLE);
		luaL_checktype(L, 4, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		const int nPieces = (int)u->script->pieces.size();
		Core::UnitAnim::DeathIn in;
		if (!PieceList(L, 2, nPieces, in.pieces) || !PieceList(L, 3, nPieces, in.thrown)) return 0;
		lua_getfield(L, 4, "class");
		const char* cls = lua_isstring(L, -1) ? lua_tostring(L, -1) : "burst";
		in.cls = std::strcmp(cls, "burst") == 0 ? Core::UnitAnim::DC_BURST : std::strcmp(cls, "crash") == 0 ? Core::UnitAnim::DC_CRASH
			: std::strcmp(cls, "topple") == 0 ? Core::UnitAnim::DC_TOPPLE : std::strcmp(cls, "collapse") == 0 ? Core::UnitAnim::DC_COLLAPSE : Core::UnitAnim::DC_SINK;
		lua_pop(L, 1);
		in.variant = (int)Num(L, 4, "variant", 0);
		in.delay = Num(L, 4, "delay", 0);
		in.base = (int)Num(L, 4, "base", 0) - 1;   // Lua piece numbers count from 1; nil: none
		if (in.base >= nPieces) return 0;
		in.h = Num(L, 4, "h", 0);
		in.crit = Flag(L, 4, "crit");
		in.shatterFlags = (int)Num(L, 4, "shatter", 0);
		in.throwFlags = (int)Num(L, 4, "throw", 0);
		std::vector<Core::UnitAnim::DeathCall> calls;
		Core::UnitAnim::Death::Play(in, calls);
		CUnitScript* S = u->script;
		for (const Core::UnitAnim::DeathCall& c : calls) {
			switch (c.op) {
				case Core::UnitAnim::DTH_STOP_SPIN: S->StopSpin(c.piece, c.axis, c.speed); break;
				case Core::UnitAnim::DTH_EXPLODE: S->Explode(c.piece, c.flags); break;
				case Core::UnitAnim::DTH_HIDE: S->SetVisibility(c.piece, false); break;
				case Core::UnitAnim::DTH_TURN: if (c.speed == 0.0f) S->TurnNow(c.piece, c.axis, c.dest); else S->Turn(c.piece, c.axis, c.speed, c.dest); break;   // Lua Turn: speed 0 is TurnNow
				case Core::UnitAnim::DTH_MOVE: if (c.speed == 0.0f) S->MoveNow(c.piece, c.axis, c.dest); else S->Move(c.piece, c.axis, c.speed, c.dest); break;
			}
		}
		lua_pushboolean(L, 1);
		return 1;
	}
	static float ParamOr0(const CUnit* u, const char* name) {   // Spring.GetUnitRulesParam(unitID, name) or 0 (a number param)
		const auto it = u->modParams.find(name);
		if (it == u->modParams.end()) return 0;
		const float* f = std::get_if<float>(&it->second.value);
		return f != nullptr ? *f : 0;
	}
	// pm/work.lua, from the first Work.Tick: pieces { upg1, spin1, arm_yaw1..4, arm1..4, spinners = { piece, ... } } and spec { upg,
	// sensor = "none" | "spin" | other (nil when the radar look owns spin1), spinners (the Lua's spinner test), axes = { "x"|"y"|"z" },
	// dps = { ... }, dock, h }. The spinner state starts unset (the Lua's X.spinning nil)
	static int LAddMisc(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		luaL_checktype(L, 3, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		const int nPieces = (int)u->script->pieces.size();
		MiscUnit M;
		auto piece = [&](const char* k) { const int p = (int)Num(L, 2, k, 0) - 1; return p < nPieces ? p : -2; };   // DESIGN: argument 2 is the piece table; -2 marks a bad piece
		M.upg = piece("upg1"); M.sensor = piece("spin1");
		static const char* const YAW[Core::UnitAnim::Misc::N_CRANE] = {"arm_yaw1", "arm_yaw2", "arm_yaw3", "arm_yaw4"};
		static const char* const ARM[Core::UnitAnim::Misc::N_CRANE] = {"arm1", "arm2", "arm3", "arm4"};
		for (int k = 0; k < Core::UnitAnim::Misc::N_CRANE; ++k) { M.yaw[k] = piece(YAW[k]); M.arm[k] = piece(ARM[k]); }
		if (M.upg < -1 || M.sensor < -1) return 0;
		for (int k = 0; k < Core::UnitAnim::Misc::N_CRANE; ++k) if (M.yaw[k] < -1 || M.arm[k] < -1) return 0;
		M.hasUpg = Flag(L, 3, "upg");
		lua_getfield(L, 3, "sensor");
		if (lua_isstring(L, -1)) { M.hasSensor = std::strcmp(lua_tostring(L, -1), "none") != 0; M.sensorSpin = std::strcmp(lua_tostring(L, -1), "spin") == 0; }
		lua_pop(L, 1);
		M.hasSpinners = Flag(L, 3, "spinners");
		M.dock = Flag(L, 3, "dock");
		M.h = Num(L, 3, "h", 0);
		if (M.hasSpinners) {
			lua_getfield(L, 2, "spinners"); lua_getfield(L, 3, "axes"); lua_getfield(L, 3, "dps");
			const int n = (int)lua_objlen(L, -3);
			for (int i = 1; i <= n; ++i) {
				lua_rawgeti(L, -3, i); const int p = lua_isnumber(L, -1) ? (int)lua_tonumber(L, -1) - 1 : -1; lua_pop(L, 1);   // nil: the model lacks it
				lua_rawgeti(L, -2, i); const char* ax = lua_isstring(L, -1) ? lua_tostring(L, -1) : "y"; const int axis = (ax[0] == 'x') ? 0 : (ax[0] == 'z' ? 2 : 1); lua_pop(L, 1);   // DESIGN: axis 0 x, 1 y, 2 z
				lua_rawgeti(L, -1, i); const float dps = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0; lua_pop(L, 1);
				if (p >= nPieces) { lua_pop(L, 3); return 0; }
				M.spinPieces.push_back(p); M.spinAxes.push_back(axis); M.spinRads.push_back(Rad(dps));
			}
			lua_pop(L, 3);
		}
		if (M.hasSensor && !Economy::Active()) return 0;   // Operating reads the upkeep (GG.Eco)
		M.owner = u;
		r->miscs[id] = std::move(M);
		lua_pushboolean(L, 1);
		return 1;
	}
	// work.lua Tick's upgrade, sensor and spinners, and the dock cranes: workTarget (X.workTarget or nil), t (X.t), busy (the dock's
	// busy slots as bits: slot k is bit k - 1, from GG.SpcStaging)
	static int LMiscTick(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		const auto it = r->miscs.find(id);
		if (it == r->miscs.end()) return 0;
		MiscUnit& M = it->second;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u != M.owner || u->script == nullptr) { r->miscs.erase(it); return 0; }
		const int target = lua_isnumber(L, 2) ? lua_toint(L, 2) : -1;
		const float t = luaL_optfloat(L, 3, 0.0f);
		const uint32_t busy = (uint32_t)luaL_optint(L, 4, 0);
		std::vector<Core::UnitAnim::MiscCall>& calls = r->miscCalls;
		calls.clear();
		if (M.dock) {   // inside the work block, before the upgrade (other pieces)
			const Core::UnitAnim::Misc::CraneRad cr{Rad(Core::UnitAnim::Misc::CRANE_OUT_DEG), Rad(Core::UnitAnim::Misc::CRANE_WEAVE_DEG),
				Rad(Core::UnitAnim::Misc::CRANE_DROOP_DEG), Rad(Core::UnitAnim::Misc::CRANE_YAW_SPEED_DEG), Rad(Core::UnitAnim::Misc::CRANE_ARM_SPEED_DEG)};
			const float weaveSin = math::sin(float(gs->frameNum) * 2 * PI / (6 * GAME_SPEED));   // DESIGN: work.lua, a 6 s weave
			Core::UnitAnim::Misc::Cranes(M.yaw, M.arm, busy, weaveSin, cr, calls);
		}
		if (M.hasUpg) {
			float prog = ParamOr0(u, "eco_upgrade_progress");   // eco_upgrade.lua
			if (u->beingBuilt) prog = u->buildProgress;
			else if (const CUnit* tg = (target >= 0 ? unitHandler.GetUnit(target) : nullptr)) prog = tg->buildProgress;
			M.upgProgress = prog;
			Core::UnitAnim::Misc::Upgrade(M.upg, prog, M.h, calls);
		}
		if (M.hasSensor) {
			M.sensorOn = Operating(u);
			const float sweep = Rad(55) * math::sin(t * 1.5f);   // PARITY: work.lua rad(55) * sin(X.t * 1.5)
			Core::UnitAnim::Misc::Sensor(M.sensor, M.sensorSpin, M.sensorOn, Rad(60), sweep, calls);   // PARITY: work.lua SPIN_DPS 60
		}
		if (M.hasSpinners) Core::UnitAnim::Misc::Spinners(M.spinState, !u->beingBuilt && u->activated, M.spinPieces, M.spinAxes, M.spinRads, calls);
		CUnitScript* S = u->script;
		for (const Core::UnitAnim::MiscCall& c : calls) {
			switch (c.op) {
				case Core::UnitAnim::MSC_MOVE: S->Move(c.piece, c.axis, c.speed, c.dest); break;
				case Core::UnitAnim::MSC_TURN: S->Turn(c.piece, c.axis, c.speed, c.dest); break;
				case Core::UnitAnim::MSC_SPIN: S->Spin(c.piece, c.axis, c.dest, c.speed); break;
				case Core::UnitAnim::MSC_STOP_SPIN: S->StopSpin(c.piece, c.axis, c.speed); break;
			}
		}
		lua_pushboolean(L, 1);   // ticked; nothing returned: no record (a loaded game: the Lua adds the unit again)
		return 1;
	}
	// work.lua's probes: upgrade (upgrade.progress), sensor ("on" / "off", sensor.spin)
	static int LMiscState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->OptionalActive()) return 0;
		const auto it = r->miscs.find(luaL_checkint(L, 1));
		if (it == r->miscs.end()) return 0;
		lua_newtable(L);
		lua_pushnumber(L, it->second.upgProgress); lua_setfield(L, -2, "upgrade");
		lua_pushstring(L, it->second.sensorOn ? "on" : "off"); lua_setfield(L, -2, "sensor");
		return 1;
	}
	// pm/work.lua, from the first Work.Tick: pieces { arm_yaw, arm, act1 } and spec { work = D.a_work, armfix, prel, pspin, wcyc, h }
	static int LAddWork(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		luaL_checktype(L, 3, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		const int nPieces = (int)u->script->pieces.size();
		WorkUnit M;
		M.armYaw = (int)Num(L, 2, "arm_yaw", 0) - 1; M.arm = (int)Num(L, 2, "arm", 0) - 1; M.act = (int)Num(L, 2, "act1", 0) - 1;   // from 1
		if (M.armYaw >= nPieces || M.arm >= nPieces || M.act >= nPieces) return 0;
		lua_getfield(L, 3, "work");
		const char* k = lua_isstring(L, -1) ? lua_tostring(L, -1) : "none";
		M.kind = std::strcmp(k, "none") == 0 ? Core::UnitAnim::WKD_NONE : std::strcmp(k, "dock_service") == 0 ? Core::UnitAnim::WKD_DOCK
			: std::strcmp(k, "pad_build") == 0 ? Core::UnitAnim::WKD_PAD : Core::UnitAnim::WKD_OTHER;
		lua_pop(L, 1);
		M.armfix = Flag(L, 3, "armfix"); M.prel = Flag(L, 3, "prel"); M.pspin = Flag(L, 3, "pspin"); M.wcyc = Flag(L, 3, "wcyc");
		M.h = Num(L, 3, "h", 0);
		M.owner = u;
		r->works[id] = M;
		lua_pushboolean(L, 1);
		return 1;
	}
	// work.lua WorkState: the unit's build target (Spring.GetUnitIsBuilding), else its reclaim, capture or repair order
	static void WorkHeld(const CUnit* u, const CUnit*& tgt, bool& holding, bool& keyNil, float& key, bool& hasVal, float& val) {
		tgt = nullptr; holding = false; keyNil = false; key = 0; hasVal = false; val = 0;
		if (const CBuilder* b = dynamic_cast<const CBuilder*>(u); b != nullptr && b->curBuild != nullptr) tgt = b->curBuild;
		else if (const CFactory* f = dynamic_cast<const CFactory*>(u); f != nullptr && f->curBuild != nullptr) tgt = f->curBuild;
		if (tgt != nullptr) {
			holding = true; key = (float)tgt->id; hasVal = true;
			val = tgt->buildProgress + tgt->health / std::max(tgt->maxHealth, 1.0f);
			return;
		}
		const Command* c = FirstCommand(u);
		if (c == nullptr) return;
		const int cmd = c->GetID();
		const bool hasP1 = c->GetNumParams() > 0;
		const float p1 = hasP1 ? c->GetParam(0) : 0.0f;
		if (cmd == CMD_RECLAIM && hasP1) {
			holding = true; key = p1;
			if (p1 >= unitHandler.MaxUnits()) {
				const CFeature* fe = featureHandler.GetFeature((int)(p1 - unitHandler.MaxUnits()));
				if (fe != nullptr) { hasVal = true; val = -fe->resources.metal; }
			} else if (const CUnit* o = unitHandler.GetUnit((int)p1); o != nullptr) {
				hasVal = true; val = -o->health;
			}
		} else if (cmd == CMD_CAPTURE || cmd == CMD_REPAIR) {
			holding = true; keyNil = !hasP1; key = p1;
		}
	}
	static float BuildPower(const CUnit* u) {   // (Spring.GetUnitCurrentBuildPower(unitID)) or 1
		if (const CBuilder* b = dynamic_cast<const CBuilder*>(u)) return b->GetNanoPieceCache().GetBuildPower();
		if (const CFactory* f = dynamic_cast<const CFactory*>(u)) return f->GetNanoPieceCache().GetBuildPower();
		return 1;
	}
	// work.lua Tick's work block (ANM-003; the dock cranes are MiscTick's): dt (X.dt), heading (X.hd), t (X.t). Returns the work
	// state ("idle", "active", "paused") and the target id (nil: none); nothing when the unit has no record (the Lua adds it again)
	static int LWorkTick(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		const auto it = r->works.find(id);
		if (it == r->works.end()) return 0;
		WorkUnit& M = it->second;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u != M.owner || u->script == nullptr) { r->works.erase(it); return 0; }
		const float dt = luaL_checkfloat(L, 2), hd = luaL_optfloat(L, 3, 0.0f), now = luaL_checkfloat(L, 4);
		Core::UnitAnim::WorkTrack& w = M.w;
		const CUnit* tgt; bool holding, keyNil, hasVal; float key, val;
		WorkHeld(u, tgt, holding, keyNil, key, hasVal, val);
		const float bp = (holding && !hasVal) ? BuildPower(u) : 1.0f;
		int state = Core::UnitAnim::Work::Step(w, holding, keyNil, key, hasVal, val, bp, now);
		if (M.kind == Core::UnitAnim::WKD_NONE) state = Core::UnitAnim::WK_IDLE;
		w.state = state;
		w.hasTarget = tgt != nullptr; w.target = tgt != nullptr ? tgt->id : 0;
		CUnitScript* S = u->script;
		const int f = gs->frameNum;
		if (M.kind == Core::UnitAnim::WKD_DOCK) {
			// the cranes: MiscTick
		} else if (M.armfix) {
			if (M.armYaw >= 0) {
				const float weave = (state == Core::UnitAnim::WK_ACTIVE) ? Rad(Core::UnitAnim::Work::WEAVE_DEG) * math::sin(float(f) * Core::UnitAnim::Work::WeaveRate(0, float(GAME_SPEED))) : 0.0f;
				S->Turn(M.armYaw, 1, Core::UnitAnim::Work::ARM_FIX_SPEED, Rad(Core::UnitAnim::Work::FIX_NEUTRAL_DEG) + weave);
			}
		} else if (M.armYaw >= 0 && tgt != nullptr && state != Core::UnitAnim::WK_IDLE) {
			const float ox = u->pos.x, oy = u->pos.y, oz = u->pos.z;
			const float mx = tgt->midPos.x, my = tgt->midPos.y, mz = tgt->midPos.z;
			const float rel = Wrap(math::atan2(mx - ox, mz - oz) - hd);
			const float hor = math::sqrt(math::pow(mx - ox, 2.0f) + math::pow(mz - oz, 2.0f));   // DESIGN: Lua's ^ 2 (pow)
			const float top = oy + M.h * Core::UnitAnim::Work::ARM_TOP;
			const float pitch = M.arm >= 0 ? -math::atan((my - top) / std::max(hor, 1.0f)) : 0.0f;
			const auto limits = IsHatchery(*u->unitDef) ? Core::UnitAnim::Work::HatcheryLimits() : Core::UnitAnim::Work::ArmLimits{};
			const auto pose = Core::UnitAnim::Work::ArmPose(rel, pitch, 0, 0, limits);
			S->Turn(M.armYaw, 1, Core::UnitAnim::Work::ARM_SPEED, pose.yaw);
			if (M.arm >= 0) S->Turn(M.arm, 0, Core::UnitAnim::Work::ARM_SPEED, pose.pitch);
		} else if (M.armYaw >= 0 && w.armWas && tgt == nullptr) {
			S->Turn(M.armYaw, 1, Core::UnitAnim::Work::ARM_REST_SPEED, 0);
			if (M.arm >= 0) S->Turn(M.arm, 0, Core::UnitAnim::Work::ARM_REST_SPEED, 0);
		}
		w.armWas = tgt != nullptr;
		if (M.kind == Core::UnitAnim::WKD_PAD) {
			if (tgt != nullptr) {
				w.visible = tgt->buildProgress;
				w.hasProduct = true; w.product = tgt->id;
				w.hasRel = false;
				if (M.pspin) {
					w.prodYaw = LuaMod(w.prodYaw + Rad(Core::UnitAnim::Work::PSPIN_DEG_S) * dt, TAU);
					float3 angles;
					angles[CMatrix44f::ANGLE_P] = 0; angles[CMatrix44f::ANGLE_Y] = -w.prodYaw; angles[CMatrix44f::ANGLE_R] = 0;
					unitHandler.GetUnit(tgt->id)->SetDirVectorsEuler(angles);   // Spring.SetUnitRotation(tgt, 0, -yaw, 0)
					w.yawDeg = Deg(w.prodYaw);
				}
			} else if (w.hasProduct) {
				const CUnit* p = unitHandler.GetUnit(w.product);
				if (p != nullptr && !p->beingBuilt && M.prel) { w.hasRel = true; w.relT0 = (float)f; w.visible = 1; }
				w.hasProduct = false;
			}
			// the release starts at the frame the finished product is held on the pad (LuaRules/Gadgets/anm_hold.lua)
			const auto rp = u->modParams.find("anm_release");
			const float* rpv = (rp != u->modParams.end()) ? std::get_if<float>(&rp->second.value) : nullptr;
			if (M.prel && rpv != nullptr && (!w.hasLastRel || *rpv != w.lastRel)) { w.hasLastRel = true; w.lastRel = *rpv; w.hasRel = true; w.relT0 = *rpv; }
			if (M.arm >= 0 && M.prel && w.hasRel) S->Turn(M.arm, 0, Core::UnitAnim::Work::RELEASE_ARM_SPEED, Core::UnitAnim::Work::RELEASE_ARM);
		}
		if (M.wcyc && M.act >= 0) {
			if (state == Core::UnitAnim::WK_ACTIVE) S->Spin(M.act, 1, Core::UnitAnim::Work::WCYC_SPEED, Core::UnitAnim::Work::WCYC_ACCEL);
			else S->StopSpin(M.act, 1, Core::UnitAnim::Work::WCYC_STOP);
		}
		static const char* const STATES[Core::UnitAnim::N_WORK_STATE] = {"idle", "active", "paused"};
		lua_pushstring(L, STATES[state]);
		if (tgt != nullptr) lua_pushnumber(L, tgt->id); else lua_pushnil(L);
		return 2;
	}
	// work.lua's work probes: visible (product.visible_fraction), yaw (product.yaw), rel_t0 (nil: none; work.release reads it)
	static int LWorkState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->OptionalActive()) return 0;
		const auto it = r->works.find(luaL_checkint(L, 1));
		if (it == r->works.end()) return 0;
		const Core::UnitAnim::WorkTrack& w = it->second.w;
		lua_newtable(L);
		lua_pushnumber(L, w.visible); lua_setfield(L, -2, "visible");
		lua_pushnumber(L, w.yawDeg); lua_setfield(L, -2, "yaw");
		if (w.hasRel) { lua_pushnumber(L, w.relT0); lua_setfield(L, -2, "rel_t0"); }
		return 1;
	}
	// pm/work.lua, from the first Work.Tick of a unit with a shield: pieces { shield } (nil: the model lacks it) and the look as data
	// { idle, life, down_life } (customParams anm_shield_idle_opacity / anm_shield_impact_life, cmb_values look.shield_impact_life,
	// shield_fx.lua CFG idleOpacity / rippleLife / powerDownLife, resolved by the script as before)
	static int LAddShield(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		luaL_checktype(L, 3, LUA_TTABLE);
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->script == nullptr) return 0;
		ShieldUnit M;
		M.piece = (int)Num(L, 2, "shield", 0) - 1;
		if (M.piece >= (int)u->script->pieces.size()) return 0;
		M.look.idle = Num(L, 3, "idle", 0);
		M.look.life = Num(L, 3, "life", 0);
		M.look.downLife = Num(L, 3, "down_life", 0);
		if (!(M.look.downLife > 0)) return 0;   // a fade length the script must give
		M.owner = u;
		r->shields[id] = std::move(M);
		lua_pushboolean(L, 1);
		return 1;
	}
	// work.lua ShieldTick: up (rules param shield_up == 1), frac (the shield's health share, 1 when unknown), events (nil when the
	// gadget has no log; else this unit's new log events in log order, flat: { kind, x, y, z, frame, ... }, kind 1 hit, 2 down,
	// 3 down by collapse)
	static int LShieldTick(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		const auto it = r->shields.find(id);
		if (it == r->shields.end()) return 0;
		ShieldUnit& M = it->second;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u != M.owner || u->script == nullptr) { r->shields.erase(it); return 0; }
		const bool up = lua_toboolean(L, 2);
		const float frac = luaL_optfloat(L, 3, 1.0f);
		if (M.piece >= 0) u->script->SetVisibility(M.piece, up);
		if (lua_istable(L, 4)) {
			const int n = (int)lua_objlen(L, 4);
			constexpr int EV = 5;                       // DESIGN: the script's event stride { kind, x, y, z, frame }
			constexpr int EV_HIT = 1, EV_COLLAPSE = 3;  // DESIGN: event kinds (2: a down by switch-off or energy loss)
			for (int i = 1; i + EV - 1 <= n; i += EV) {
				float v[EV];
				for (int k = 0; k < EV; ++k) { lua_rawgeti(L, 4, i + k); v[k] = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0; lua_pop(L, 1); }
				const int kind = (int)v[0];
				if (kind == EV_HIT) Core::UnitAnim::Shield::Hit(M.t, v[1], v[2], v[3], (int32_t)v[EV - 1]);
				else Core::UnitAnim::Shield::Down(M.t, kind == EV_COLLAPSE, (int32_t)v[EV - 1]);
			}
		}
		Core::UnitAnim::Shield::Step(M.t, up, frac, gs->frameNum, float(GAME_SPEED), M.look);
		lua_pushboolean(L, 1);
		return 1;
	}
	// work.lua's shield probes: visible, flash, opacity, impact = { n, live, age, x, y, z (x, y, z only after a hit) }
	static int LShieldState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->OptionalActive()) return 0;
		const auto it = r->shields.find(luaL_checkint(L, 1));
		if (it == r->shields.end()) return 0;
		const Core::UnitAnim::ShieldTrack& t = it->second.t;
		lua_newtable(L);
		lua_pushboolean(L, t.visible); lua_setfield(L, -2, "visible");
		lua_pushnumber(L, t.flash); lua_setfield(L, -2, "flash");
		lua_pushnumber(L, t.op); lua_setfield(L, -2, "opacity");
		lua_newtable(L);
		lua_pushnumber(L, t.impN); lua_setfield(L, -2, "n");
		lua_pushnumber(L, t.live ? 1 : 0); lua_setfield(L, -2, "live");
		lua_pushnumber(L, t.age); lua_setfield(L, -2, "age");
		if (t.hasImp) {
			lua_pushnumber(L, t.ix); lua_setfield(L, -2, "x");
			lua_pushnumber(L, t.iy); lua_setfield(L, -2, "y");
			lua_pushnumber(L, t.iz); lua_setfield(L, -2, "z");
		}
		lua_setfield(L, -2, "impact");
		return 1;
	}
	// pm/link.lua's probes: mask, n, e, s, w
	static int LLinkState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->PresentationActive()) return 0;
		const auto it = r->links.find(luaL_checkint(L, 1));
		if (it == r->links.end()) return 0;
		const LinkState& s = it->second.s;
		lua_newtable(L);
		const std::string mask = Core::UnitAnim::Link::Mask(s);
		lua_pushstring(L, mask.c_str()); lua_setfield(L, -2, "mask");
		static const char* const KEYS[Core::UnitAnim::N_LINK_SIDE] = {"n", "e", "s", "w"};
		for (int k = 0; k < Core::UnitAnim::N_LINK_SIDE; ++k) { lua_pushnumber(L, s.on[k] ? 1 : 0); lua_setfield(L, -2, KEYS[k]); }
		return 1;
	}
	// pm/ram.lua's probes: h, phase, cycles, t_lift, t_impact, t_hot_on, t_hot_off, hot
	static int LRamState(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr || !r->PresentationActive()) return 0;
		const auto it = r->rams.find(luaL_checkint(L, 1));
		if (it == r->rams.end()) return 0;
		const RamState& s = it->second.s;
		static const char* const PHASES[Core::UnitAnim::N_RAM_PHASE] = {"idle", "lift", "strike", "hold"};
		lua_newtable(L);
		lua_pushnumber(L, s.h); lua_setfield(L, -2, "h");
		lua_pushstring(L, PHASES[s.phase]); lua_setfield(L, -2, "phase");
		lua_pushnumber(L, s.cycles); lua_setfield(L, -2, "cycles");
		lua_pushnumber(L, s.tLift); lua_setfield(L, -2, "t_lift");
		lua_pushnumber(L, s.tImpact); lua_setfield(L, -2, "t_impact");
		lua_pushnumber(L, s.tHotOn); lua_setfield(L, -2, "t_hot_on");
		lua_pushnumber(L, s.tHotOff); lua_setfield(L, -2, "t_hot_off");
		lua_pushnumber(L, s.hot ? 1 : 0); lua_setfield(L, -2, "hot");
		return 1;
	}
	static int LWake(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		if (Unit* U = r->Get(luaL_checkint(L, 1))) r->WakeUnit(*U);
		return 0;
	}
	static int LAimed(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		Unit* U = r->Get(luaL_checkint(L, 1));
		const int n = luaL_checkint(L, 2);
		if (U == nullptr || n < 1 || n > (int)U->W.size()) return 0;
		r->WakeUnit(*U);   // anim.lua wraps AimWeapon: the wake (and its tick) runs before aim.lua records the aim
		U->W[n - 1].aimFrame = gs->frameNum;
		return 0;
	}
	// pm/aim.lua w.cstart: set in BlockShot (the charge starts), cleared in FireWeapon; the glow and the idle test read it
	static int LCharge(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		Unit* U = r->Get(luaL_checkint(L, 1));
		const int n = luaL_checkint(L, 2);
		if (U == nullptr || n < 1 || n > (int)U->W.size()) return 0;
		const bool on = lua_toboolean(L, 3) != 0;
		Weapon& w = U->W[n - 1];
		if (w.charging == on) return 0;
		w.charging = on;
		// no wake: aim.lua BlockShot does not wake the Loop; the idle test only reads charging at the next tick
		return 0;
	}
	// pm/aim.lua AimWeapon poll with the turn bound (aim_bound): 0 = within tolerance, else the frames to sleep
	static int LAimWait(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
		Unit* U = r->Get(luaL_checkint(L, 1));
		const int n = luaL_checkint(L, 2);
		if (u == nullptr || U == nullptr || n < 1 || n > (int)U->W.size()) return 0;
		const float heading = luaL_checknumber(L, 3), pitch = luaL_checknumber(L, 4);
		const Weapon& w = U->W[n - 1];
		CUnitScript* S = u->script;
		const float ptol = std::max(w.tol, 0.02f);   // PLACEHOLDER: tolerance floor of scripts/pm/aim.lua (no label there)
		float ey = 0, ep = 0;
		bool ok = true;
		if (w.yaw >= 0) { const auto* p = S->SafeGetPiece(w.yaw); ey = math::fabs(Wrap((p ? (float)p->GetRotation().y : 0.0f) - heading)); if (ey > w.tol) ok = false; }
		if (w.pit >= 0) { const auto* p = S->SafeGetPiece(w.pit); ep = math::fabs(Wrap(-(p ? (float)p->GetRotation().x : 0.0f) + w.rest - pitch)); if (ep > ptol) ok = false; }
		if (ok) { lua_pushnumber(L, 0); return 1; }
		float lb = 0;
		if (w.yaw >= 0) lb = std::max(lb, (ey - w.tol) / (w.yawRate / float(GAME_SPEED)));
		if (w.pit >= 0) lb = std::max(lb, (ep - ptol) / (w.pitchRate / float(GAME_SPEED)));
		const float skip = math::floor(lb) - 1;
		lua_pushnumber(L, (skip >= 2 && skip < 1e6f) ? SleepFrames(skip * FRAME_MS) : 1);   // DESIGN: bounds of a usable skip count
		return 1;
	}
	static int LState(lua_State* L) {
		UnitAnim* r = Self();
		if (r == nullptr || !r->OptionalActive()) return 0;
		const Unit* U = r->Get(luaL_checkint(L, 1));
		if (U == nullptr) return 0;
		lua_newtable(L);
		lua_pushnumber(L, U->phase); lua_setfield(L, -2, "phase");
		lua_pushnumber(L, U->rate);  lua_setfield(L, -2, "rate");
		lua_pushnumber(L, U->cycle); lua_setfield(L, -2, "cycle");
		lua_pushnumber(L, U->sl);    lua_setfield(L, -2, "side_l");
		lua_pushnumber(L, U->sr);    lua_setfield(L, -2, "side_r");
		lua_pushnumber(L, U->pitch); lua_setfield(L, -2, "pitch");
		lua_pushnumber(L, U->roll);  lua_setfield(L, -2, "roll");
		lua_pushnumber(L, U->vs);    lua_setfield(L, -2, "vs");
		lua_pushnumber(L, U->turn);  lua_setfield(L, -2, "turn");
		lua_pushboolean(L, U->sleeping); lua_setfield(L, -2, "idle");
		lua_pushnumber(L, U->idleTicks); lua_setfield(L, -2, "idle_ticks");
		lua_pushnumber(L, U->trailOn);   lua_setfield(L, -2, "trail");
		lua_pushnumber(L, U->liftSpin);  lua_setfield(L, -2, "lift_spin");
		lua_pushnumber(L, U->t);         lua_setfield(L, -2, "t");
		lua_pushnumber(L, U->wakeTick);  lua_setfield(L, -2, "wake_tick");
		if (U->wakes > 0)   { lua_pushnumber(L, U->wakes);   lua_setfield(L, -2, "wakes"); }     // the Lua probe is nil until the first
		if (U->bubbles > 0) { lua_pushnumber(L, U->bubbles); lua_setfield(L, -2, "bubbles"); }
		if (U->tilt && U->tiltDegSet) { lua_pushnumber(L, U->tiltDeg); lua_setfield(L, -2, "tilt_deg"); }
		lua_pushnumber(L, U->gearDown ? 1 : 0); lua_setfield(L, -2, "gear_down");   // work.lua Init sets gear.down = 0 for every unit
		return 1;
	}
	static int LEvents(lua_State* L) {
		UnitAnim* r = Synced(L);
		if (r == nullptr) return 0;
		lua_createtable(L, (int)r->events.size(), 0);
		for (size_t i = 0; i < r->events.size(); ++i) { lua_pushnumber(L, r->events[i]); lua_rawseti(L, -2, (int)i + 1); }
		r->events.clear();
		return 1;
	}
	static int LConfig(lua_State* L) {
		const UnitAnim* r = Self();
		if (r == nullptr) return 0;
		lua_newtable(L);
		lua_pushnumber(L, r->idleTicksN); lua_setfield(L, -2, "idle_ticks");
		lua_pushnumber(L, r->restDelay);  lua_setfield(L, -2, "rest_delay");
		lua_pushnumber(L, r->restRate);   lua_setfield(L, -2, "rest_rate");
		lua_pushnumber(L, r->rollEps);    lua_setfield(L, -2, "roll_eps");
		lua_pushnumber(L, r->wakeEvery);  lua_setfield(L, -2, "wake_every");
		lua_pushnumber(L, r->spinRate);   lua_setfield(L, -2, "spin_rate");
		lua_pushnumber(L, r->fullUnits);  lua_setfield(L, -2, "full_units");
		lua_pushnumber(L, r->maxMs);      lua_setfield(L, -2, "max_ms");
		lua_pushboolean(L, 1);            lua_setfield(L, -2, "air");   // rotor and jet units (2026-11-27)
		lua_pushboolean(L, 1);            lua_setfield(L, -2, "gear");  // the landing gear of pm/work.lua (S02)
		lua_pushboolean(L, 1);            lua_setfield(L, -2, "s02");   // hover, wake, rock, tilt, charge glow, water trails (S02)
		lua_pushnumber(L, 2);             lua_setfield(L, -2, "events");   // DESIGN: event format 2; Events gives code, id, x, y, z
		return 1;
	}

	bool luaDriven = false;
	bool dispatchingRamImpact = false;   // only while a synchronous callback is on the stack
	lua_State* ramImpactLua = nullptr;
	int ramImpactCallback = 0;
	UnitAnimConfig cfg;
	int idleTicksN = 2, restDelay = 90, wakeEvery = 3, fullUnits = 250, maxMs = 500;   // DESIGN: fallbacks of gamedata/kt1/unitanim.lua, except wakeEvery: PLACEHOLDER there
	float restRate = 1.5f;   // DESIGN: fallback of gamedata/kt1/unitanim.lua
	float rollEps = 0.05f, spinRate = 0.6f;   // DESIGN: fallbacks of gamedata/kt1/unitanim.lua
	int tickMs = 100, unitCount = 0;   // DESIGN: the 100 ms tick (pm_tick.lua)
	std::vector<Unit> units;      // per unit id
	int64_t ticks = 0;            // ticks run this game (the count line)
	std::vector<int> ids;         // registered ids, ascending
	std::vector<float> events;   // unitID (negated: rotor downwash, else dust), x, ground height, z
	std::map<int, RamUnit> rams;   // the ram looks by unit id (ascending)
	std::vector<RamCall> ramCalls;   // one step's piece calls (reused)
	std::map<int, RadarUnit> radars;   // the radar looks by unit id (ascending)
	std::vector<RadarCall> radarCalls;   // one step's piece calls (reused)
	std::map<int, LinkUnit> links;   // the link looks by unit id (ascending)
	std::vector<LinkCall> linkCalls;   // one tick's piece calls (reused)
	std::map<int, StageUnit> stages;   // the build stages by unit id (ascending)
	std::vector<StageCall> stageCalls;   // one tick's piece calls (reused)
	std::map<int, FuncUnit> funcs;   // the function parts by unit id (ascending)
	std::vector<FuncCall> funcCalls;   // one tick's piece calls (reused)
	std::map<int, MiscUnit> miscs;   // the upgrade, sensor, spinners and cranes by unit id (ascending; not saved: see MiscUnit)
	std::vector<Core::UnitAnim::MiscCall> miscCalls;   // one tick's piece calls (reused)
	std::map<int, WorkUnit> works;   // the work blocks by unit id (ascending)
	std::map<int, ShieldUnit> shields;   // the shield looks by unit id (ascending; not saved: see ShieldUnit)
};

} // namespace

KT1_REGISTER_SYSTEM(UnitAnim, 1500, UnitAnim)

} // namespace KT1
