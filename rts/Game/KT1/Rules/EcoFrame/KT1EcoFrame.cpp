/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: EcoFrame (version 1; LUA-FREE S17 to S20). The economy's run order, which the gadgets held: the rules Economy, BuildSteps,
// EconomyRules, TimedRules and Placement decide; this rule calls them at the gadgets' places, makes the requests the Lua made
// (upgrades, shield top-ups, weapon charges) and gives them their values.
//
// Replaces:   LuaRules/Gadgets/game_eco.lua, eco_upgrade.lua, eco_cancel.lua, eco_tech.lua, eco_adjacency.lua, unit_t36_rules.lua,
//             bld_reasons.lua, game_placement.lua, cmb_charge.lua
// Switch:     mod option kt1_ecoframe (default on); needs kt1_economy, kt1_buildsteps and kt1_economyrules on
// Config:     gamedata/kt1/ecoframe.lua (the values of the data tables the gadgets read)
// Timer:      KT1::EcoFrame
// Place:      H07 passes under the gadgets' names and layers
// Synced:     yes; saved (Persist::Saved). What it hands over at a game's start the rules save themselves
//
// Differences from the Lua: a development gadget's own request is answered at its next look (EcoFrame.Grants).
#pragma GCC optimize("fp-contract=off")

#include <cstdlib>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/BuildSteps/BuildStepsApi.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameRule.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/EconomyRules/EconomyRulesSystem.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "Game/KT1/Rules/TimedRules/TimedRulesApi.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace EF = Core::EcoFrame;

namespace {

constexpr const char* NAME = "EcoFrame";
constexpr const char* PLACE = "Structure placement";
constexpr const char* UPGRADES = "Structure upgrades";
constexpr const char* TECH = "Tech progression";
constexpr const char* CHARGE = "Weapon charge";
constexpr const char* T36 = "T36 unit rules";
constexpr const char* CANCEL = "Cancel and decay";
constexpr const char* REASONS = "Build reasons";
constexpr const char* ECONOMY = "Construction economy";
constexpr const char* ADJACENCY = "Adjacency bonuses";
// the gadgets' layers
constexpr int PLACE_LAYER = -15, RULES_LAYER = 0, T36_LAYER = 1, CANCEL_LAYER = 2, REASONS_LAYER = 10, ECONOMY_LAYER = 1000, ADJACENCY_LAYER = 1100;   // DESIGN

} // namespace

EcoFrame::EcoFrame() : Rule({NAME, 1, true,
	"game_eco; eco_upgrade; eco_cancel; eco_tech; eco_adjacency; unit_t36_rules; bld_reasons; game_placement; cmb_charge", true, false, false,
	Core::Registry::Persist::Saved}) {}

EcoFrame* EcoFrame::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<EcoFrame*>(r) : nullptr;
}

void EcoFrame::Start() {
	if (Economy::Live() == nullptr || BuildSteps::Live() == nullptr || EconomyRules::Running() == nullptr) {
		LOG_L(L_FATAL, "[KT1] kt1_ecoframe needs kt1_economy, kt1_buildsteps and kt1_economyrules on");
		std::abort();
	}
	CTimeProfiler::RegisterTimer("KT1::EcoFrame");
	HandBuildValues();
	ResetRules();
	consumer = Economy::AddConsumer(NAME, this, &EcoFrame::Granted);   // after BuildSteps' own, as the gadget's load order had it
}

void EcoFrame::Save(Core::Registry::Writer& w) const {
	EF::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool EcoFrame::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != EF::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

void EcoFrame::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({PLACE, PLACE_LAYER, {"GameFrame"}});
	out.push_back({UPGRADES, RULES_LAYER, {"GameFrame", "UnitCreated", "UnitDestroyed", "UnitTaken", "AllowCommand", "CommandFallback"}});
	out.push_back({TECH, RULES_LAYER, {"UnitFinished", "UnitDestroyed", "UnitGiven", "AllowUnitCreation"}});
	out.push_back({CHARGE, RULES_LAYER, {"GameFrame"}});
	out.push_back({T36, T36_LAYER, {"GameFrame", "UnitFinished", "UnitDestroyed", "UnitFromFactory"}});
	out.push_back({CANCEL, CANCEL_LAYER, {"GameFrame", "AllowCommand", "UnitCreated", "UnitFinished", "UnitDestroyed"}});
	out.push_back({REASONS, REASONS_LAYER, {"GameFrame", "UnitCreated", "UnitDestroyed"}});
	out.push_back({ECONOMY, ECONOMY_LAYER, {"GameFrame", "UnitCreated", "UnitFinished", "UnitDestroyed", "UnitGiven", "AllowUnitBuildStep",
		"AllowFeatureBuildStep", "AllowUnitCaptureStep", "AllowCommand", "AllowUnitCreation"}});
	out.push_back({ADJACENCY, ADJACENCY_LAYER, {"UnitFinished", "UnitDestroyed", "UnitGiven", "UnitTaken"}});
}

