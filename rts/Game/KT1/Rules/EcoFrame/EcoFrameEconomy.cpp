/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule EcoFrame: the construction economy's step (game_eco.lua) at its place, and the economy's answers to the rule's requests.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Core/Builders/AssistFocus.h"
#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameRule.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/EconomyRules/EconomyRulesSystem.h"
#include "Game/KT1/Rules/Exp/ExpApi.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Relations/RelationsRule.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/TimedRules/TimedRulesApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/Veterancy/VetApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"

namespace KT1 {

namespace CB = Core::BuildSteps;
namespace EF = Core::EcoFrame;

namespace {

constexpr int TEAM = 2, ATTACKER = 3, PART = 4, FROM_X = 3, FROM_Z = 5, FACING = 6;   // DESIGN: the call-ins' arguments from the first
constexpr int GUARD_LOOK = 3;   // DESIGN (game_eco.lua): the orders a top-up's guard is looked for in

int Yes(lua_State* L, bool v) {
	lua_pushboolean(L, v);
	return 1;
}

bool Guarding(const CUnit& b, int unit) {
	if (b.beingBuilt || b.GetTransporter() != nullptr) return false;
	return Core::Builders::ActiveGuard(Doors::Queue(b), GUARD_LOOK, CMD_GUARD, CMD_MOVE) == unit;
}

} // namespace

// ---- requests

void EcoFrame::Ask(int32_t team, Core::Economy::Amounts amount, const EF::Ask& ask) {
	if (state.Free(team)) amount = {};
	// The HUD shows the consumer's actual spending. A shield top-up is
	// paid by the assisting builder, not necessarily the recipient's army.
	const int unit = ask.kind == EF::SHIELD ? Core::Economy::NO_UNIT : ask.unit;
	Economy::Request(Doors::Now(), team, amount, consumer, unit, static_cast<uint32_t>(state.Keep(ask)));
}

void EcoFrame::Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
	EcoFrame* r = static_cast<EcoFrame*>(self);
	EF::Ask ask;
	if (!r->state.Take(static_cast<int32_t>(tag), ask)) {
		Economy::Running()->Done(false);
		return;
	}
	if (ask.kind == EF::UPGRADE) {
		if (!r->UpgradeGranted(ask.unit, static_cast<uint32_t>(ask.other), ask.amount, share))
			Economy::Running()->Done(false);   // cancelled or replaced since the request
	} else if (ask.kind == EF::SHIELD) {
		if (share > 0 && !(ShieldsApi::TopUp(ask.unit, ask.amount * share) > 0)) Economy::Running()->Done(false);
	} else if (ask.kind == EF::CHARGE) TimedRules::ChargeGranted(ask.unit, ask.other, ask.amount, share);
}

void EcoFrame::NoRemains(int32_t unit, bool noWreck) {
	if (noWreck) Wrecks::NoWreck(Doors::Now(), unit);
	state.noBlast.insert(unit);
}

// ---- the step

void EcoFrame::Construction(int frame) {
	if (MatchFreezeApi::Frozen()) return;   // mch_freeze.lua F4: no economy after the game is over
	BuildSteps::System* build = BuildSteps::Live();
	const bool settles = frame % settle == 0;
	if (settles) Facts(frame);
	CB::Pending pending;
	while (build->Step(pending)) Pause(pending);
	if (!settles) return;
	EconomyRules::Running()->RefreshGiving(config.adjGap);   // PARITY: a giver that is off gives nothing (ECO-014)
	Settle();
	const std::span<const CB::Event> drained = build->Core().Drain();
	if (keepLogs) events.insert(events.end(), drained.begin(), drained.end());
}

// PARITY: lua/defaultcomponents.lua:858-908: a mobile factory's own product is made inside it, on the move too, with no arm to aim
static bool MakesInside(const CUnit& u) {
	const auto* b = dynamic_cast<const CBuilder*>(&u);
	return b != nullptr && b->curBuild != nullptr && b->curBuild->beingBuilt && ExpApi::MakesInside(b->curBuild->id, u.id);
}

