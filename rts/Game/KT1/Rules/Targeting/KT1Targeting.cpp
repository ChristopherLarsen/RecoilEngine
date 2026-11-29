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
//             FrameEnd    unit and projectile events of the step. The engine step ran before this step's FrameStart, so
//                         it sees them at its next run, as it saw the Lua's immediate calls.
// Allow:      AllowCommand (CMB-018 R4 refusals; a fire-state order wakes the unit's guns), AllowWeaponTarget
// State:      Core TargetState: command guns, focus, in-flight damage, answers; synced columns when on
// Writes:     the engine step (SupComTargeting::*), weapon targets, rules params cmb_refused and cmb_refused_frame; none
//             in check
// Check:      native "gun" (the command gun's target per unit per step), "inflight" (target, on each change), "scan_due"
//             (each gun's first scan at creation), "refusal" (an attack order's reason); the Allow answers through
//             AllowChain. The gadgets answer the same keys.
// Doc:        game-build docs/engine/rules/targeting.md

#include <algorithm>
#include <cstdint>

#include "KT1TargetingDefs.h"
#include "KT1TargetingRule.h"
#include "KT1TargetingWorld.h"

#include "Game/KT1/Core/Common/Rate.h"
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

namespace TG = Core::Targeting;
using Core::SimHost::Event;
using Core::SimHost::EventType;
using Core::SimHost::MaskOf;
using Core::SimHost::Phase;