void EcoFrame::RunPass(const std::string& name, int frame) {
	const ScopedTimer timer(hashString("KT1::EcoFrame"));
	if (name == PLACE) { if (!keepLogs) Placement::DropRecords(); }
	else if (name == UPGRADES) UpgradeFrame();
	else if (name == CHARGE) TimedRules::RunChargePass();
	else if (name == T36) EconomyRules::Running()->scouts.Frame(frame, EconomyRules::Running()->unitValues, EconomyRules::Running()->scoutWorld, [](const auto&) {});
	else if (name == CANCEL) CancelFrame(frame);
	else if (name == REASONS) ReasonsFrame(frame);
	else if (name == ECONOMY) Construction(frame);
}

OrderAnswer EcoFrame::PassAllow(const std::string& name, const OrderAsk& ask) {
	const int32_t cmd = ask.Id();
	if (name == ECONOMY) return OrderSays(EconomyOrder(ask.unit, ask.order));
	if (name == CANCEL) return cmd < 0 && (ask.order.GetOpts() & RIGHT_MOUSE_KEY) != 0 ? OrderAnswer::Ask : OrderAnswer::Nothing;
	if (name != UPGRADES) return OrderAnswer::Ask;
	const auto& s = EconomyRules::Running()->upgrades.Values();
	return cmd == s.upgradeCommand || cmd == s.enhanceCommand || cmd == s.waitCommand || cmd == s.stopCommand || cmd == s.guardCommand
		? OrderAnswer::Ask : OrderAnswer::Nothing;
}

bool EcoFrame::PassGone(const std::string& name, const UnitGone& gone) {
	EconomyRules::System* rules = EconomyRules::Running();
	if (name == UPGRADES) rules->upgrades.Destroyed(gone.unit);
	else if (name == T36) rules->scouts.Destroyed(gone.unit);
	else if (name == CANCEL) rules->cancels.Destroyed(gone.unit);
	else if (name == REASONS) rules->reasons.Destroyed(gone.unit);
	else if (name == ECONOMY) Destroyed(gone.unit);
	else if (name == ADJACENCY) rules->Remove(gone.unit, config.adjGap);
	else return false;
	return true;
}

int EcoFrame::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	if (name == UPGRADES) return UpgradeCallIn(callin, L, first);
	if (name == TECH) return TechCallIn(callin, L, first);
	if (name == T36) return T36CallIn(callin, L, first);
	if (name == CANCEL) return CancelCallIn(callin, L, first);
	if (name == REASONS) return ReasonsCallIn(callin, L, first);
	if (name == ECONOMY) return EconomyCallIn(callin, L, first);
	if (name == ADJACENCY) return AdjacencyCallIn(callin, L, first);
	return 0;
}

// ---- EcoFrameApi.h

