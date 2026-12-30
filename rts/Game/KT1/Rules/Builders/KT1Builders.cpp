/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Builders (version 2). The construction economy's builder walk (ECO-004, ECO-006, ECO-007, ECO-012): which builders have
// work this frame, read in the engine in one call instead of two engine reads per builder (about 370 builders, most of them idle).
//
// Replaces:   the idle-builder test of LuaRules/Gadgets/game_eco.lua's GameFrame (Spring.GetUnitIsBuilding and
//             Spring.GetUnitCommands(b, 0) for every builder, in SortedPairs order); the gadget stays and walks Busy()'s list
//             instead; everything it does with a busy builder (targets, set-up, holds, requests, settlement) is unchanged
// Switch:     mod option kt1_builders (default off)
// Config:     gamedata/kt1/builders.lua or, with kt1_jsonconfig, data/kt1/builders.json (no tuning values; the file says so)
// Unit data:  which unit defs count as factories: pushed once by the gadget (SetFactoryDefs), from its own isFactoryDef
//             customParams kt1_builders_underwater_build_lock = "1" (KT1UnitData.h, read once in Start): a mobile factory
//               that may not build while submerged (10-095; the game sets it on its Tempest/Fatboy analogs only)
// Config:     gamedata/kt1/builders.lua or, with kt1_jsonconfig, data/kt1/builders.json (BuildersConfig.h: both loaders
//             read the same keys, LoadConfig resetting to the defaults first, as Fuel's does)
// Unit data:  which unit defs count as factories: pushed once by the gadget (SetFactoryDefs), from its own isFactoryDef;
//             build bots (10-028): kt1_buildbots=1, kt1_buildbot_total (override) and kt1_buildbot_def (bot def name)
// Timer:      KT1::Builders (each Busy() call)
// Lua:        Spring.KT1.Builders.Busy() -> { unitID, ... } ascending: every builder or factory unit (a CBuilder or CFactory) that is
//               building something, is a factory def, or has a command in its queue; read at the call (synced only)
//             Spring.KT1.Builders.SetFactoryDefs({ defID, ... })   synced only
//             Spring.KT1.Builders.UnderwaterLocked(unitID) -> bool: a flagged unit on Seabed/Sub; read at the call (synced only)
//               Recoil has no per-unit build restriction, so this read hides the build list and refuses new build orders while locked
// Same as the Lua: the gadget visited every builder in ascending id (SortedPairs) and skipped one with no target, not a factory and an
// empty queue; Busy() is that test, made at the same moment (the gadget calls it where its loop starts), in the same order. A
// builder that only becomes busy during the gadget's own loop (an order given by a callback inside it) is seen next frame.
// Underwater (10-095): discard production while locked. Preserve movement and other orders, including a
// return to land. The build menus and command gate read the same live layer, including at completion.
// Determinism: ids ascending; reads synced state only; no thread, clock or hash order.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/Builders/BuildersState.h: the factory defs the gadget pushed once (its
//             Initialize; its saved Lua does not push them again). Busy() reads everything else at the call; its id list is scratch.
//             The underwater flag is per-def data read in Start; it is not saved and no Persist version changes.
// Doc:        game-build docs/engine/rules/builders.md

