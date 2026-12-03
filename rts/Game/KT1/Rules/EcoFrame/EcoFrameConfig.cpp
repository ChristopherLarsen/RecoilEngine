/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule EcoFrame: its config (gamedata/kt1/ecoframe.lua) and what it hands to the economy's rules at the start of a game.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameRule.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/EconomyRules/EconomyRulesSystem.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "Lua/LuaParser.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace CB = Core::BuildSteps;
namespace CU = Core::EconomyRules::Upgrade;

namespace {

constexpr int CMD_UPGRADE = 39300, CMD_ENHANCE = 39301;   // DESIGN (eco_upgrade.lua): its commands
constexpr float HALF = 0.5f;                              // DESIGN: round half up

float Number(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it == def.customParams.end() ? 0.0f : std::strtof(it->second.c_str(), nullptr);
}

} // namespace

void EcoFrame::LoadConfig(const LuaTable& t) {
	const LuaTable b = t.SubTable("build");
	CB::Values& v = config.build;
	v.startHealth = b.GetFloat("construction_start_health", 1);
	v.reclaimFactor = b.GetFloat("reclaim_rate_factor", 1);
	v.captureFactor = b.GetFloat("capture_rate_factor", 1);
	v.repairFactor = b.GetFloat("repair_cost_factor", 1);
	v.unitReclaimFactor = b.GetFloat("unit_reclaim_rate_factor", 1);
	v.unitReclaimMult = b.GetFloat("unit_reclaim_time_mult", 1);
	v.wreckMult = b.GetFloat("wreck_mult", 1);
	v.captureGrace = b.GetInt("capture_grace", 0);
	v.checkS = b.GetFloat("check_s", 0);
	v.restartS = b.GetFloat("restart_s", 0);
	v.clearAirS = b.GetFloat("clear_air_s", 0);
	v.padFree = b.GetFloat("pad_free", 0);
	v.cell = b.GetFloat("cell", 1);
	config.refTick = b.GetFloat("ref_tick", 0);
	config.workTicks = b.GetFloat("work_latency", 0);
	config.reclaimTicks = b.GetFloat("reclaim_latency", 0);
	config.exitWaitS = b.GetFloat("exit_wait_s", 0);
	config.animS = b.GetFloat("anim_s", 0);
	const LuaTable holds = t.SubTable("holds");
	for (int i = 1; i <= holds.GetLength(); ++i) {
		const LuaTable h = holds.SubTable(i);
		config.holds.push_back({h.GetString("factory", ""), h.GetString("unit", ""), h.GetFloat("s", 0)});
	}
	const LuaTable ideals = t.SubTable("ideal");
	for (int i = 1; i <= ideals.GetLength(); ++i) config.ideals.push_back({ideals.SubTable(i).GetString("name", ""), ideals.SubTable(i).GetFloat("s", 0)});
	const LuaTable points = t.SubTable("points");
	for (int i = 1; i <= points.GetLength(); ++i) {
		const LuaTable p = points.SubTable(i);
		Core::Placement::Deposit d;
		d.x = p.GetFloat("x", 0);
		d.z = p.GetFloat("z", 0);
		d.nx = p.GetInt("nx", 0);
		d.nz = p.GetInt("nz", 0);
		config.points.push_back(d);
	}
	config.pointsError = t.GetString("points_error", "");
	const LuaTable s = t.SubTable("settle");
	config.window = s.GetFloat("power_average_window", 0);
	config.fieldRestart = s.GetFloat("field_restart_delay", 0);
	config.stallRestart = s.GetFloat("stall_restart_delay", -1);   // DESIGN: below 0, none given
	config.shieldTopUp = t.GetFloat("shield_topup", 1);
	config.healthStep = t.GetFloat("health_step", 0);
	config.adjGap = t.GetFloat("adj_gap", 1);
	const LuaTable u = t.SubTable("upgrade");
	config.upgrade.assistRadius = u.GetFloat("assist_radius", 0);
	config.upgrade.assistLook = u.GetInt("assist_look", 0);
	const LuaTable c = t.SubTable("cancel");
	config.cancel.decayPerSecond = c.GetFloat("decay", 0);
	config.cancel.decaySteps = c.GetFloat("decay_frames", 0);
	config.cancel.confirmSteps = c.GetInt("confirm_frames", 0);
	config.cancel.takeShift = c.GetInt("shift", 1);
	config.cancel.takeCtrl = c.GetInt("ctrl", 1);
	const LuaTable d = t.SubTable("t36");
	config.t36.deployIdle = d.GetFloat("deploy_idle_s", 0);
	config.t36.deployPack = d.GetFloat("deploy_pack_s", 0);
	config.t36.launchDist = d.GetFloat("launch_dist", 0);
	config.t36.floatBase = d.GetFloat("float_base", 0);
	config.t36.floatStep = d.GetFloat("float_step", 0);
	config.t36.exitMargin = d.GetFloat("exit_margin", 0);
	config.factoryLog = d.GetBool("fac_test", false);
	const LuaTable r = t.SubTable("reasons");
	config.reasonsPeriodS = r.GetFloat("period_s", 1);
	config.reasonsRefresh = std::max(1, r.GetInt("refresh", 1));
	config.reasonsDebug = r.GetBool("debug", false);
	config.restricted = r.GetString("restricted", "");
	config.cap = r.GetString("cap", "");
	config.tier = r.GetString("tier", "");
}