namespace {

TargetingRule* live = nullptr;
constexpr int UNIT_EVENTS_ORDER = -1;   // DESIGN: the FrameStart unit-event reader runs before CommandGuns (order 0)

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

TargetingRule::TargetingRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_targeting.lua", false, true}) {}

TargetingRule* TargetingRule::Live() { return live; }

void TargetingRule::LoadConfig(const LuaTable& t) {
	TG::TargetingConfig& c = config;
	c.elmos_per_mu = t.GetFloat("elmos_per_mu", c.elmos_per_mu);
	c.ref_tick_s = t.GetFloat("ref_tick_s", c.ref_tick_s);
	c.engage_inset_mu = t.GetFloat("engage_inset_mu", c.engage_inset_mu);
	c.tracking_factor_default = t.GetFloat("tracking_factor_default", c.tracking_factor_default);
	c.scan_interval_default_s = t.GetFloat("scan_interval_default_s", c.scan_interval_default_s);
	c.scan_extra_ticks = t.GetInt("scan_extra_ticks", c.scan_extra_ticks);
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

	TG::CommandIds ids;
	ids.attack = CMD_ATTACK;
	ids.manualFire = CMD_MANUALFIRE;
	ids.insert = CMD_INSERT;
	ids.internalOption = INTERNAL_ORDER;
	params = TG::MakeTargetingParams(c, ids, Core::Rate::StepsPerSecond());
	state.Init(MAX_UNITS);
	pendingOrders.clear();
	RegisterPhases();
	RegisterAllow();
	AddFireStateClient();   // at setup, as Orders' UnitCmdDone client (in Start it got no call-in); acts only while enabled
	if (SwitchMode() != Mode::Check) RegisterSync();
	live = this;
}

void TargetingRule::ConfigValues(Data::Values& v) const {
	v.Add("engage_inset_mu", config.engage_inset_mu);
	v.Add("scan_extra_ticks", config.scan_extra_ticks);
	v.Add("retarget_skip_s", config.retarget_skip_s);
	v.Add("overkill_inflight_factor", config.overkill_inflight_factor);
}

void TargetingRule::Start() {
	ReadDefs(defs, config);
	if (SwitchMode() == Mode::On) FeedEngineStep(defs, params, config);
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
// cmb_targeting's Initialize: the order check is asked from its AllowCommand from now on (Ask), at layer 0 behind the
// gadgets that ran first in Lua (int_coverage refuses an unseen target before any refusal reason is written)
int LAtPlace(lua_State* L) {
	TargetingRule* r = Stepping(L);
	if (r != nullptr) r->SetAtPlace(luaL_optboolean(L, 1, true));   // false: the gadget's Shutdown
	lua_pushboolean(L, r != nullptr);
	return 1;
}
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
	LuaPushRawNamedCFunc(L, "Ask", LAsk);
}

void TargetingRule::RegisterPhases() {
	// Unit and shot events at FrameEnd of the step that raised them, in raise order: c.frame is that step, and the engine's
	// targeting step (SupComTargeting::Update, ahead of FrameStart) sees them from the next step on, as the gadgets did
	// (COMBAT A review 2026-11-28). The units made before step 0 also go to a FrameStart reader at step 0 only, ahead of
	// CommandGuns, as the gadgets know them at GameFrame(0); FrameEnd then skips the units it already has.
	const auto units = MaskOf(EventType::UnitCreated) | MaskOf(EventType::UnitDestroyed);
	Phases::Add(NAME, Phase::FrameStart, UNIT_EVENTS_ORDER, units, [this](const SimContext& c) { if (c.frame == 0) Events(c, false); });
	// the command guns read cmd_arriving, the front order and the fire state that gadgets set in their GameFrame: they run
	// from unit_cmd_gun's GameFrame (layer 0, after ord_orders: Spring.KT1.Targeting.StepGuns) once it says it calls it
	Phases::Add(NAME, Phase::FrameStart, 0, 0, [this](const SimContext& c) { if (!luaStepsGuns) CommandGuns(c); });
	const auto all = units | MaskOf(EventType::ProjectileCreated) | MaskOf(EventType::ProjectileDestroyed);
	Phases::Add(NAME, Phase::FrameEnd, 0, all, [this](const SimContext& c) { Events(c, startRead); });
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

// skipStart: skip the events the step-0 FrameStart reader already handled (FrameEnd of step 0 sees them again)
void TargetingRule::Events(const SimContext& c, bool skipStart) {
	int32_t made = 0;   // the batch's creations so far, skipped ones included (createdSeen counted them too)
	createdInBatch.clear();
	c.events.ForEachRaised([this, &c, skipStart, &made](const Event& e) {
		if (e.type == EventType::UnitCreated) ++made;
		if (skipStart && e.seq <= startSeq) { if (e.type == EventType::UnitCreated) ++diagSkipped; return; }   // DIAG 3
		if (e.type == EventType::UnitCreated) ++diagCreated;   // DIAG 3
		if (c.phase == Phase::FrameStart) { startRead = true; startSeq = std::max(startSeq, e.seq); }
		switch (e.type) {
			case EventType::UnitCreated:
				Created(c, e.id, e.def);
				createdInBatch.push_back(e.id);
				ApplyOrders(c, made);
				break;
			case EventType::UnitDestroyed: Destroyed(c, e.id); break;
			case EventType::ProjectileCreated: ShotCreated(c, e.id, e.def); break;
			case EventType::ProjectileDestroyed: ShotGone(c, e.id); break;
			default: break;
		}
	});
	ApplyOrders(c, INT32_MAX);   // the orders given after the batch's last creation
	if (c.phase == Phase::FrameEnd) createdSeen = 0;
	if (c.check && (diagCreated | diagSkipped | diagNoSlot | diagStored) != 0)   // DIAG 3: one line per step and phase
		LOG("[KT1DIAG] Targeting f=%d phase=%d created=%d skipped=%d noslot=%d stored=%d startSeq=%llu", c.frame,
			static_cast<int>(c.phase), diagCreated, diagSkipped, diagNoSlot, diagStored, static_cast<unsigned long long>(startSeq));
	diagCreated = diagSkipped = diagNoSlot = diagStored = 0;
}

// cmb_targeting.lua and unit_cmd_gun.lua UnitCreated
void TargetingRule::Created(const SimContext& c, int32_t id, int32_t def) {
	const TG::TargetingContext ctx{defs, params};
	TG::TargetUnitCreated(state, ctx, id, def, c.frame);
	if (def < 0 || static_cast<size_t>(def) >= defs.units.size()) return;
	const auto slot = state.units.index.SlotOf(id);
	if (slot == Core::DenseIndex::NONE) { ++diagNoSlot; return; }   // DIAG 3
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

// the fire-state orders given before Created reached this rule (Lua: UnitCommand after the unit's UnitCreated, or before
// the game at step -1), in the order given, each once both its unit has been through Created in this batch and the
// creations made before the order have (upTo: the batch's creations so far). Lua calls SupComTgtFireState per order only
// for a unit with guns (guns[u]); the others are dropped. An order whose unit is not in the batch waits (Destroyed drops it)
void TargetingRule::ApplyOrders(const SimContext& c, int32_t upTo) {
	size_t keep = 0;
	for (size_t i = 0; i < pendingOrders.size(); ++i) {
		const PendingOrder o = pendingOrders[i];
		const bool made = std::find(createdInBatch.begin(), createdInBatch.end(), o.unit) != createdInBatch.end();
		if (o.after > upTo || !made) { pendingOrders[keep++] = o; continue; }
		const auto slot = state.units.index.SlotOf(o.unit);
		bool guns = false;
		if (slot != Core::DenseIndex::NONE)
			for (const int32_t due : state.guns[slot].scanDue) guns = guns || due != TG::NONE;
		if (!guns) continue;
		if (c.check) Check::Native(NAME, "fire_state", o.unit, o.cmd, 0, static_cast<float>(o.step));
		else SupComTargeting::FireStateChanged(o.unit, o.step);
	}
	pendingOrders.resize(keep);
}

void TargetingRule::NoteCreated(const CUnit* u) {
	if (u != nullptr && !Fakes::Is(u)) ++createdSeen;   // the rule's event log holds real units only
}

// drops the unit's pending fire-state orders (applied by Created, or the unit is gone and its id may come back)
void TargetingRule::TakePendingOrders(int32_t id) {
	pendingOrders.erase(std::remove_if(pendingOrders.begin(), pendingOrders.end(), [id](const PendingOrder& o) { return o.unit == id; }),
		pendingOrders.end());
}

// cmb_targeting.lua and unit_cmd_gun.lua UnitDestroyed
void TargetingRule::Destroyed(const SimContext& c, int32_t id) {
	TG::TargetUnitDestroyed(state, id);
	TakePendingOrders(id);   // the id may come back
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
	explicit FireStateClient(TargetingRule& r) : CEventClient("[KT1Targeting]", CLIENT_ORDER, true), rule(r) {}
	bool WantsEvent(const std::string& name) override { return name == "UnitCommand" || name == "UnitCreated"; }
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void UnitCommand(const CUnit* u, const Command& c, int, bool, bool) override { rule.UnitCommand(u, c); }
	void UnitCreated(const CUnit* u, const CUnit*) override { rule.NoteCreated(u); }
private:
	TargetingRule& rule;
};

// Not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit.
FireStateClient* fireClient = nullptr;
} // namespace

void TargetingRule::UnitCommand(const CUnit* u, const Command& cmd) {
	if (!Enabled() || u == nullptr) return;
	const int id = cmd.GetID();
	if (id != CMD_FIRE_STATE && id != config.fire_state_cmd) return;
	const auto slot = state.units.index.SlotOf(u->id);   // Lua: local list = guns[u]; if not list then return end
	if (slot == Core::DenseIndex::NONE) {
		// made this step (its UnitCreated reaches this rule at FrameEnd): the gadget already had its guns, so the order
		// takes effect when Created adds them
		// Lua: guns[u] is nil for a dead unit, so its order is dropped (else a reused id would get it)
		if (!u->isDead) {
			pendingOrders.push_back({u->id, CurrentFrame(), id, createdSeen});
			++diagStored;   // DIAG 3
		}
		return;
	}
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
	else eventHandler.RemoveClient(fireClient);
	eventHandler.AddClient(fireClient);
}

// the Lua's Spring.GetGameFrame() inside a call-in
int32_t TargetingRule::CurrentFrame() const { return gs->frameNum; }

} // namespace KT1::Targeting

namespace KT1 {
// ORDER: 2000, the first of phase "before move"
KT1_REGISTER_SYSTEM(Targeting, 2000, Targeting::TargetingRule)
} // namespace KT1