#include <algorithm>
#include <cstring>
// Build bots (10-028, the Cybran builders KT1's Arachnid inherits; only defs with kt1_buildbots=1 carry them, every other
// race has none): in the walk, a builder with a current build target (the Busy() curBuild test, Doors::Building) spawns
// only its missing bot slots on a ring at the builder and guards the target with the live ones too (reused, never
// respawned; same-team gate: the target must be its own team's). An idle or paused builder (Doors::Paused) sends its bots
// home after the config's delay and silently destroys each that comes within the growing threshold; a dead builder's bots
// die one by one on the stagger instead (noisy). New work cancels a return. The walk runs in the FrameStart phase
// right after that phase's Track consumes UnitCreated/UnitDestroyed (Registry::GameFrame runs before FrameStart, so
// polling there would treat a destroyed/recycled id as live for one frame: a recycled slot could be guard-ordered or
// stagger-killed, and a recycled builder id would inherit the dead builder's entry); slot liveness also verifies the
// unit's def is the builder's bot def. The Living() polls stay as the fallback for units that existed at Start. Bots
// give no build power (their def's rate is
// near zero and the engine pays only the builder's), and the def ships in the game data; a def with no bot def is skipped.
// Determinism: ids ascending, slots ascending; reads synced state only; random draws (pause delay, death stagger) come
// from gsRNG in that fixed order; no thread, clock or hash order.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/Builders/BuildersState.h: the factory defs the gadget pushed once (its
//             Initialize; its saved Lua does not push them again), the bot defs from Start, and each builder's bot slots and
//             return/death frames. Busy() reads everything else at the call; its id list is scratch.
// Doc:        game-build docs/engine/rules/builders.md

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Rules/Builders/BuildersConfig.h"
#include "Game/KT1/Core/Builders/BuildersState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Builders/BuildersState.h"
#include "Game/KT1/Core/Builders/UnderwaterLock.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Builders/BuildersApi.h"
#include "Game/KT1/Rules/Exp/ExpRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace CB = Core::Builders;
using Core::SimHost::Event;
using Core::SimHost::EventType;
using Core::SimHost::MaskOf;
using Core::SimHost::Phase;

constexpr const char* NAME = "Builders";

class Builders : public Rule {
public:
	// saves its state in a saved game (LUA-FREE H06)
	Builders() : Rule({NAME, 2, true, "LuaRules/Gadgets/game_eco.lua (idle-builder test of the builder walk)", false, false, false,
		Core::Registry::Persist::Saved}) {}