void EcoFrame::Facts(int) {
	const SimContext now = Doors::Now();
	const Core::Economy::Ledger& ledger = Economy::Live()->Core().Units();
	const Carry* carry = Carry::Find();
	CB::Input in = BuildSteps::System::Change(CB::Op::Facts, CB::NONE);
	for (int id = 0; ledger.Valid(id); ++id) {
		float rate = 0;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || !ledger.Rate(id, rate)) continue;
		if (Orders::Refused(now, id)) in.facts.refused.push_back(id);
		if (Orders::GuardRepairOf(now, id) >= 0) in.facts.guardRepair.push_back(id);
		if ((carry != nullptr && carry->IsCarrier(id)) || MakesInside(*u)) in.facts.carriers.push_back(id);
		// PARITY:BP2c faf-re CFactoryBuildTask.cpp:428-436: no factory is frozen; a lost primary stops no unit in progress
	}
	for (const auto& [team, seconds] : state.fixed) in.facts.fixed.emplace_back(team, seconds);
	for (int team = 0; team < teamHandler.ActiveTeams(); ++team)
		if (const float seconds = Doors::BuildSeconds(team); seconds > 0) in.facts.quick.emplace_back(team, seconds);
	BuildSteps::System* build = BuildSteps::Live();
	build->Do(in);
	for (const auto& job : AbilitiesApi::StationJobs()) {
		CB::Input work = BuildSteps::System::Change(CB::Op::StationWork, job.station);
		work.other = job.target;
		work.value = 1;   // its whole rate
		work.on = job.feature;
		build->Do(work);
	}
}

void EcoFrame::Pause(const CB::Pending& p) {
	BuildSteps::System* build = BuildSteps::Live();
	switch (p.kind) {
		case CB::Await::Shields:
			ShieldTopUp();
			break;
		case CB::Await::Capture: {
			AbilitiesApi::EndAura(p.a);   // before its maximum health is read, here and in the walk
			const CUnit* u = Doors::Unit(p.a);
			carried.level = Veterancy::Level(p.a);
			carried.hasXp = Veterancy::Xp(p.a, carried.xp);
			carried.maxHealth = u != nullptr ? u->maxHealth : 0;
			carried.base = Veterancy::CapturedBase(p.a, carried.maxHealth, carried.level);   // X1: before the old unit goes
			carried.silo = SiloApi::Store(p.a);   // port 10-038: missiles and shield charge survive capture
			carried.siloProg = SiloApi::Progress(p.a);
			carried.shield = ShieldsApi::Fraction(p.a);
			carried.shieldOn.reset();
			if (Toggles::Allowed(p.a, Core::Toggles::Cap::Shield))
				carried.shieldOn = Toggles::Working(p.a, Core::Toggles::Cap::Shield);
			carried.upgrades = AbilitiesApi::CaptureUpgrades(p.a);
			if (!FuelApi::Get(p.a, carried.fuel)) carried.fuel = -1;   // PARITY:10-038: fuel survives capture too
			// ORD-012 R6: a factory keeps the unit it was building; the capture makes a new factory, which starts it again
			const auto* factory = dynamic_cast<const CFactory*>(u);
			carried.product = factory != nullptr ? factory->KT1CarryOf(true) : CFactory::KT1Carry{};
			carrying = true;
			NoRemains(p.a, true);
			break;
		}
		case CB::Await::Captured:
			if (carrying && carried.upgrades && Doors::Unit(p.b) != nullptr)
				AbilitiesApi::RestoreUpgrades(p.b, *carried.upgrades);
			carried.upgrades.reset();
			if (CUnit* u = carrying ? Doors::Unit(p.b) : nullptr; u != nullptr && Veterancy::Active() && (carried.level > 0 || carried.hasXp)) {
				Veterancy::Carry(p.b, carried.hasXp, carried.xp, carried.level);   // VET-001/002: level and experience carry over
				Veterancy::SetBase(p.b, carried.base);   // X1: the old unit's own base, not one with its upgrade health folded in
				Doors::Param(*u, "vet_level", static_cast<float>(carried.level), Doors::INLOS);
				if (carried.hasXp) Doors::Param(*u, "vet_xp", carried.xp, Doors::INLOS);
			}
			if (carrying && Doors::Unit(p.b) != nullptr) {
				if (carried.silo >= 0) SiloApi::Carry(p.b, carried.silo, carried.siloProg);
				// ORD-012 R2: an enhancement may supply the toggle, so restore its state after the upgrades.
				if (carried.shieldOn.has_value()) Toggles::Set(p.b, Core::Toggles::Cap::Shield, *carried.shieldOn);
				if (carried.shield < 1) ShieldsApi::SetFraction(p.b, carried.shield);
				if (carried.fuel >= 0) FuelApi::Set(p.b, carried.fuel);
				if (auto* factory = dynamic_cast<CFactory*>(Doors::Unit(p.b))) factory->KT1TakeCarry(carried.product);
			}
			if (Doors::Unit(p.b) != nullptr) Cues::CaptureDone(p.a, p.b);
			carried.product = {};
			carrying = false;
			break;
		case CB::Await::Remove:
			NoRemains(p.a, true);
			break;
		case CB::Await::Reclaimed:
			Wrecks::NoOverkill(Doors::Now(), p.a);   // a death without overkill
			NoRemains(p.a, false);
			break;
		case CB::Await::Wrecks: {
			std::vector<CB::UnitId> ids;
			build->Core().PendingWrecks(ids);
			for (const CB::UnitId unit : ids) {
				int feature = CB::NONE;
				const Wrecks::Made made = Wrecks::MadeOf(Doors::Now(), unit, feature);
				if (made != Wrecks::Made::Placed && made != Wrecks::Made::None) continue;
				CB::Input in = BuildSteps::System::Change(CB::Op::WreckMade, unit);
				in.on = made == Wrecks::Made::Placed;   // none: nothing more
				if (in.on) in.other = feature;
				build->Do(in);
			}
			break;
		}
	}
}