namespace EcoFrameApi {
bool Active() { return EcoFrame::Find() != nullptr; }
std::optional<bool> SupportNeedsHQ(int32_t unit, int32_t target) {
	const EcoFrame* r = EcoFrame::Find();
	const auto* rules = EconomyRules::Running();
	if (r == nullptr || rules == nullptr || rules->Checking()) return std::nullopt;
	const CUnit* source = Doors::Living(unit);
	if (source == nullptr || source->beingBuilt || source->buildProgress < 1.0f) return std::nullopt;
	const auto* d = rules->upgrades.Def(source->unitDef->id);
	if (d == nullptr || !d->plant || d->to == Core::EconomyRules::NONE || (target != d->support && target != d->to)) return std::nullopt;
	const auto* step = rules->tech.Def(target);
	if (step == nullptr || step->role != Core::EconomyRules::Tech::Role::Secondary) return std::nullopt;
	// Same target and current owner as UpgradeCallIn. This is never a cancellation test.
	return rules->tech.Frozen(target, source->team) && !r->state.Free(source->team);
}
bool CanStartFactoryBuild(int32_t unit, int32_t team) {
	const EcoFrame* r = EcoFrame::Find();
	return r == nullptr || Core::EconomyRules::Tech::Start(false, r->state.Free(team), r->Upgrading(unit)).allow;
}
bool NeedsHQ(int32_t def, int32_t team) {
	const EcoFrame* r = EcoFrame::Find();
	const auto* rules = EconomyRules::Running();
	return r != nullptr && rules != nullptr && !r->state.Free(team) && rules->tech.Frozen(def, team);
}
bool FactoryMayBuild(int32_t unit, int32_t product, int32_t team) {
	const EcoFrame* r = EcoFrame::Find();
	return r == nullptr || r->state.Free(team) || EconomyRules::Running()->MayBuild(unit, product);
}
bool RemovesPausedBuild(int order, bool waiting, std::size_t position) {
	return Core::EconomyRules::Cancel::RemovesPausedBuild(order, waiting, position) && Active();
}
bool FactoryCancelled(int32_t item) {
	if (!Active()) return false;
	// REQ ECO-016 R4: suppress the engine metal credit.
	EconomyRules::Running()->cancels.FactoryCancelled(item);
	return true;
}
void SetCheatFixed(int32_t team, float seconds) {
	// The next settlement replaces BuildSteps' fixed teams from this saved map.
	if (EcoFrame* r = EcoFrame::Find()) {
		if (seconds > 0.0f) r->state.fixed[team] = seconds;
		else r->state.fixed.erase(team);
	}
	BuildSteps::SetCheatFixed(team, seconds);
}
void RequestCharge(int32_t team, float energy, int32_t unit, int32_t weapon) {
	if (EcoFrame* r = EcoFrame::Find()) r->Ask(team, {0, energy}, {EF::CHARGE, unit, weapon, energy});
}
void NoBlast(int32_t unit, bool on) {
	EcoFrame* r = EcoFrame::Find();
	if (r == nullptr) return;
	if (on) r->state.noBlast.insert(unit);
	else r->state.noBlast.erase(unit);
}
bool HasNoBlast(int32_t unit) {
	const EcoFrame* r = EcoFrame::Find();
	return r != nullptr && r->state.noBlast.count(unit) != 0;
}
void BuildSpeed(int32_t unit, float speed) {
	if (!Active()) return;
	Economy::SetBuildSpeed(Doors::Now(), unit, speed);
	Core::BuildSteps::Input in = BuildSteps::System::Change(Core::BuildSteps::Op::BuildSpeed, unit);
	in.value = speed;
	BuildSteps::Live()->Do(in);
}
std::vector<int32_t> UpgradeUnits() {
	const EcoFrame* r = EcoFrame::Find();
	return r != nullptr ? r->UpgradeUnits() : std::vector<int32_t>{};
}
bool Upgrading(int32_t unit) {
	const EcoFrame* r = EcoFrame::Find();
	return r != nullptr && r->Upgrading(unit);
}
// PARITY:FAF lua/SimUtils.lua:201-231 (also a capture, lua/sim/Unit.lua:1011): the upgrade is started again at no cost to the new owner and
// paused. OrderRules pauses it too, but only in its next pass, and the upgrade's own step comes before that.
void ArrivesPaused(int32_t unit) {
	if (!Upgrading(unit)) return;
	CUnit* u = Doors::Living(unit);
	if (u != nullptr && !Doors::Paused(*u)) Doors::Order(*u, CMD_WAIT, {}, INTERNAL_ORDER);
}
bool HelpsUpgrade(int32_t builder, int32_t unit) {
	const EcoFrame* r = EcoFrame::Find();
	return r != nullptr && r->HelpsUpgrade(builder, unit);
}
} // namespace EcoFrameApi

// ORDER: 4845, no phase: the passes run at their layers. After every rule it hands values to
KT1_REGISTER_SYSTEM(EcoFrame, 4845, EcoFrame)

} // namespace KT1
