/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Targeting (version 1). The game's target choice around the fork's engine step (DESIGN, CMB-004 v2 withdrawn; the rules in
// Core/Targeting/TargetState.h): it feeds the step its ranks, rules and guns, counts shots in flight, answers the order and
// weapon-target call-ins, and runs the command unit's gun. Ported from cmb_targeting.lua and unit_cmd_gun.lua as the Lua
// has them (LUA-FREE S19; port, then correct).
//
// Replaces:   LuaRules/Gadgets/cmb_targeting.lua, LuaRules/Gadgets/unit_cmd_gun.lua (they run when off or in check)
// Switch:     kt1_targeting = "" (the family decides) / 0 / 1 / check; family combat (kt1_fam_combat)
// Config:     gamedata/kt1/targeting.lua (Core/Targeting/TargetingConfig.h)
// Phases:     FrameStart  the command guns, until unit_cmd_gun calls CallsStepGuns; then from its GameFrame (layer 0,
//                         after ord_orders: Spring.KT1.Targeting.StepGuns), where the Lua ran
//             call-ins    units, orders and shots as the gadget took them (an event client: UnitCreated, UnitDestroyed,
//                         UnitCommand, ProjectileCreated, ProjectileDestroyed): the engine step gets its calls in the event
//                         order and sees them at its next run, ahead of the next FrameStart, as it saw the Lua's
// Allow:      AllowCommand (CMB-018 R4 refusals; a fire-state order wakes the unit's guns), AllowWeaponTarget
// State:      Core TargetState: command guns, focus, in-flight damage, answers; synced columns when on
// Saved game: Persist::Saved (LUA-FREE H06), Core/Targeting/TargetSave.h: TargetState in slot order, the gunner list, the shots
//             in flight, and AtPlace / CallsStepGuns as the gadgets set them. The engine step is saved by the engine
//             (SupComTargeting::SaveState). Rebuilt, not saved: defs, ranks, params. A load in check mode is refused.
// Writes:     the engine step (SupComTargeting::*), weapon targets, rules params cmb_refused and cmb_refused_frame; none
//             in check
// Check:      native "gun" (the command gun's target per unit per step), "inflight" (target, on each change), "scan_due"
//             (each gun's first scan at creation), "refusal" (an attack order's reason), "AllowCommand" (reported by the
//             rule itself: from the chain, or from Ask at cmb_targeting's place). The gadgets answer the same keys.
// Doc:        game-build docs/engine/rules/targeting.md

#include <algorithm>
#include <cstdint>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Data/Check.h"
#include "KT1TargetingDefs.h"
#include "KT1TargetingRule.h"
#include "KT1TargetingWorld.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Targeting/TargetSave.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SyncState.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "TargetingBridge.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1::Targeting {
constexpr int PREGAME_ORDER = -1;   // DESIGN: the pre-game replay (check mode) runs before the command guns (order 0)

namespace TG = Core::Targeting;
using Core::SimHost::Event;
using Core::SimHost::Phase;

namespace {

TargetingRule* live = nullptr;

void ReadGunConfig(const LuaTable& t, TG::CommandGunConfig& g) {
	g.weapon = t.GetString("weapon", g.weapon);
	g.scan_interval_s = t.GetFloat("scan_interval_s", g.scan_interval_s);
	g.engage_inset_mu = t.GetFloat("engage_inset_mu", g.engage_inset_mu);
	g.tracking_factor = t.GetFloat("tracking_factor", g.tracking_factor);
	g.range_min_mu = t.GetFloat("range_min_mu", g.range_min_mu);
	g.range_max_mu = t.GetFloat("range_max_mu", g.range_max_mu);
	const LuaTable list = t.SubTable("priorities");
	if (!list.IsValid()) return;
	g.priorities.clear();
	for (int i = 1; i <= list.GetLength(); ++i) g.priorities.push_back({list.GetString(i, "")});
}

} // namespace

// saves its state in a saved game (LUA-FREE H06; Core/Targeting/TargetSave.h)
TargetingRule::TargetingRule()
	: Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_targeting.lua", false, true, false, Core::Registry::Persist::Saved}) {}

uint32_t TargetingRule::SaveVersion() const { return TG::SAVE_VERSION; }

void TargetingRule::Save(Core::Registry::Writer& out) const {
	TG::RuleSave rule;
	rule.atPlace = atPlace;
	rule.luaStepsGuns = luaStepsGuns;
	rule.preGamePending = !preGame.empty();
	rule.engageInsetMu = config.engage_inset_mu;
	rule.retargetSkipS = config.retarget_skip_s;
	rule.overkillFactor = config.overkill_inflight_factor;
	rule.scanExtraTicks = config.scan_extra_ticks;
	rule.lineFriends = config.line_friends;
	TG::SaveTargeting(state, rule, out);
}

// after Start: the state is the fresh one LoadConfig made. Refused in check mode (the gadgets' compare state is not saved)
bool TargetingRule::Load(Core::Registry::Reader& in, uint32_t version) {
	if (version != TG::SAVE_VERSION || SwitchMode() == Mode::Check) return false;
	TG::RuleSave rule;
	if (!TG::LoadTargeting(state, rule, in)) return false;
	for (const int32_t id : state.gunners.Ids())   // a command gunner the save names is a loaded unit
		if (unitHandler.GetUnit(id) == nullptr) return false;
	atPlace = rule.atPlace;
	luaStepsGuns = rule.luaStepsGuns;
	SetRules(rule.engageInsetMu, rule.retargetSkipS, rule.overkillFactor, rule.scanExtraTicks, rule.lineFriends);
	return true;
}

TargetingRule* TargetingRule::Live() { return live; }

void TargetingRule::LoadConfig(const LuaTable& t) {
	TG::TargetingConfig& c = config;
	c.elmos_per_mu = t.GetFloat("elmos_per_mu", c.elmos_per_mu);
	c.ref_tick_s = t.GetFloat("ref_tick_s", c.ref_tick_s);
	c.engage_inset_mu = t.GetFloat("engage_inset_mu", c.engage_inset_mu);
	c.tracking_factor_default = t.GetFloat("tracking_factor_default", c.tracking_factor_default);
	c.scan_interval_default_s = t.GetFloat("scan_interval_default_s", c.scan_interval_default_s);
	c.scan_extra_ticks = t.GetInt("scan_extra_ticks", c.scan_extra_ticks);
	c.notice_delay_ticks = t.GetInt("notice_delay_ticks", c.notice_delay_ticks);
	c.retarget_skip_s = t.GetFloat("retarget_skip_s", c.retarget_skip_s);
	c.overkill_inflight_factor = t.GetFloat("overkill_inflight_factor", c.overkill_inflight_factor);
	c.line_sample_step = t.GetFloat("line_sample_step", c.line_sample_step);
	c.line_clearance = t.GetFloat("line_clearance", c.line_clearance);
	c.line_friends = t.GetBool("line_friends", c.line_friends);
	c.line_friend_pad = t.GetFloat("line_friend_pad", c.line_friend_pad);
	c.inflight_epsilon = t.GetFloat("inflight_epsilon", c.inflight_epsilon);
	c.scan_phase_factor = t.GetInt("scan_phase_factor", c.scan_phase_factor);
	c.fire_state_cmd = t.GetInt("fire_state_cmd", c.fire_state_cmd);
	c.barrier_code_part = t.GetString("barrier_code_part", c.barrier_code_part);
	ReadGunConfig(t.SubTable("command_gun"), c.command_gun);
	SetUp();
}

void TargetingRule::SetRules(float insetMu, float skipS, float overkill, int32_t extraTicks, bool lineFriends) {
	if (SwitchMode() != Mode::On) return;
	config.engage_inset_mu = insetMu;
	config.retarget_skip_s = skipS;
	config.overkill_inflight_factor = overkill;
	config.scan_extra_ticks = extraTicks;
	config.line_friends = lineFriends;
	SetUp();   // the params again; the registrations are made once
	SupComTargeting::SetRules(params.engageInset, params.skipSteps, params.overkillFactor > 0);
}

Data::Report TargetingRule::ReadConfig(std::string_view text, Data::Strictness strictness) {
	const Data::Report report = Data::ParseInto(text, strictness, config);
	SetUp();
	return report;
}

void TargetingRule::SetUp() {
	const TG::TargetingConfig& c = config;
	TG::CommandIds ids;
	ids.attack = CMD_ATTACK;
	ids.manualFire = CMD_MANUALFIRE;
	ids.insert = CMD_INSERT;
	ids.internalOption = INTERNAL_ORDER;
	params = TG::MakeTargetingParams(c, ids, Core::Rate::StepsPerSecond());
	if (setUp) return;   // check mode reads both files: one state, one set of registrations
	setUp = true;
	state.Init(MAX_UNITS);
	RegisterPhases();
	RegisterAllow();
	AddFireStateClient();   // at setup, as Orders' UnitCmdDone client (in Start it got no call-in); acts only while enabled
	if (SwitchMode() != Mode::Check) RegisterSync();
	live = this;
}

void TargetingRule::ConfigValues(Data::Values& v) const {
	v.Add("engage_inset_mu", config.engage_inset_mu);
	v.Add("scan_extra_ticks", config.scan_extra_ticks);
	v.Add("notice_delay_ticks", config.notice_delay_ticks);
	v.Add("retarget_skip_s", config.retarget_skip_s);
	v.Add("overkill_inflight_factor", config.overkill_inflight_factor);
}

void TargetingRule::Start() {
	ReadDefs(defs, config);
	if (SwitchMode() != Mode::On) return;
	FeedEngineStep(defs, params, config);
	atPlace = true;   // the pass
}

namespace {
TargetingRule* Stepping(lua_State* L) {
	TargetingRule* r = TargetingRule::Live();
	return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
}
// unit_cmd_gun's Initialize: it calls StepGuns from its GameFrame from now on
int LCallsStepGuns(lua_State* L) {
	TargetingRule* r = Stepping(L);
	if (r != nullptr) r->SetLuaStepsGuns(luaL_optboolean(L, 1, true));   // false: the gadget's Shutdown
	lua_pushboolean(L, r != nullptr);
	return 1;
}
// unit_cmd_gun's GameFrame: this step's command guns, at the Lua's layer
int LStepGuns(lua_State* L) {
	TargetingRule* r = Stepping(L);
	if (r != nullptr) r->StepGuns();
	return 0;
}
// GG.Cmb.UseFixture (dev cases): the values a fixture overlay changes, as PushRules sent them to the engine step
// (engageInsetMu, retargetSkipS, overkillFactor, scanExtraTicks, lineFriends)
int LSetRules(lua_State* L) {
	TargetingRule* r = Stepping(L);
	if (r != nullptr) r->SetRules(luaL_checkfloat(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkint(L, 4),
		luaL_optboolean(L, 5, false));
	return 0;
}
// cmb_targeting's Initialize: the order check is asked from its AllowCommand from now on (Ask), at layer 0 behind the
// gadgets that ran first in Lua (int_coverage refuses an unseen target before any refusal reason is written)
int LAtPlace(lua_State* L) {
	TargetingRule* r = Stepping(L);
	if (r != nullptr) r->SetAtPlace(luaL_optboolean(L, 1, true));   // false: the gadget's Shutdown
	lua_pushboolean(L, r != nullptr);
	return 1;
}
} // namespace
// cmb_targeting's order check, at layer 0 behind the gadgets that answer an order first
void TargetingRule::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Command unit gun targeting", 0, {}, {}, {}});
	if (SwitchMode() == Mode::On) out.push_back({"Combat targeting (order check)", 0, {"AllowCommand"}, {}, {}});
}
OrderAnswer TargetingRule::PassAllow(const std::string&, const OrderAsk& ask) {
	if (Check::InCheck(NAME)) return OrderAnswer::Ask;
	const CUnit* u = atPlace ? unitHandler.GetUnit(ask.unit) : nullptr;
	if (u == nullptr) return OrderAnswer::Nothing;
	const Check::Running running(NAME, false);   // as the chain runs a validator
	return OrderSays(AllowCommand(u, ask.order));
}
int TargetingRule::PassCallIn(const std::string&, const std::string&, lua_State* L, int first) {
	const int top = lua_gettop(L);
	lua_pushcfunction(L, [](lua_State* l) {
		TargetingRule* r = Stepping(l);
		lua_pushboolean(l, r == nullptr || r->AskAtPlace(l));
		return 1;
	});
	for (int i = first; i <= top; ++i) lua_pushvalue(L, i);
	lua_call(L, top - first + 1, 1);
	return 1;
}
namespace {
// cmb_targeting's AllowCommand(unitID, unitDefID, teamID, cmdID, cmdParams, cmdOptions): the rule's answer there; in check
// mode it is reported for the comparison and the gadget's own answer decides
int LAsk(lua_State* L) {
	TargetingRule* r = Stepping(L);
	lua_pushboolean(L, r == nullptr || r->AskAtPlace(L));
	return 1;
}
} // namespace

void TargetingRule::SetLuaStepsGuns(bool on) { luaStepsGuns = on; }

void TargetingRule::SetAtPlace(bool on) { atPlace = on; }

// a unit that is gone: yes (the Lua's checks need the unit)
bool TargetingRule::AskAtPlace(lua_State* L) {
	if (!atPlace) return true;
	const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
	if (u == nullptr) return true;
	const ::Command cmd = PlacedAsk::ReadCommand(L, 1);
	const Check::Running running(NAME, Check::InCheck(NAME));   // as the chain runs a validator
	return AllowCommand(u, cmd);
}

void TargetingRule::StepGuns() {
	if (!luaStepsGuns) return;
	const Core::SimHost::EventBatch none;
	const bool check = SwitchMode() == Mode::Check;
	const SimContext c{gs->frameNum, Phase::FrameStart, Core::SimHost::IdRange::All(), none, check};
	const Check::Running running(NAME, check);
	const ScopedTimer timer(hashString(TimerName().c_str()));   // the guns' cost stays under KT1::Targeting
	CommandGuns(c);
}

void TargetingRule::PushLua(lua_State* L) {
	PushTargetingBridge(L);
	LuaPushRawNamedCFunc(L, "CallsStepGuns", LCallsStepGuns);
	LuaPushRawNamedCFunc(L, "StepGuns", LStepGuns);
	LuaPushRawNamedCFunc(L, "AtPlace", LAtPlace);
	LuaPushRawNamedCFunc(L, "SetRules", LSetRules);
	LuaPushRawNamedCFunc(L, "Ask", LAsk);
}

void TargetingRule::RegisterPhases() {
	// Units are taken at their call-ins by the event client (UnitCreatedNow, UnitDestroyedNow), as the gadget did: the engine
	// step gets AddGun, Wake, UnitGone and FireStateChanged in the engine's event order, and sees them from the next step on
	// (SupComTargeting::Update, ahead of FrameStart). Shots likewise (ShotCreatedNow, ShotGoneNow): the gadget counted a
	// shot's damage in flight at its ProjectileCreated, so the overkill test later in that step saw it (L12674: a frigate kept
	// its target when the count came at FrameEnd)
	// the command guns read cmd_arriving, the front order and the fire state that gadgets set in their GameFrame: they run
	// from unit_cmd_gun's GameFrame (layer 0, after ord_orders: Spring.KT1.Targeting.StepGuns) once it says it calls it
	Phases::Add(NAME, Phase::FrameStart, PREGAME_ORDER, 0, [this](const SimContext&) { ReplayPreGame(); });
	Phases::Add(NAME, Phase::FrameStart, 0, 0, [this](const SimContext& c) { if (!luaStepsGuns) CommandGuns(c); });
}

void TargetingRule::RegisterSync() {
	SyncState::Add(NAME, "focus", state.units.index, state.focus);
	SyncState::Add(NAME, "in_flight", state.units.index, state.inFlight);
	SyncState::Add(NAME, "gun", [this](Core::SimHost::StateHash& h) {
		for (const int32_t id : state.gunners.Ids()) {
			const auto slot = state.units.index.SlotOf(id);
			if (slot == Core::DenseIndex::NONE) continue;
			h.Add(id);
			h.Add(state.gunner[slot].target);
			h.Add(state.gunner[slot].nextScan);
			h.Add(static_cast<int32_t>(state.gunner[slot].noticing));
		}
	});
}

// KT1 hot
void TargetingRule::CommandGuns(const SimContext& c) {
	const TG::TargetingContext ctx{defs, params};
	TG::RunCommandGuns(state, ctx, c.frame, world);
	if (!c.check) return;
	for (const int32_t id : state.gunners.Ids()) {
		const auto slot = state.units.index.SlotOf(id);
		if (slot != Core::DenseIndex::NONE) Check::Native(NAME, "gun", id, 0, 0, static_cast<float>(state.gunner[slot].target));
	}
}

// cmb_targeting.lua and unit_cmd_gun.lua UnitCreated
void TargetingRule::Created(const SimContext& c, int32_t id, int32_t def) {
	const TG::TargetingContext ctx{defs, params};
	TG::TargetUnitCreated(state, ctx, id, def, c.frame);
	if (def < 0 || static_cast<size_t>(def) >= defs.units.size()) return;
	const auto slot = state.units.index.SlotOf(id);
	if (slot == Core::DenseIndex::NONE) return;
	// the engine step's feed (Lua: SupComTgtAdd per gun, then SupComTgtWake at the first due); in check it is compared
	// with the gadget's own calls instead of made: "scan_due" per gun and "wake"
	int32_t first = TG::NONE;
	for (int32_t n = 0; n < TG::MAX_UNIT_WEAPONS; ++n) {
		const int32_t due = state.guns[slot].scanDue[n];
		if (due == TG::NONE) continue;
		if (c.check) Check::Native(NAME, "scan_due", id, n + 1, 0, static_cast<float>(due));
		else SupComTargeting::AddGun(id, n, defs.units[def].weapons[n], due);
		if (first == TG::NONE || due < first) first = due;
	}
	if (first == TG::NONE) return;
	if (c.check) Check::Native(NAME, "wake", id, 0, 0, static_cast<float>(first));
	else SupComTargeting::WakeUnit(id, first);
}

// the event client's UnitCreated: cmb_targeting's UnitCreated at its call-in (Lua: nextScan from GetGameFrame(), which is
// 0 before the game). Real units only, as the gadget saw them
void TargetingRule::UnitCreatedNow(const CUnit* u) {
	// a unit killed inside an earlier UnitCreated (its Destroyed came first), or one already taken at its first order
	if (!Enabled() || u == nullptr || u->unitDef == nullptr || u->isDead || Fakes::Is(u)) return;
	if (state.units.index.SlotOf(u->id) != Core::DenseIndex::NONE || Deferred(u, u->unitDef->id, PreCall::Created)) return;
	const bool check = SwitchMode() == Mode::Check;
	const Core::SimHost::EventBatch none;
	const SimContext c{CurrentFrame(), Phase::FrameEnd, Core::SimHost::IdRange::All(), none, check};
	const Check::Running running(NAME, check);
	Created(c, u->id, u->unitDef->id);
}

// check mode before the game: keep the call-in for step 0 (see the header)
bool TargetingRule::Deferred(const CUnit* u, int32_t command, PreCall call) {
	if (gs->frameNum >= 0 || SwitchMode() != Mode::Check) return false;
	preGame.push_back({u->id, command, call});
	return true;
}

// step 0's FrameStart, before the command guns: the pre-game call-ins in their order (a unit gone since: skipped)
void TargetingRule::ReplayPreGame() {
	if (preGame.empty()) return;
	const std::vector<PreGame> calls = std::move(preGame);
	preGame.clear();
	for (const PreGame& p : calls) {
		if (p.call == PreCall::Destroyed) {   // by id: the unit is gone
			const Core::SimHost::EventBatch none;
			const SimContext c{CurrentFrame(), Phase::FrameStart, Core::SimHost::IdRange::All(), none, true};
			const Check::Running running(NAME, true);
			Destroyed(c, p.unit);
			continue;
		}
		const CUnit* u = unitHandler.GetUnit(p.unit);
		if (p.call == PreCall::Created) {
			if (u != nullptr && !u->isDead) { UnitCreatedNow(u); continue; }
			// made and gone before the game: as the gadget saw it, by id and def (command holds the def)
			if (state.units.index.SlotOf(p.unit) != Core::DenseIndex::NONE) continue;
			const Core::SimHost::EventBatch none;
			const SimContext c{CurrentFrame(), Phase::FrameStart, Core::SimHost::IdRange::All(), none, true};
			const Check::Running running(NAME, true);
			Created(c, p.unit, p.command);
			continue;
		}
		if (u == nullptr) continue;
		Command cmd(p.command);
		UnitCommand(u, cmd);
	}
}

// the event client's ProjectileCreated and ProjectileDestroyed: cmb_targeting's, at the call-in (synced projectiles of a
// weapon; the gadget watched its scanned weapons, ShotCreated and ShotGone test the rest)
void TargetingRule::ShotCreatedNow(const CProjectile* p) {
	if (!Enabled() || p == nullptr || !p->synced || !p->weapon) return;
	const WeaponDef* wd = static_cast<const CWeaponProjectile*>(p)->GetWeaponDef();
	if (wd == nullptr || wd->id < 0 || static_cast<size_t>(wd->id) >= defs.weapons.size() || !defs.weapons[wd->id].scanned) return;
	const bool check = SwitchMode() == Mode::Check;
	const Core::SimHost::EventBatch none;
	const SimContext c{CurrentFrame(), Phase::FrameEnd, Core::SimHost::IdRange::All(), none, check};
	const Check::Running running(NAME, check);
	ShotCreated(c, p->id, wd->id);
}

void TargetingRule::ShotGoneNow(const CProjectile* p) {
	if (!Enabled() || p == nullptr || !p->synced || !p->weapon) return;
	const bool check = SwitchMode() == Mode::Check;
	const Core::SimHost::EventBatch none;
	const SimContext c{CurrentFrame(), Phase::FrameEnd, Core::SimHost::IdRange::All(), none, check};
	const Check::Running running(NAME, check);
	ShotGone(c, p->id);
}

// the event client's UnitDestroyed: cmb_targeting's UnitDestroyed at its call-in
void TargetingRule::UnitDestroyedNow(const CUnit* u) {
	if (!Enabled() || u == nullptr || u->unitDef == nullptr || Fakes::Is(u)) return;
	if (Deferred(u, 0, PreCall::Destroyed)) return;
	const bool check = SwitchMode() == Mode::Check;
	const Core::SimHost::EventBatch none;
	const SimContext c{CurrentFrame(), Phase::FrameEnd, Core::SimHost::IdRange::All(), none, check};
	const Check::Running running(NAME, check);
	Destroyed(c, u->id);
}

// cmb_targeting.lua and unit_cmd_gun.lua UnitDestroyed
void TargetingRule::Destroyed(const SimContext& c, int32_t id) {
	TG::TargetUnitDestroyed(state, id);
	if (c.check) {   // Lua: SupComTgtDestroyed(u, Spring.GetGameFrame() + 1)
		Check::Native(NAME, "gone", id, 0, 0, static_cast<float>(c.frame + 1));
		return;
	}
	SupComTargeting::UnitGone(id, c.frame + 1);
	SupComTargeting::SetInflight(id, 0);
	SupComTargeting::SetFocus(id, TG::NONE);   // Lua UnitDestroyed: GG.Cmb.focus[u] = nil (the step forgets the unit's focus)
}

// cmb_targeting.lua ProjectileCreated: a scanned weapon's shot at a unit counts toward its kill
void TargetingRule::ShotCreated(const SimContext& c, int32_t projectile, int32_t weaponDef) {
	const CProjectile* p = projectileHandler.GetProjectileBySyncedID(projectile);
	if (p == nullptr || !p->weapon) return;
	const CWorldObject* to = static_cast<const CWeaponProjectile*>(p)->GetTargetObject();
	const CUnit* t = dynamic_cast<const CUnit*>(to);
	const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(weaponDef);
	if (t == nullptr || wd == nullptr) return;
	// Lua ShotDamage: dm[armour] or dm[0] or 0
	const int types = wd->damages.GetNumTypes();
	const int armour = t->unitDef->armorType;
	const float raw = (armour >= 0 && armour < types) ? wd->damages.Get(armour) : (types > 0 ? wd->damages.Get(0) : 0.0f);
	float total = 0;
	const TG::TargetingContext ctx{defs, params};
	if (!TG::AddShot(state, ctx, projectile, weaponDef, t->id, raw, total)) return;
	if (c.check) Check::Native(NAME, "inflight", t->id, 0, 0, total);
	else SupComTargeting::SetInflight(t->id, total);
}

// cmb_targeting.lua ProjectileDestroyed
void TargetingRule::ShotGone(const SimContext& c, int32_t projectile) {
	int32_t target = TG::NONE;
	float total = 0;
	const TG::TargetingContext ctx{defs, params};
	if (!TG::RemoveShot(state, ctx, projectile, target, total)) return;
	if (c.check) Check::Native(NAME, "inflight", target, 0, 0, total);
	else SupComTargeting::SetInflight(target, total);
}

void TargetingRule::RegisterAllow() {
	// the order answer is reported by AllowCommand itself ("AllowCommand", the gadget's key), from the chain or from Ask at
	// cmb_targeting's place: the chain reports none of its own, so a placed check is not also counted as a chain yes
	AllowChain::ComparedByOwnKeys(NAME);
	AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const Command& cmd, int, bool, bool, Faked) {
		return atPlace || AllowCommand(u, cmd);   // after AtPlace() cmb_targeting asks it from its AllowCommand (Ask)
	});
	AllowChain::AddWeaponTarget(NAME, 0, [this](unsigned a, unsigned t, unsigned n, unsigned wd, float*, Faked) {
		const int32_t target = static_cast<int32_t>(t);
		const int32_t weapon = static_cast<int32_t>(n);
		const bool watched = (wd < defs.weapons.size() && defs.weapons[wd].scanned)
			|| static_cast<int32_t>(wd) == defs.gunWeaponDef;   // Lua: WD[weaponDefID] (cmb_targeting) or GUN (unit_cmd_gun)
		if (target < 0 || weapon < 0 || !watched) {
			// the gadgets return without answering: the command AI's search question (-1, -1), a weapon they do not watch
			if (SwitchMode() == Mode::Check) AllowChain::TargetNotAsked();
			if (target < 0 || weapon < 0) return true;
		}
		const TG::TargetingContext ctx{defs, params};
		return TG::AllowTarget(state, ctx, static_cast<int32_t>(a), target, weapon + 1, static_cast<int32_t>(wd),
			CurrentFrame(), world);
	});
}