// game_eco.lua's start: the economy and the walk afresh, then their values
void EcoFrame::HandBuildValues() {
	Economy::System* economy = Economy::Live();
	BuildSteps::System* build = BuildSteps::Live();
	const int32_t sps = Core::Rate::StepsPerSecond();
	settle = Core::EcoFrame::SettleSteps(sps);
	settlesPerSecond = static_cast<float>(sps) / static_cast<float>(settle);
	economy->Reset();
	build->Reset();
	CB::Input in = BuildSteps::System::Change(CB::Op::Values, CB::NONE);
	in.values = config.build;
	CB::Values& v = in.values;
	const float perTick = std::max(1.0f, std::floor(config.refTick * static_cast<float>(sps) + HALF));
	v.settleSteps = settle;
	v.stepsPerSecond = sps;
	v.settlesPerSecond = settlesPerSecond;
	v.workLatency = config.workTicks * perTick;
	v.reclaimLatency = config.reclaimTicks * perTick;
	v.exitWait = Core::Rate::Every(config.exitWaitS);
	v.animSteps = std::floor(config.animS * static_cast<float>(sps) + HALF);
	build->Do(in);
	for (const Hold& h : config.holds) {
		for (const int f : build->DefsOfCode(h.factory)) {
			for (const int u : build->DefsOfCode(h.unit)) {
				CB::Input hold = BuildSteps::System::Change(CB::Op::PairHold, f);
				hold.def = u;
				hold.value = h.s;
				build->Do(hold);
			}
		}
	}
	for (const Ideal& i : config.ideals) {
		const int def = build->DefOfName(i.name);
		if (def == CB::NONE) continue;
		CB::Input clear = BuildSteps::System::Change(CB::Op::IdealClear, def);
		clear.value = i.s;
		build->Do(clear);
	}
	CB::Input points = BuildSteps::System::Change(CB::Op::Points, CB::NONE);
	points.points = config.points;
	build->Do(points);
	if (!config.pointsError.empty()) LOG("[MAP-DEPOSITS] %s (no usable deposit layout)", config.pointsError.c_str());
	Placement::SetPoints(config.points, config.build.cell);
	Placement::PaysFeatureEnergy(true);   // map props pay their energy
	economy->SetValues(config.window, config.fieldRestart, config.stallRestart >= 0 ? config.stallRestart : economy->Core().Values().stallRestartSeconds);
	economy->Facts().overflowDefault = MatchOptionsApi::Yes("overflow_default");
}

// eco_upgrade.lua's, eco_cancel.lua's, eco_tech.lua's, eco_adjacency.lua's, unit_t36_rules.lua's and bld_reasons.lua's start
void EcoFrame::ResetRules() {
	EconomyRules::System* rules = EconomyRules::Running();
	const int32_t sps = Core::Rate::StepsPerSecond();
	CU::Settings up = config.upgrade;
	up.upgradeCommand = CMD_UPGRADE;
	up.enhanceCommand = CMD_ENHANCE;
	up.stepsPerSecond = static_cast<float>(sps);
	up.upgradeName = "Upgrade";
	up.upgradeAction = "eco_upgrade";
	up.upgradeTip = "Upgrade to ";
	up.enhanceName = "Enhance";
	up.enhanceAction = "eco_enhance";
	up.enhanceTip = "Self-build enhancement";
	rules->ResetUpgrades(std::move(up));
	Core::EconomyRules::Cancel::Settings cancel = config.cancel;
	cancel.stepsPerSecond = static_cast<float>(sps);
	rules->ResetCancels(cancel);
	rules->ResetTech();
	rules->ResetAdjacency();
	rules->ResetScouts(Core::Rate::Every(HALF));   // DESIGN (unit_t36_rules.lua): the scouts are looked at twice a second
	rules->unitValues = config.t36;
	rules->factoryLog = config.factoryLog;
	Core::EconomyRules::Reasons::Settings why;
	why.period = Core::Rate::Every(config.reasonsPeriodS);
	why.refresh = config.reasonsRefresh;
	why.textRestricted = config.restricted;
	why.textCap = config.cap;
	ownRate.assign(unitDefHandler->NumUnitDefs() + 1, 0.0f);
	isFactory.assign(unitDefHandler->NumUnitDefs() + 1, 0);
	for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {
		if (def.id <= 0) continue;   // slot 0 is no def
		const auto tier = def.customParams.find(def.customParams.count("tier") != 0 ? "tier" : "eco_tier");
		char* end = nullptr;
		const float n = tier == def.customParams.end() ? 1.0f : std::strtof(tier->second.c_str(), &end);
		const int shown = static_cast<int>(tier == def.customParams.end() || end == tier->second.c_str() ? 1.0f : n);
		std::string text = config.tier;
		if (const size_t at = text.find('0'); at != std::string::npos) text.replace(at, 1, std::to_string(shown));
		why.textTier[end != nullptr && end == tier->second.c_str() ? 1.0f : n] = text;
		const float rate = Number(def, "eco_build_rate");
		ownRate[def.id] = rate != 0 ? rate : def.buildSpeed;
		const auto plant = def.customParams.find("plant");
		isFactory[def.id] = def.IsFactoryUnit() || (plant != def.customParams.end() && plant->second == "1");
	}
	rules->ResetReasons(std::move(why), config.reasonsDebug);
}

} // namespace KT1