	void GameFrame(int) override {
		if (!anyUnderwater) return;
		std::vector<int> locked;
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			if (!Flagged(u->unitDef->id) || u->commandAI == nullptr || u->commandAI->commandQue.empty()) continue;
			if (LockedNow(true, *u)) locked.push_back(u->id);
		}
		for (const int id : locked) {   // removing the front can cause nested callbacks
			CUnit* u = Doors::Living(id);
			if (u == nullptr || u->commandAI == nullptr) continue;
			const auto tags = CB::ProductionTags(u->commandAI->commandQue);
			if (tags.empty()) continue;
			// A CBuilder can also assist a different builder's site. Only its own
			// mobile-factory product should be discarded on submerging.
			int product = Doors::NO_UNIT;
			const int target = Doors::Building(*u);
			if (const Exp* exp = Exp::Find(); exp != nullptr && target != Doors::NO_UNIT) {
				const auto owns = [id, target](const auto& products) {
					const auto it = products.find(target);
					return it != products.end() && it->second == id;
				};
				if (owns(exp->state.underBy) || owns(exp->state.external)) product = target;
			}
			const int opts = SHIFT_KEY | (u->unitDef->IsFactoryUnit() ? CONTROL_KEY : 0);
			const int team = u->team;
			Doors::Order(*u, CMD_REMOVE, tags, opts);
			if (CUnit* frame = Doors::Living(product); frame != nullptr && frame->beingBuilt && frame->team == team)
				Doors::Kill(*frame, false, true);
		}
	}

	static bool ProductionLocked(int unit) {
		auto* r = static_cast<Builders*>(Registry::Get().Find(NAME));
		if (r == nullptr || !r->Enabled() || !r->anyUnderwater) return false;
		const CUnit* u = Doors::Living(unit);
		return u != nullptr && r->Flagged(u->unitDef->id) && LockedNow(true, *u);
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void LoadConfig(const LuaTable& t) override {
		config = BuildersConfig{};   // the Lua path starts from the defaults, as Fuel's does
		config.spawnY = t.GetFloat("spawn_y", config.spawnY);
		config.ringRadius = t.GetFloat("ring_radius", config.ringRadius);
		config.startAngle = t.GetFloat("start_angle", config.startAngle);
		config.returnS = t.GetFloat("return_s", config.returnS);
		config.pauseBaseS = t.GetFloat("pause_base_s", config.pauseBaseS);
		config.pauseSpanS = t.GetFloat("pause_span_s", config.pauseSpanS);
		config.returnElevation = t.GetFloat("return_elevation", config.returnElevation);
		config.pollTicks = t.GetInt("poll_ticks", config.pollTicks);
		config.thresholdStart = t.GetFloat("threshold_start", config.thresholdStart);
		config.thresholdStep = t.GetFloat("threshold_step", config.thresholdStep);
		config.killStaggerMinTicks = t.GetInt("kill_stagger_min_ticks", config.killStaggerMinTicks);
		config.killStaggerSpanTicks = t.GetInt("kill_stagger_span_ticks", config.killStaggerSpanTicks);
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("spawn_y", config.spawnY);
		v.Add("ring_radius", config.ringRadius);
		v.Add("start_angle", config.startAngle);
		v.Add("return_s", config.returnS);
		v.Add("pause_base_s", config.pauseBaseS);
		v.Add("pause_span_s", config.pauseSpanS);
		v.Add("return_elevation", config.returnElevation);
		v.Add("poll_ticks", config.pollTicks);
		v.Add("threshold_start", config.thresholdStart);
		v.Add("threshold_step", config.thresholdStep);
		v.Add("kill_stagger_min_ticks", config.killStaggerMinTicks);
		v.Add("kill_stagger_span_ticks", config.killStaggerSpanTicks);
	}

	void Start() override {
		state.Reset(unitDefHandler->NumUnitDefs());
		BuildDefs();
		{
			const int nd = unitDefHandler->NumUnitDefs();
			underwaterDef.assign(nd + 1, 0);
			for (int d = 1; d <= nd; ++d)
				underwaterDef[d] = DefBool(unitDefHandler->GetUnitDefByID(d), "builders", "underwater_build_lock", false) ? 1 : 0;
			anyUnderwater = std::find(underwaterDef.begin(), underwaterDef.end(), 1) != underwaterDef.end();
		}
		RegisterPhases();
	}

private:
	// KT1 hot: the bot walk, run from the FrameStart phase after Track(c) (RegisterPhases below), never from
	// GameFrame: Registry::GameFrame runs before Phases::Run(FrameStart), so the events of the last step would
	// land a frame late and a destroyed/recycled id would poll as live in between
	void BotWalk(int f) {
		// a dead builder is out of the active walk: its bots die one by one on the stagger
		std::vector<int32_t> tracked;
		for (const auto& kv : state.builders) tracked.push_back(kv.first);
		for (const int32_t id : tracked) {
			const auto it = state.builders.find(id);
			// killAt >= 0 (set by the UnitDestroyed phase below, or scheduled here as a fallback) marks the builder
			// dying even if its id has since been recycled to a new unit
			if (it == state.builders.end() || (it->second.killAt < 0 && Doors::Living(id) != nullptr)) continue;
			Core::Builders::Builder& b = it->second;
			const auto anyLive = [this, &b] {
				for (const int32_t s : b.slots)
					if (s >= 0 && BotAny(s) != nullptr) return true;
				return false;
			};
			if (!anyLive()) {
				for (const int32_t s : b.slots)
					if (s >= 0) state.botOwner.erase(s);
				state.builders.erase(it);
				continue;
			}
			if (b.killAt < 0) b.killAt = f + Stagger();
			if (f < b.killAt) continue;
			for (size_t i = 0; i < b.slots.size(); ++i) {   // the first live bot, noisy (it goes off as the Lua's Kill did)
				CUnit* bot = b.slots[i] >= 0 ? BotAny(b.slots[i]) : nullptr;
				if (bot == nullptr) {
					if (b.slots[i] >= 0 && Doors::Living(b.slots[i]) != nullptr) DropBot(b, i);   // the id was recycled to a non-bot: our bot is gone, drop the slot
					continue;
				}
				Doors::Kill(*bot, true, false);
				DropBot(b, i);
				break;
			}
			if (anyLive()) b.killAt = f + Stagger();
			else {
				for (const int32_t s : b.slots)
					if (s >= 0) state.botOwner.erase(s);
				state.builders.erase(it);
			}
		}

		std::vector<int>& ids = this->ids;
		ids.clear();
		const bool botsOnly = (Core::Move::matchSpeed.ruleDirect & Core::Move::RULE_BOTS) != 0;
		const auto add = [&ids](const CUnit* u) {
			const CBuilder* b = dynamic_cast<const CBuilder*>(u);
			const CFactory* fc = (b == nullptr) ? dynamic_cast<const CFactory*>(u) : nullptr;
			if (b != nullptr || fc != nullptr) ids.push_back(u->id);
		};
		if (botsOnly) KT1::ForUnitsOfDefs(botOwnerDefs, add);   // the engine's own lists; the walk below skips the others anyway
		else for (const CUnit* u : unitHandler.GetActiveUnits()) add(u);
		std::sort(ids.begin(), ids.end());
		const std::vector<int> walk = ids;   // a copy: the loop enters synced Lua (Create/Order/Kill), which may call Busy()

		for (const int32_t id : walk) {
			CUnit* u = Doors::Living(id);
			if (u == nullptr || u->beingBuilt) continue;
			const Core::Builders::DefInfo& d = state.Of(u->unitDef->id);
			if (!d.botEnabled || d.botDefId == 0 || state.botOwner.count(id) > 0) continue;   // no bot def: no-ops
			Core::Builders::Builder& b = state.builders[id];
			if (b.killAt >= 0) continue;   // a dying builder's entry: its id may already belong to a new unit
			if (b.total <= 0) {   // the count is fixed once, at first sight
				b.total = Core::Builders::BotCount(d.botTotal, u->unitDef->buildSpeed);
				b.slots.assign(static_cast<size_t>(std::max(0, b.total)), -1);
			}
			std::vector<bool> alive(b.slots.size(), false);
			bool anyLive = false;
			for (size_t i = 0; i < b.slots.size(); ++i) {
				if (b.slots[i] >= 0 && Bot(b.slots[i], d.botDefId) != nullptr) { alive[i] = true; anyLive = true; }
				else if (b.slots[i] >= 0) { state.botOwner.erase(b.slots[i]); b.slots[i] = -1; }
			}
			const int32_t target = Doors::Building(*u);   // the Busy() curBuild test (Doors.cpp)
			CUnit* t = target != Doors::NO_UNIT ? Doors::Living(target) : nullptr;
			const UnitDef* botDef = (t != nullptr && t->team == u->team) ? unitDefHandler->GetUnitDefByID(d.botDefId) : nullptr;
			if (target != Doors::NO_UNIT && !Doors::Paused(*u) && botDef != nullptr) {
				b.returnAt = -1; b.returning = false; b.threshold = 0; b.nextCheck = 0;   // own-team work cancels a return
				const bool retask = b.guardTarget != target;
				const std::vector<int32_t> need = Core::Builders::SlotsToSpawn(alive, b.total);
				for (const int32_t slot : need) {
					if (slot < 0 || slot >= b.total) continue;
					const float a = config.startAngle
						+ (b.total > 0 ? 2 * math::PI * static_cast<float>(slot) / static_cast<float>(b.total) : 0.0f);
					CUnit* bot = Doors::Create(botDef, u->pos.x + config.ringRadius * math::cos(a), u->pos.y + config.spawnY,
						u->pos.z + config.ringRadius * math::sin(a), 0, u->team);
					if (bot == nullptr) continue;
					bot->neutral = true;   // untargetable while it works, as the docked drones are
					b.slots[static_cast<size_t>(slot)] = bot->id;
					state.botOwner[bot->id] = id;
					alive[static_cast<size_t>(slot)] = true;
				}
				for (size_t i = 0; i < b.slots.size(); ++i) {
					CUnit* bot = alive[i] && b.slots[i] >= 0 ? Bot(b.slots[i], d.botDefId) : nullptr;
					if (bot == nullptr) continue;
					const bool spawned = std::find(need.begin(), need.end(), static_cast<int32_t>(i)) != need.end();
					if (retask || spawned) Doors::Order(*bot, CMD_GUARD, {static_cast<float>(target)});
				}
				b.guardTarget = target;
				continue;
			}
			b.guardTarget = -1;
			if (!anyLive) { b.returnAt = -1; b.returning = false; b.threshold = 0; continue; }
			if (b.returnAt < 0 && !b.returning) {
				const float delayS = Doors::Paused(*u) ? config.pauseBaseS + config.pauseSpanS * gsRNG.NextFloat() : config.returnS;
				b.returnAt = f + Core::Rate::Steps(delayS);
				b.threshold = config.thresholdStart;
			}
			if (b.returnAt < 0 || f < b.returnAt) continue;
			if (!b.returning) {
				b.returning = true;
				b.nextCheck = f + Core::Rate::Of30(config.pollTicks);
				for (const int32_t s : b.slots)
					if (CUnit* bot = s >= 0 ? Bot(s, d.botDefId) : nullptr)
						Doors::Order(*bot, CMD_MOVE, {u->pos.x, u->pos.y + config.returnElevation, u->pos.z});
			} else if (f >= b.nextCheck) {
				b.nextCheck = f + Core::Rate::Of30(config.pollTicks);
				bool still = false;
				for (size_t i = 0; i < b.slots.size(); ++i) {
					CUnit* bot = b.slots[i] >= 0 ? Bot(b.slots[i], d.botDefId) : nullptr;
					if (bot == nullptr) continue;
					if (bot->pos.SqDistance2D(u->pos) < b.threshold) { Doors::Kill(*bot, false, true); DropBot(b, i); }   // silent
					else {   // re-Move to the builder's current place, as the Lua's return thread did every cycle
						still = true;
						Doors::Order(*bot, CMD_MOVE, {u->pos.x, u->pos.y + config.returnElevation, u->pos.z});
					}
					b.threshold += config.thresholdStep;   // per bot per check
				}
				if (!still) { b.returning = false; b.returnAt = -1; b.threshold = 0; }
			}
		}
	}

public:
	uint32_t SaveVersion() const override { return Core::Builders::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != Core::Builders::SAVE_VERSION || !state.Load(in)) return false;
		RefreshBotDefs();   // the loaded defs replace Start's: the bot def set follows them
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Busy", LBusy);
		LuaPushRawNamedCFunc(L, "SetFactoryDefs", LSetFactoryDefs);
		LuaPushRawNamedCFunc(L, "UnderwaterLocked", LUnderwaterLocked);
	}