// ORD: a builder that guards a unit whose shield is damaged pays for it as for a repair
void EcoFrame::ShieldTopUp() {
	std::vector<std::pair<int, int>> list;
	Orders::GuardShields(Doors::Now(), list);
	for (const auto& [builder, unit] : list) {
		const size_t before = state.asked.size();
		TopUp(builder, unit);
		if (state.asked.size() == before && (Doors::Unit(builder) == nullptr || Doors::Unit(unit) == nullptr)) Orders::ClearGuardShield(Doors::Now(), builder);
	}
}

void EcoFrame::TopUp(int builder, int unit) {
	const CUnit* b = Doors::Unit(builder);
	const CUnit* g = Doors::Unit(unit);
	float room = 0, max = 0, rate = 0, perWork = -1;
	if (b == nullptr || g == nullptr || !ShieldsApi::Room(unit, room, max, &perWork)) return;
	if (!Economy::Live()->Core().Units().Rate(builder, rate) || !(rate > 0) || !(g->unitDef->buildTime > 0)) return;
	if (!Core::Builders::TopsUpShield({Guarding(*b, unit), Doors::Building(*b) != Doors::NO_UNIT, Doors::Paused(*b), Upgrading(unit),
		AbilitiesApi::HelpsInstall(builder, unit)})) return;
	if (!teamHandler.AlliedTeams(b->team, g->team) || !(max > 0)) return;
	// PARITY:faf-re CUnitRepairTask: the gap between the bodies against the build distance (Core/Common/Reach.h)
	const float gap = KT1::Core::Reach::Gap(b->pos.x - g->pos.x, b->pos.z - g->pos.z,
		b->unitDef->kt1ReachSide, g->unitDef->kt1ReachSide);
	if (!KT1::Core::Reach::Starts(gap, b->unitDef->buildDistance)) return;
	const UnitDef& def = *g->unitDef;
	// All helpers read the same missing health until the grants arrive.
	const float left = room - state.Pending(EF::SHIELD, unit) - BuildSteps::Live()->Core().PendingShield(unit);
	const float health = perWork < 0 ? std::min(left, config.shieldTopUp * rate * max / def.buildTime / settlesPerSecond)
		: std::min(left, rate * perWork / settlesPerSecond);
	if (!(health > 0)) return;
	const float factor = BuildSteps::Live()->Core().ActiveValues().repairFactor;
	const float k = perWork < 0 ? factor * health / max : factor * health / perWork / def.buildTime;   // ECO-007 R2
	Ask(b->team, {def.cost.metal * k, def.cost.energy * k}, {EF::SHIELD, unit, 0, health});
}

void EcoFrame::Settle() {
	Economy::System* economy = Economy::Live();
	Economy::LuaFacts& facts = economy->Facts();
	const Relations* relations = Relations::Find();
	for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
		facts.free[team] = state.Free(team);
		facts.overflow[team] = -1;   // DESIGN: no switch
		if (relations == nullptr) continue;
		const auto on = relations->state.overflow.find(team);
		if (on != relations->state.overflow.end()) facts.overflow[team] = on->second;
	}
	Core::Economy::Grant grant;
	while (economy->Step(grant)) {           // only a development gadget's own requests come here
		luaGrants.push_back({grant.tag, grant.share});
		economy->Done(true);
	}
}

// ---- the call-ins