// cmb_targeting.lua AllowCommand, and its UnitCommand: a fire-state order makes the unit's guns look at once
bool TargetingRule::AllowCommand(const CUnit* u, const Command& cmd) {
	const int id = cmd.GetID();
	TG::OrderView o;
	o.unit = u->id;
	o.unitDef = u->unitDef->id;
	o.team = u->team;
	o.command = id;
	o.nparams = static_cast<int32_t>(cmd.GetNumParams());
	for (int32_t i = 0; i < std::min<int32_t>(o.nparams, static_cast<int32_t>(o.params.size())); ++i) o.params[i] = cmd.GetParam(i);
	const TG::TargetingContext ctx{defs, params};
	const bool allow = TG::AllowOrder(state, ctx, o, CurrentFrame(), world);
	if (SwitchMode() == Mode::Check) Check::Native(NAME, "AllowCommand", u->id, id, 0, allow ? 1.0f : 0.0f);   // Lua: KCHK.Answer
	if (!allow && SwitchMode() == Mode::Check) {
		// the reason the gadget leaves in cmb_refused (Refusal's order, None = 0); its frame is this step
		const auto slot = state.units.index.SlotOf(u->id);
		const TG::Refusal why = (slot != Core::DenseIndex::NONE) ? state.answer[slot].reason : TG::Refusal::None;
		Check::Native(NAME, "refusal", u->id, id, 0, static_cast<float>(why));
	}
	return allow;
}