private:
	static Builders* SyncedSelf(lua_State* L) {
		Builders* r = static_cast<Builders*>(Registry::Get().Find("Builders"));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static int LBusy(lua_State* L) {
		Builders* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		ScopedTimer t(hashString("KT1::Builders"));
		std::vector<int>& ids = r->ids;
		ids.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			const CBuilder* b = dynamic_cast<const CBuilder*>(u);
			const CFactory* f = (b == nullptr) ? dynamic_cast<const CFactory*>(u) : nullptr;
			if (b == nullptr && f == nullptr) continue;
			const int d = u->unitDef->id;
			bool busy = (b != nullptr && b->curBuild != nullptr) || (f != nullptr && f->curBuild != nullptr);
			if (!busy && r->state.IsFactory(d)) busy = true;
			if (!busy && u->commandAI != nullptr && !u->commandAI->commandQue.empty()) busy = true;
			if (busy) ids.push_back(u->id);
		}
		std::sort(ids.begin(), ids.end());   // the active list is in synced order, not id order
		lua_createtable(L, (int)ids.size(), 0);
		for (size_t i = 0; i < ids.size(); ++i) { lua_pushnumber(L, ids[i]); lua_rawseti(L, -2, (int)i + 1); }
		return 1;
	}

	static int LUnderwaterLocked(lua_State* L) {
		Builders* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		CUnit* u = Doors::Unit(luaL_checkint(L, 1));
		const bool locked = (u != nullptr) && LockedNow(r->Flagged(u->unitDef->id), *u);
		lua_pushboolean(L, locked);
		return 1;
	}

	static int LSetFactoryDefs(lua_State* L) {
		Builders* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		std::vector<int> defs;
		for (int i = 1; ; ++i) {
			lua_rawgeti(L, 1, i);
			if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
			defs.push_back(lua_toint(L, -1));
			lua_pop(L, 1);
		}
		r->state.SetFactories(defs);
		return 0;
	}

	bool Flagged(int d) const { return d >= 0 && d < static_cast<int>(underwaterDef.size()) && underwaterDef[d] != 0; }

	// the movement layer (CSupComGroundMoveType::GetLayerName), as KT1TargetingWorld maps it; a unit with
	// no such move type, or a name it does not return today, is Unknown (no lock by itself)
	static CB::Layer LayerOf(const CUnit& u) {
		const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(u.moveType);
		if (mt == nullptr || u.moveDef == nullptr) return CB::Layer::Unknown;
		const char* name = mt->GetLayerName();
		if (std::strcmp(name, "seabed") == 0) return CB::Layer::Seabed;
		if (std::strcmp(name, "water") == 0) return CB::Layer::Water;
		if (std::strcmp(name, "sub") == 0) return CB::Layer::Sub;
		if (std::strcmp(name, "land") == 0) return CB::Layer::Land;
		return CB::Layer::Unknown;
	}

	static bool LockedNow(bool flagged, const CUnit& u) { return CB::Locked(flagged, LayerOf(u)); }

	std::vector<char> underwaterDef;   // per def id: kt1_builders_underwater_build_lock (read in Start, not saved)
	bool anyUnderwater = false;
	void RegisterPhases() {
		const auto mask = MaskOf(EventType::UnitCreated) | MaskOf(EventType::UnitDestroyed);
		Phases::Add(NAME, Phase::FrameStart, 0, mask, [this](const SimContext& c) { Track(c); BotWalk(c.frame); });
	}

	// Unit ids are recycled, so liveness by polling alone can resurrect a dead builder or bot as a new unit.
	// A destroyed bot's slot and owner go now, a destroyed builder starts its stagger now (killAt >= 0 marks it
	// dying), and a still-dying builder whose id is created again has its remaining bots finished and its entry
	// dropped. Units that existed at Start raise no event: BotWalk's Living() polls stay the fallback.
	void Track(const SimContext& c) {
		c.events.ForEachRaised([this, &c](const Event& e) {
			if (e.type == EventType::UnitDestroyed) {
				const auto owner = state.botOwner.find(e.id);
				if (owner != state.botOwner.end()) {
					const int32_t bId = owner->second;
					state.botOwner.erase(owner);
					const auto bIt = state.builders.find(bId);
					if (bIt != state.builders.end())
						for (int32_t& s : bIt->second.slots)
							if (s == e.id) s = -1;
				}
				const auto it = state.builders.find(e.id);
				if (it != state.builders.end() && it->second.killAt < 0) it->second.killAt = c.frame + Stagger();
			} else if (e.type == EventType::UnitCreated) {
				const auto it = state.builders.find(e.id);
				if (it == state.builders.end() || it->second.killAt < 0) return;
				Core::Builders::Builder& b = it->second;
				for (const int32_t s : b.slots) {
					if (CUnit* bot = s >= 0 ? BotAny(s) : nullptr) Doors::Kill(*bot, true, false);
					if (s >= 0) state.botOwner.erase(s);
				}
				state.builders.erase(it);
			}
		});
	}

	void BuildDefs() {
		for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
			if (ud.id <= 0 || static_cast<size_t>(ud.id) >= state.defs.size()) continue;
			Core::Builders::DefInfo d;
			d.botEnabled = DefParams::Is(ud, "kt1_buildbots", "1");
			if (const auto n = DefParams::Num(ud, "kt1_buildbot_total"))
				d.botTotal = std::min<int32_t>(Core::Builders::BOT_TOTAL_MAX,
					std::max<int32_t>(0, static_cast<int32_t>(std::floor(*n))));
			const std::string name = DefParams::Text(ud, "kt1_buildbot_def");
			const UnitDef* bot = name.empty() ? nullptr : unitDefHandler->GetUnitDefByName(name);
			d.botDefId = bot != nullptr ? bot->id : 0;
			state.defs[static_cast<size_t>(ud.id)] = d;
		}
		RefreshBotDefs();
	}

	// a slot id is a bot only while it still holds a unit of a bot def: ids are recycled, and a kill/create
	// earlier in this step (before this FrameStart run) has not been delivered yet, so liveness alone could
	// guard-order or kill whatever now holds the id. Bot wants the builder's own bot def; BotAny (a dead
	// builder's entry, whose def is no longer at hand) wants any enabled def's bot def
	CUnit* Bot(int32_t id, int32_t botDefId) const {
		CUnit* bot = Doors::Living(id);
		return bot != nullptr && bot->unitDef->id == botDefId ? bot : nullptr;
	}
	CUnit* BotAny(int32_t id) const {
		CUnit* bot = Doors::Living(id);
		return bot != nullptr && IsBotDef(bot->unitDef->id) ? bot : nullptr;
	}
	bool IsBotDef(int32_t defId) const { return std::binary_search(botDefIds.begin(), botDefIds.end(), defId); }
	void RefreshBotDefs() {
		botDefIds.clear();
		botOwnerDefs.clear();
		for (size_t def = 0; def < state.defs.size(); ++def) {
			const auto& d = state.defs[def];
			if (!d.botEnabled || d.botDefId == 0) continue;
			botDefIds.push_back(d.botDefId);
			if (def > 0) botOwnerDefs.push_back(static_cast<int>(def));   // 0 is no def: the engine keeps all of a team's units there
		}
		std::sort(botDefIds.begin(), botDefIds.end());
		botDefIds.erase(std::unique(botDefIds.begin(), botDefIds.end()), botDefIds.end());
	}

	int32_t RandBelow(int32_t n) { return n > 1 ? static_cast<int32_t>(gsRNG.NextInt(static_cast<uint32_t>(n))) : 0; }
	int32_t Stagger() { return Core::Rate::Of30(config.killStaggerMinTicks) + RandBelow(Core::Rate::Of30(config.killStaggerSpanTicks)); }
	void DropBot(Core::Builders::Builder& b, size_t slot) {
		if (b.slots[slot] >= 0) state.botOwner.erase(b.slots[slot]);
		b.slots[slot] = -1;
	}

	BuildersConfig config;
	Core::Builders::State state;    // per def id: the gadget's isFactoryDef and bot defs; per builder: its bots (saved)
	std::vector<int> ids;           // scratch (not state: cleared before each use)
	std::vector<int> botOwnerDefs;  // scratch (not state): the defs that have helper bots
	std::vector<int32_t> botDefIds; // scratch (not state): the enabled bot def ids, sorted (BotAny)
};

} // namespace

bool BuildersApi::ProductionLocked(int unit) { return Builders::ProductionLocked(unit); }

KT1_REGISTER_SYSTEM(Builders, 700, Builders)

} // namespace KT1
