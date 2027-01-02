/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule EcoFrame: the economy's small rules at their gadgets' places (eco_upgrade, eco_tech, unit_t36_rules, eco_cancel,
// bld_reasons, eco_adjacency).
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Core/HudBuild/RepeatSelect.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Host/PlacedAsk.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameRule.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/EconomyRules/EconomyRulesSystem.h"
#include "Game/KT1/Rules/UnitCap/UnitCapApi.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/Pickup/PickupRule.h"
#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Lua/LuaUtils.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {

namespace CR = Core::EconomyRules;
namespace EF = Core::EcoFrame;

namespace {

constexpr int DEF = 1, TEAM = 2, OLD_TEAM = 3, FACTORY = 3, FACTORY_DEF = 4;   // DESIGN: the call-ins' arguments from the first
constexpr float DECAY_S = 0.2f;   // DESIGN (eco_cancel.lua): seconds between two looks at the abandoned sites

int Yes(lua_State* L, bool v) {
	lua_pushboolean(L, v);
	return 1;
}

// ord_refuse.lua: the order is refused and its reason left on the unit
int Refuse(lua_State* L, int unit, const char* reason) {
	if (CUnit* u = Doors::Unit(unit)) {
		Doors::Param(*u, "cmb_refused", std::string(reason));
		Doors::Param(*u, "cmb_refused_frame", static_cast<float>(gs->GetLuaSimFrame()));
	}
	return Yes(L, false);
}

// PARITY:02-101 an upgrade replaces the unit, unlike a gift. Preserve queued work and repeat.
struct UpgradeOrders {
	bool repeat;
	bool repeatGiven;      // its player has switched it on or off
	bool factory;
	std::vector<::Command> queue, rally;

	// Rally intercepts most destinations before they reach the native queue.
	std::vector<Rally::Kept> destinations;
	bool scripted = false;

	UpgradeOrders(int id, const CCommandAI& ai)
		: repeat(ai.repeatOrders), repeatGiven(ai.owner->modParams.find(Core::HudBuild::REPEAT_GIVEN) != ai.owner->modParams.end()), factory(false), queue(ai.commandQue.begin(), ai.commandQue.end()) {
		if (const auto* fac = dynamic_cast<const CFactoryCAI*>(&ai)) {
			factory = true;
			rally.assign(fac->newUnitCommands.begin(), fac->newUnitCommands.end());
			if (const auto* rule = Rally::Find()) {
				const auto& state = rule->state;
				const auto it = state.rally.find(id);
				if (it != state.rally.end()) destinations = it->second;
				const auto script = state.scriptRally.find(id);
				scripted = script != state.scriptRally.end() && script->second;
			}
		}
	}

	void Restore(CUnit& made, int upgrade) const {
		const auto append = [&](const ::Command& command, bool production) {
			if (command.GetID() == upgrade || command.GetID() == CMD_STOP) return;
			// A production queue already contains one entry per item, even for a batch order.
			const int opts = production ? command.GetOpts() & ~(SHIFT_KEY | CONTROL_KEY) : command.GetOpts();
			std::vector<float> params{-1.0f, static_cast<float>(command.GetID()), static_cast<float>(opts)};
			for (unsigned i = 0; i < command.GetNumParams(); ++i) params.push_back(command.GetParam(i));
			Doors::Order(made, CMD_INSERT, params, ALT_KEY | (production ? CONTROL_KEY : 0));
		};
		if (repeat || repeatGiven) Doors::Order(made, CMD_REPEAT, {repeat ? 1.0f : 0.0f});
		if (factory && !made.unitDef->IsFactoryUnit()) return;
		for (const auto& command : queue) append(command, factory);
		for (const auto& command : rally) append(command, false);
		if (auto* rule = Rally::Find(); rule && !destinations.empty()) {
			bool add = false;
			for (const auto& order : destinations) {
				const auto params = order.point ? std::vector<float>{order.x, order.y, order.z}
				                                : std::vector<float>{static_cast<float>(order.target)};
				if (scripted) rule->SetByScript(made.id, order.cmd, params, add);
				else rule->Set(made.id, order.cmd, params, add);
				add = true;
			}
		}
	}
};

void MoveGuards(int old, CUnit& made) {
	for (CUnit* other : unitHandler.GetActiveUnits()) {
		if (other->isDead || other == &made || other->id == old) continue;
		CCommandAI& ai = *other->commandAI;
		auto* fac = dynamic_cast<CFactoryCAI*>(&ai);
		auto& orders = fac ? fac->newUnitCommands : ai.commandQue;
		CR::Upgrade::RetargetGuards(orders, CMD_GUARD, old, made.id, [&](const ::Command& c) {
			ai.AddCommandDependency(c);
			if (!fac && &c == &orders.front() && ai.orderTarget && ai.orderTarget->id == old) ai.SetOrderTarget(&made);
		});
	}
}

} // namespace

// ---- structure upgrades (ECO-011)

bool EcoFrame::Upgrading(int32_t unit) const { return EconomyRules::Running()->upgrades.Find(unit) != nullptr; }

bool EcoFrame::HelpsUpgrade(int32_t builder, int32_t unit) const {
	EconomyRules::System* rules = EconomyRules::Running();
	const CR::Upgrade::Task* task = rules != nullptr ? rules->upgrades.Find(unit) : nullptr;
	const CUnit* u = Doors::Unit(unit);
	if (task == nullptr || u == nullptr || (Doors::Paused(*u) && !task->Begun())) return false;   // DS-000199
	return rules->upgrades.Helps(builder, unit, rules->upgradeWorld);
}

std::vector<int32_t> EcoFrame::UpgradeUnits() const { return EconomyRules::Running()->upgrades.Ids(); }

// the old structure's place is taken by the new one; its damage is carried over as in the original (CR::Upgrade::CarriedHealth)
int EcoFrame::Replace(int unit, int def) {
	CUnit* u = Doors::Unit(unit);
	if (u == nullptr) return CR::NONE;
	const float3 at = u->pos;
	const int facing = u->buildFacing, team = u->team;
	const float health = u->health, maxHealth = u->maxHealth;
	const UpgradeOrders orders(unit, *u->commandAI);
	// DS-000096: the old unit's death drops the assist records of and on it
	Rally* rally = Rally::Find();
	const Core::Rally::State::AssistCarry assist = rally != nullptr ? rally->state.CarryAssist(unit) : Core::Rally::State::AssistCarry();
	const Core::Rally::State::TargetCarry targets = rally != nullptr ? rally->state.CarryTargets(unit) : Core::Rally::State::TargetCarry();
	Pickup* pickup = Pickup::Find();
	const Core::Pickup::State::FerryCarry ferry = pickup != nullptr ? pickup->state.CarryFerry(unit) : Core::Pickup::State::FerryCarry();
	const float loanOwner = Doors::ParamOf(*u, RelationsApi::LOAN_OWNER, 0);
	// PARITY: the upgraded unit keeps the old one's fire state (as the original's upgrade task)
	const Core::Orders::State* orderState = Orders::Internal::State();
	const std::optional<Core::Orders::FireState> fire =
		orderState != nullptr ? Core::Orders::CarriedFireState(*orderState, unit) : std::nullopt;
	Wrecks::NoWreck(Doors::Now(), unit);
	Abilities* abilities = Abilities::Find();
	if (abilities != nullptr) abilities->HandOver(unit);   // SPC-016 R5: a station's drones move to the new one
	Doors::Kill(*u, false, true);
	UnitCapApi::Bypass(true);   // PARITY:EC13 (faf-re CUnitUpgradeTask.cpp:310-313): an upgrade skips the unit cap, also in an army above it
	CUnit* made = Doors::Create(unitDefHandler->GetUnitDefByID(def), at.x, at.y, at.z, facing, team);
	UnitCapApi::Bypass(false);
	if (abilities != nullptr) abilities->state.handing.reset();
	if (made == nullptr) return CR::NONE;
	Doors::Param(*made, "upgraded_from", static_cast<float>(unit), Doors::ALLIED);   // UI-111: the interface moves the old unit's control groups
	if (maxHealth > 0) Doors::Health(*made, CR::Upgrade::CarriedHealth(health, maxHealth, made->maxHealth));
	if (loanOwner > 0) Doors::Param(*made, RelationsApi::LOAN_OWNER, loanOwner);
	MoveGuards(unit, *made);
	if (rally != nullptr) rally->TargetUpgraded(targets, unit, made->id);
	if (pickup != nullptr) pickup->state.RestoreFerry(ferry, unit, made->id);   // behind MoveGuards: the transports' guards name the new unit by then
	if (fire) Orders::Internal::SetFireState(made->id, *fire);
	orders.Restore(*made, EconomyRules::Running()->upgrades.Values().upgradeCommand);
	if (rally != nullptr && Rally::Factory(*made)) rally->state.RestoreAssist(assist, made->id);
	return made->id;
}

bool EcoFrame::UpgradeGranted(int unit, uint32_t serial, float part, float share) {
	EconomyRules::System* rules = EconomyRules::Running();
	// Replace destroys the source first. Check the engine's capacity, definition limit
	// and team conditions that can reject the spawn before committing to it.
	const auto* task = rules->upgrades.Find(unit);
	bool ready = true;
	if (task != nullptr && task->serial == serial && task->kind == CR::Upgrade::Kind::Upgrade && task->progress + part * share >= 1.0f) {
		const CUnit* u = Doors::Living(unit);
		const UnitDef* to = unitDefHandler->GetUnitDefByID(task->target);
		ready = u != nullptr && to != nullptr && !MatchFreezeApi::Frozen() && unitHandler.CanAddUnit(-1)
			&& unitHandler.CanBuildUnit(to, u->team);
	}
	const CR::Upgrade::Granted g = rules->upgrades.Grant(unit, serial, part, share, rules->upgradeWorld, ready);
	CR::ReportGrant(unit, g, EconomyRules::Reporter(false));
	if (!g.live || !g.done) return g.live;
	const int made = g.task.kind == CR::Upgrade::Kind::Upgrade ? Replace(unit, g.task.target) : CR::NONE;
	rules->upgrades.After(unit, made, g.task.kind, g.task.chainTo, rules->upgradeWorld);   // the chain's next step, the upkeep
	if (keepLogs) upgraded.push_back({unit, made, static_cast<int32_t>(g.task.kind), g.task.start, gs->GetLuaSimFrame(), g.task});
	return true;
}

void EcoFrame::UpgradeStep(int unit) {
	EconomyRules::System* rules = EconomyRules::Running();
	const CR::Upgrade::Task* task = rules->upgrades.Visit(unit, rules->upgradeWorld);
	CR::ReportVisit(unit, task != nullptr, EconomyRules::Reporter(false));
	const CUnit* u = Doors::Unit(unit);
	if (task == nullptr || u == nullptr) return;
	// A task held at full progress (its replacement was unavailable) finishes even on a paused unit, which the new
	// unit inherits. A carried upgrade below full waits for the new owner to unpause it (15-037).
	if (task->progress >= 1.0f) {
		UpgradeGranted(unit, task->serial, 0, 1);
		return;
	}
	const bool paused = Doors::Paused(*u);   // ORD-008 R2: a paused structure adds no progress and no spending of its own
	const Core::Economy::Ledger& ledger = Economy::Live()->Core().Units();
	float own = 0, rate = 0, others = 0;
	if (!ledger.Rate(unit, own)) own = ownRate[u->unitDef->id];
	std::vector<CR::UnitId> builders;
	rules->upgrades.Assist(unit, rules->upgradeWorld, builders);
	CR::ReportAssist(unit, builders, rules->upgrades.Find(unit), EconomyRules::Reporter(false));
	std::vector<CR::Upgrade::TeamRate> helpers;
	for (const CR::UnitId b : builders) {
		if (!ledger.Rate(b, rate)) continue;
		others += rate;
		const CUnit* bu = Doors::Unit(b);
		helpers.push_back({bu != nullptr ? bu->team : u->team, rate});
		Economy::DiscountBuild(b, helpers.back().mass, helpers.back().energy);
	}
	if (!CR::Upgrade::PausedShare(paused, task->Begun(), others, own)) return;   // DS-000199: its assistants go on
	std::optional<float> fixed;
	if (const auto it = state.fixed.find(u->team); it != state.fixed.end()) fixed = it->second;
	std::optional<float> seconds = fixed;
	if (const float quick = Doors::BuildSeconds(u->team); !seconds && quick > 0) seconds = quick;   // God Mode: that long, at the normal cost
	CR::Upgrade::Cost c;
	const float pending = settle > 1 ? state.Pending(EF::UPGRADE, unit, static_cast<int32_t>(task->serial)) : 0.0f;
	if (!rules->upgrades.CostOf(unit, own + others, seconds, rules->upgradeWorld, c, pending)) return;
	CR::ReportCost(unit, c, EconomyRules::Reporter(false));
	if (fixed) UpgradeGranted(unit, c.serial, c.part, 1);
	else {
		// DS-000019: each paying army asks for its own rate's share of this step
		std::vector<CR::Upgrade::TeamRate> shares;
		float mass = 1, energy = 1;   // DS-000160: the structure's own neighbours
		Economy::DiscountBuild(unit, mass, energy);
		CR::Upgrade::RatesByTeam(c.team, own, helpers, shares, mass, energy);
		const float total = own + others;
		for (const CR::Upgrade::TeamRate& s : shares) {
			const float f = total > 0 ? s.rate / total : (s.team == c.team ? 1.0f : 0.0f);
			if (f <= 0) continue;
			Ask(s.team, {c.m * f * s.mass, c.e * f * s.energy}, {EF::UPGRADE, unit, static_cast<int32_t>(c.serial), c.part * f});
		}
	}
}

void EcoFrame::UpgradeFrame() {
	for (const int32_t unit : UpgradeUnits())
		if (Upgrading(unit)) UpgradeStep(unit);
}

int EcoFrame::UpgradeCallIn(const std::string& callin, lua_State* L, int first) {
	EconomyRules::System* rules = EconomyRules::Running();
	const int unit = luaL_checkint(L, first);
	if (callin == "UnitCreated") rules->upgrades.Created(unit, luaL_checkint(L, first + DEF), rules->upgradeWorld);
	else if (callin == "UnitDestroyed") rules->upgrades.Destroyed(unit);
	else if (callin == "UnitTaken")                                                        // 15-037
		// PARITY:FAF lua/SimUtils.lua:257: upgrades carry over unless the match shares until death
		rules->upgrades.Carried(unit, MatchOptionsApi::Text("share_on_defeat", "share") != "until_death", rules->upgradeWorld);
	const bool fallback = callin == "CommandFallback";
	if (!fallback && callin != "AllowCommand") return 0;
	const CR::Upgrade::Settings& s = rules->upgrades.Values();
	if (fallback && luaL_checkint(L, first + 3) != s.upgradeCommand) return 0;
	const ::Command c = PlacedAsk::ReadCommand(L, first);
	if (c.GetID() != s.upgradeCommand && c.GetID() != s.enhanceCommand && c.GetID() != s.waitCommand && c.GetID() != s.stopCommand
		&& c.GetID() != s.guardCommand) return Yes(L, true);
	std::optional<float> want;
	if (c.GetNumParams() > 0) want = c.GetParam(0);
	const CUnit* source = Doors::Living(unit);
	// A support conversion needs a completed matching primary. Cancellation
	// remains available if the primary is lost while the job is running.
	if (source && c.GetID() == s.upgradeCommand && !(c.GetOpts() & RIGHT_MOUSE_KEY)) {
		if (const auto* d = rules->upgrades.Def(source->unitDef->id); d && d->to != CR::NONE) {
			const int target = d->support != CR::NONE && want == static_cast<float>(d->support) ? d->support : d->to;
			if (rules->tech.Frozen(target, source->team) && !state.Free(source->team)) return Yes(L, false);
		}
	}
	const bool prior = !fallback && source != nullptr && source->commandAI != nullptr && !source->commandAI->commandQue.empty();
	const CR::Upgrade::Answer a = rules->upgrades.Command(unit, luaL_checkint(L, first + DEF), c.GetID(), (c.GetOpts() & RIGHT_MOUSE_KEY) != 0,
		(c.GetOpts() & INTERNAL_ORDER) != 0, want, rules->upgradeWorld, fallback || (c.GetOpts() & SHIFT_KEY) != 0, prior);
	rules->upgradeWorld.stores.clear();
	CR::ReportCommand(unit, a, EconomyRules::Reporter(false));
	if (fallback) {
		Yes(L, true);   // handled
		Yes(L, true);   // the native task owns the upgrade from here
		return 2;
	}
	if (a.refund && keepLogs) upgradeRefunds.push_back({unit, a.refund->team, a.refund->m, a.refund->e});
	if (a.refusal != CR::Upgrade::Refusal::None) return Refuse(L, unit, CR::Upgrade::Reason(a.refusal));
	return Yes(L, a.allowed);
}

// ---- tech (ECO-013)

int EcoFrame::TechCallIn(const std::string& callin, lua_State* L, int first) {
	EconomyRules::System* rules = EconomyRules::Running();
	if (callin == "AllowUnitCreation") {
		if (!lua_isnumber(L, first + DEF)) return Yes(L, true);
		const int builder = lua_toint(L, first + DEF);
		const int team = luaL_checkint(L, first + TEAM);
		// Direct engineer placement needs the same HQ as an in-place conversion.
		// A support factory without its HQ drops the units it may not build (Tech::MayBuild).
		const int product = luaL_checkint(L, first);
		const auto answer = CR::Tech::Start(rules->tech.Frozen(product, team), state.Free(team), Upgrading(builder), !rules->MayBuild(builder, product));
		CR::ReportCreationAnswer(builder, answer.allow, EconomyRules::Reporter(false));
		if (answer.allow) return Yes(L, true);
		lua_pushboolean(L, false);
		lua_pushboolean(L, answer.drop);   // PassHost defaults to discarding an order on a bare false
		return 2;   // DESIGN: allow and drop
	}
	const int unit = luaL_checkint(L, first), def = luaL_checkint(L, first + DEF), team = luaL_checkint(L, first + TEAM);
	if (callin == "UnitFinished") {
		rules->tech.Add(unit, def, team);
	} else if (callin == "UnitDestroyed") {
		rules->tech.Drop(unit, def, team);
	} else if (callin == "UnitGiven") {
		rules->tech.Drop(unit, def, luaL_checkint(L, first + OLD_TEAM));
		const CUnit* u = unitHandler.GetUnit(unit);
		if (u != nullptr && !u->beingBuilt) rules->tech.Add(unit, def, team);
	}
	const CR::Tech::DefTech* d = rules->tech.Def(def);
	if (d != nullptr && d->domain != CR::Tech::NO_DOMAIN) CR::ReportBest(unit, rules->tech.Best(team, d->domain), EconomyRules::Reporter(false));
	return 0;
}

// ---- unit rules (T36)

int EcoFrame::T36CallIn(const std::string& callin, lua_State* L, int first) {
	EconomyRules::System* rules = EconomyRules::Running();
	const int unit = luaL_checkint(L, first);
	if (callin == "UnitDestroyed") {
		rules->scouts.Destroyed(unit);
		return 0;
	}
	const UnitDef* def = unitDefHandler->GetUnitDefByID(luaL_checkint(L, first + DEF));
	if (callin == "UnitFinished") {
		CR::Point at;
		if (def != nullptr && CR::T36::KindOf(def->ident) == CR::T36::Kind::Scout && rules->scoutWorld.Position(unit, at))
			rules->scouts.Finished(unit, at, rules->scoutWorld);
	} else if (callin == "UnitFromFactory" && def != nullptr && lua_isnumber(L, first + FACTORY_DEF)) {
		rules->FromFactory(unit, def->id, luaL_checkint(L, first + FACTORY), lua_toint(L, first + FACTORY_DEF));
	}
	return 0;
}

// ---- cancel and decay (ECO-016)

int EcoFrame::CancelCallIn(const std::string& callin, lua_State* L, int first) {
	EconomyRules::System* rules = EconomyRules::Running();
	const int unit = luaL_checkint(L, first);
	if (callin == "UnitCreated") rules->cancels.Created(unit, luaL_checkint(L, first + DEF), rules->cancelWorld);
	else if (callin == "UnitFinished") rules->cancels.Finished(unit, rules->cancelWorld);
	else if (callin == "UnitDestroyed") rules->cancels.Destroyed(unit);
	if (callin != "AllowCommand") return 0;
	const ::Command c = PlacedAsk::ReadCommand(L, first);
	const auto has = [&c](int bit) { return (c.GetOpts() & bit) != 0; };
	if (c.GetID() < 0 && has(RIGHT_MOUSE_KEY)) {
		const CR::UnitId item = rules->cancels.Command(unit, luaL_checkint(L, first + DEF), c.GetID(), true, has(SHIFT_KEY), has(CONTROL_KEY),
			has(ALT_KEY), rules->cancelWorld);
		CR::ReportMark(unit, item, EconomyRules::Reporter(false));
	}
	return Yes(L, true);
}

void EcoFrame::CancelFrame(int frame) {
	EconomyRules::System* rules = EconomyRules::Running();
	for (const int32_t unit : rules->cancels.PendingIds())   // the engine removes a unit it kept inside the call
		CR::ReportConfirm(unit, rules->cancels.Confirm(unit, frame, rules->cancelWorld), EconomyRules::Reporter(false));
	const int interval = Core::Rate::Every(DECAY_S);
	if (frame % interval != 0) return;
	std::vector<CR::UnitId> targets;
	BuildSteps::Live()->Core().BuiltTargets(targets);
	for (const int32_t unit : UpgradeUnits()) targets.push_back(unit);
	rules->cancels.Decay(targets, rules->cancelWorld, interval);
}

bool EcoFrame::CancelSite(int32_t unit, std::optional<int> team) {
	EconomyRules::System* rules = EconomyRules::Running();
	const BuildSteps::System* build = BuildSteps::Live();
	const bool answer = rules->cancels.CancelSite(unit, team, build->Core().BuiltBy(unit) != Core::BuildSteps::NONE, rules->cancelWorld);
	CR::ReportSite(unit, answer, EconomyRules::Reporter(false));
	CUnit* u = answer ? Doors::Unit(unit) : nullptr;
	if (u == nullptr) return answer;
	// ECO-016 R5 (PARITY:10-089, owner 2026-12-13): a player's site cancel returns nothing
	Wrecks::NoWreck(Doors::Now(), unit);
	Doors::Kill(*u, false, true);
	return true;
}

// "cancelsite:<unit>", for dev checks: the game's own cancel ends the builders' orders and leaves the site (ECO-016 v3 R5)
bool EcoFrame::PlayerMessage(const std::string& msg, int player) {
	static const std::string OP = "cancelsite:";
	if (msg.compare(0, OP.size(), OP) != 0) return false;
	const std::string id = msg.substr(OP.size());
	constexpr size_t DIGITS = 9;   // DESIGN: fits an int
	if (id.empty() || id.size() > DIGITS || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return false;
	const int unit = std::atoi(id.c_str());
	if (Doors::Unit(unit) == nullptr) return false;
	const CPlayer* p = playerHandler.IsValidPlayer(player) ? playerHandler.Player(player) : nullptr;
	if (p == nullptr || p->spectator) return true;   // 01-095: a spectator cancels nothing (SimCallbacks gate)
	CancelSite(unit, p->team);
	return true;
}

// ---- build reasons

int EcoFrame::ReasonsCallIn(const std::string& callin, lua_State* L, int first) {
	EconomyRules::System* rules = EconomyRules::Running();
	const int unit = luaL_checkint(L, first);
	if (callin == "UnitCreated") rules->reasons.Created(unit, !rules->buttons.Options(luaL_checkint(L, first + DEF)).empty());
	else if (callin == "UnitDestroyed") rules->reasons.Destroyed(unit);
	return 0;
}

void EcoFrame::ReasonsFrame(int frame) {
	EconomyRules::System* rules = EconomyRules::Running();
	if (rules->reasons.CapStep(frame)) {   // the unit cap, read once a period (MCH-003)
		std::vector<bool> caps(teamHandler.ActiveTeams());
		for (size_t team = 0; team < caps.size(); ++team) caps[team] = UnitCapApi::AtCap(static_cast<int>(team), 0);
		rules->reasons.Caps(caps);
	}
	rules->reasons.Pass(frame, "engine", rules->buttons);   // the restrictions never change in a match
}

// ---- adjacency (ECO-014): unfinished structures give nothing; another army's is no neighbour of the old one

int EcoFrame::AdjacencyCallIn(const std::string& callin, lua_State* L, int first) {
	EconomyRules::System* rules = EconomyRules::Running();
	const int unit = luaL_checkint(L, first);
	if (callin != "UnitFinished") rules->Remove(unit, config.adjGap);
	if (callin == "UnitFinished" || callin == "UnitGiven") rules->Add(unit, luaL_checkint(L, first + DEF), config.adjGap);
	return 0;
}

} // namespace KT1