// REQ ECO-016 v2 (PARITY:10-089, owner 2026-12-13; faf-re CFactoryBuildTask, CUnitMobileBuildTask): what was paid into an
// unfinished unit stays spent, however it goes. It came back when no attacker was known: also for a shell whose gun was gone.
void EcoFrame::Destroyed(int unit) {
	state.Forget(unit);   // Granted declines these tags and refunds the settlement.
	Economy::Live()->Destroyed(unit);
	EconomyRules::Running()->cancels.Forget(unit);
	BuildSteps::Live()->Do(BuildSteps::System::Change(CB::Op::Destroyed, unit));
}

bool EcoFrame::EconomyOrder(int unit, const ::Command& c) {
	CB::CommandAsk ask;
	ask.unit = unit;
	ask.command = c.GetID();
	ask.queued = (c.GetOpts() & (SHIFT_KEY | INTERNAL_ORDER)) != 0;
	ask.params = static_cast<int32_t>(c.GetNumParams());
	for (int i = 0; i < std::min<int>(ask.params, static_cast<int>(ask.p.size())); ++i) ask.p[i] = c.GetParam(i);
	if (ask.command == CMD_RECLAIM && ask.params == 1) {
		const CUnit* target = Doors::Unit(static_cast<int>(ask.p[0]));
		if (target && Doors::ParamOf(*target, "eco_reclaimable", 1) == 0) return false;
	}
	return BuildSteps::Live()->AllowCommand(ask);
}

int EcoFrame::EconomyAllow(const std::string& callin, lua_State* L, int first) {
	BuildSteps::System* build = BuildSteps::Live();
	if (callin == "AllowCommand") {
		const ::Command c = PlacedAsk::ReadCommand(L, first);
		return Yes(L, EconomyOrder(luaL_checkint(L, first), c));
	}
	if (callin == "AllowUnitCreation") {
		CB::CreationAsk ask;
		ask.def = luaL_checkint(L, first);
		ask.placed = lua_isnumber(L, first + FROM_X);
		if (ask.placed) {
			ask.x = lua_tofloat(L, first + FROM_X);
			ask.z = luaL_checkfloat(L, first + FROM_Z);
			ask.facing = luaL_optint(L, first + FACING, 0);
		}
		return Yes(L, build->AllowCreation(ask));
	}
	CB::Op op = CB::Op::CaptureStep;
	if (callin == "AllowUnitBuildStep") op = CB::Op::ReclaimStep;
	else if (callin == "AllowFeatureBuildStep") op = CB::Op::FeatureStep;
	if (op == CB::Op::CaptureStep || luaL_checkfloat(L, first + PART) < 0) {
		CB::Input in = BuildSteps::System::Change(op, luaL_checkint(L, first));
		in.other = luaL_checkint(L, first + TEAM);
		build->Do(in);
	}
	return Yes(L, false);   // the rule does the work itself
}

int EcoFrame::EconomyCallIn(const std::string& callin, lua_State* L, int first) {
	if (callin.compare(0, 5, "Allow") == 0) return EconomyAllow(callin, L, first);   // DESIGN: the word's length
	BuildSteps::System* build = BuildSteps::Live();
	const int id = luaL_checkint(L, first);
	if (callin == "UnitDestroyed") {
		Destroyed(id);
		return 0;
	}
	const CUnit* u = unitHandler.GetUnit(id);
	if (u == nullptr) return 0;
	if (callin == "UnitCreated") {
		Economy::Live()->Created(*u);
		CB::Input in = BuildSteps::System::Change(CB::Op::Created, id);
		in.def = u->unitDef->id;
		in.now = gs->GetLuaSimFrame();
		if (lua_isnumber(L, first + ATTACKER)) {
			in.other = lua_toint(L, first + ATTACKER);   // DESIGN: UnitCreated's fourth argument is the builder
			const CUnit* maker = unitHandler.GetUnit(in.other);
			in.otherDef = maker != nullptr ? maker->unitDef->id : CB::NONE;
			in.on = Doors::ParamOf(*u, Wrecks::REBUILT, 0) > 0;   // PARITY:09-013 retain the HP assigned before UnitCreated
		}
		build->Do(in);
	} else if (callin == "UnitFinished") {
		Economy::Live()->Finished(*u);
		build->Do(BuildSteps::System::Change(CB::Op::Finished, id));
	} else if (callin == "UnitGiven") {
		build->Do(BuildSteps::System::Change(CB::Op::Given, id));
	}
	return 0;
}

} // namespace KT1