// cmb_targeting.lua UnitCommand: an accepted fire-state order makes the unit's guns look at once (on mode; in check the
// gadget feeds the step). An event client of its own: the call-in needs the command, after every Allow* said yes.
namespace {
constexpr int CLIENT_ORDER = 19991;   // DESIGN: after the KT1 event feed, LuaRules and LuaUI (Orders' client is 19990)

class FireStateClient final : public CEventClient {
public:
	explicit FireStateClient(TargetingRule& r) : CEventClient("[KT1Targeting]", CLIENT_ORDER, true), rule(&r) {}
	void Bind(TargetingRule& r) { rule = &r; }   // a new game builds a new rule
	bool WantsEvent(const std::string& name) override {
		return name == "UnitCommand" || name == "UnitCreated" || name == "UnitDestroyed" || name == "ProjectileCreated"
			|| name == "ProjectileDestroyed";
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void UnitCommand(const CUnit* u, const Command& c, int, bool, bool) override { rule->UnitCommand(u, c); }
	void UnitCreated(const CUnit* u, const CUnit*) override { rule->UnitCreatedNow(u); }
	void UnitDestroyed(const CUnit* u, const CUnit*, int) override { rule->UnitDestroyedNow(u); }
	void ProjectileCreated(const CProjectile* p) override { rule->ShotCreatedNow(p); }
	void ProjectileDestroyed(const CProjectile* p) override { rule->ShotGoneNow(p); }
private:
	TargetingRule* rule;
};

// Not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit.
FireStateClient* fireClient = nullptr;
} // namespace

void TargetingRule::UnitCommand(const CUnit* u, const Command& cmd) {
	if (!Enabled() || u == nullptr) return;
	const int id = cmd.GetID();
	if (id != CMD_FIRE_STATE && id != config.fire_state_cmd) return;
	if (Deferred(u, id, PreCall::Command)) return;
	// an order given inside a later gadget's UnitCreated (ord_orders' fire state) reaches this client before its own
	// UnitCreated (it runs after LuaRules); cmb_targeting, earlier in that dispatch, already had the guns: take the unit now
	if (state.units.index.SlotOf(u->id) == Core::DenseIndex::NONE) UnitCreatedNow(u);
	const auto slot = state.units.index.SlotOf(u->id);   // Lua: local list = guns[u]; if not list then return end
	if (slot == Core::DenseIndex::NONE) return;   // the gadget: guns[u] nil (no guns, or not a unit it saw)
	bool guns = false;
	for (const int32_t due : state.guns[slot].scanDue) guns = guns || due != TG::NONE;
	if (!guns) return;
	if (SwitchMode() == Mode::Check) {   // Lua: SupComTgtFireState(u, f) in UnitCommand
		const Check::Running running(NAME, true);
		Check::Native(NAME, "fire_state", u->id, id, 0, static_cast<float>(CurrentFrame()));
		return;
	}
	SupComTargeting::FireStateChanged(u->id, CurrentFrame());
}

void TargetingRule::AddFireStateClient() {
	if (fireClient == nullptr) fireClient = new FireStateClient(*this);
	else { eventHandler.RemoveClient(fireClient); fireClient->Bind(*this); }
	eventHandler.AddClient(fireClient);
}

// the Lua's Spring.GetGameFrame() inside a call-in
// Lua's Spring.GetGameFrame(): 0 before the game (gs->frameNum is -1 there)
int32_t TargetingRule::CurrentFrame() const { return std::max(0, gs->frameNum); }

} // namespace KT1::Targeting

namespace KT1 {
// ORDER: 2000, the first of phase "before move"
KT1_REGISTER_SYSTEM(Targeting, 2000, Targeting::TargetingRule)
} // namespace KT1
