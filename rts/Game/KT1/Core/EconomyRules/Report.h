/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: the values the check compares and the trace records, defined once. No engine include.
//
// give(column, id, index, count, value): the keys of Host/CheckColumns.h, and of the Lua twins'
// Spring.KT1.Check.Answer("EconomyRules", column, id, index, count, value) (LuaRules/kt1/economyrules.lua).
// The family's columns (EconomyRulesColumns.h): upgrade_progress, upgrade_target, adjacency, tech_frozen,
// decay_progress, build_reason, deploy_state and allow_answer. The others are the rest of what the Lua decides and
// gives the engine. id: the unit, where a key does not say otherwise.
#ifndef KT1_CORE_ECONOMY_RULES_REPORT_H
#define KT1_CORE_ECONOMY_RULES_REPORT_H

#include <cstddef>
#include <span>
#include <string>

#include "Adjacency.h"
#include "Cancel.h"
#include "Reasons.h"
#include "T36.h"
#include "Upgrade.h"

namespace KT1::Core::EconomyRules {

constexpr int ALLOW_CREATION = 1;   // DESIGN: allow_answer's index of AllowUnitCreation (tech)
constexpr int ALLOW_UPGRADE = 2;    // DESIGN: allow_answer's index of AllowCommand (upgrades)
constexpr int PARAM_SUSPENDED = 3;  // DESIGN: upgrade_param's index of the suspended work, after the rules params

// ---- unit rules (T36)
template<class G> void ReportScout(const T36::Seen& s, G&& give) {
	give("deploy_state", s.unit, 0, 0, s.deployed ? 1.0f : 0.0f);
	give("scout_still", s.unit, 0, 0, s.still);
	if (s.until >= 0) give("pack_until", s.unit, 0, 0, static_cast<float>(s.until));
}

// move control taken (index 1) or given back (index 0)
template<class G> void ReportHold(UnitId unit, bool on, G&& give) { give("move_ctrl", unit, on ? 1 : 0, 0, 1.0f); }

template<class G> void ReportDeployed(UnitId unit, bool on, G&& give) {
	give("deploy_param", unit, 0, 0, on ? 1.0f : 0.0f);
}

// the front move order a factory's unit is given, and the exit it is turned to
template<class G> void ReportLeg(UnitId unit, const T36::Leg& leg, float height, G&& give) {
	if (leg.turn) give("exit_face", unit, 0, 0, static_cast<float>(leg.facing));
	give("exit_move", unit, 0, 0, leg.to.x);
	give("exit_move", unit, 1, 0, height);
	give("exit_move", unit, 2, 0, leg.to.z);   // DESIGN (engine order): z
}

// ---- tech
template<class G> void ReportFrozen(UnitId unit, bool frozen, G&& give) {
	give("tech_frozen", unit, 0, 0, frozen ? 1.0f : 0.0f);
}

template<class G> void ReportBest(UnitId unit, float best, G&& give) { give("tech_best", unit, 0, 0, best); }

template<class G> void ReportCreationAnswer(UnitId builder, bool allowed, G&& give) {
	give("allow_answer", builder, ALLOW_CREATION, 0, allowed ? 1.0f : 0.0f);
}

// ---- adjacency: energy, mass, upkeep
template<class G> void ReportFactors(UnitId unit, const Adjacency::Factors& f, G&& give) {
	give("adjacency", unit, 0, 0, f.energy);
	give("adjacency", unit, 1, 0, f.mass);
	give("adjacency", unit, 2, 0, f.upkeep);   // DESIGN: the third factor
}

// ---- build reasons: a builder redone in full, and each button written
template<class G> void ReportLooked(UnitId unit, const std::optional<float>& need, G&& give) {
	give("needs_tier", unit, 0, 0, need.value_or(0.0f));
}

template<class G> void ReportEdit(UnitId unit, int option, Reasons::Reason reason, const std::string& tooltip, G&& give) {
	give("build_reason", unit, option, 0, static_cast<float>(reason));
	give("reason_text", unit, option, 0, TextHash(tooltip));
}

// ---- upgrades
template<class G> void ReportButton(UnitId unit, int command, const std::string& tooltip, G&& give) {
	give("upgrade_desc", unit, command, 0, TextHash(tooltip));
}

// index: Upgrade::Param, or PARAM_SUSPENDED
template<class G> void ReportUpgradeParam(UnitId unit, int index, float value, G&& give) {
	give("upgrade_param", unit, index, 0, value);
}

template<class G> void ReportStarted(UnitId unit, const Upgrade::Task& t, G&& give) {
	give("upgrade_target", unit, 0, 0, t.target == NONE ? 0.0f : static_cast<float>(t.target));
	give("upgrade_start", unit, 0, 0, t.work);
	give("upgrade_start", unit, 1, 0, t.m);
	give("upgrade_start", unit, 2, 0, t.e);   // DESIGN: the third value
}

template<class G> void ReportChain(UnitId unit, float step, G&& give) { give("upgrade_chain", unit, 0, 0, step); }

template<class G> void ReportClear(UnitId unit, G&& give) { give("upgrade_clear", unit, 0, 0, 1.0f); }

template<class G> void ReportCommand(UnitId unit, const Upgrade::Answer& a, G&& give) {
	give("allow_answer", unit, ALLOW_UPGRADE, 0, a.allowed ? 1.0f : 0.0f);
	if (a.refusal != Upgrade::Refusal::None) give("upgrade_refuse", unit, 0, 0, TextHash(Upgrade::Reason(a.refusal)));
	if (a.refund) {
		give("upgrade_refund", unit, 0, 0, a.refund->m);
		give("upgrade_refund", unit, 1, 0, a.refund->e);
		give("upgrade_refund", unit, 2, 0, static_cast<float>(a.refund->team));   // DESIGN: the third value
	}
}

// id: the army; resource: 0 mass, 1 energy
template<class G> void ReportUpgradeStore(int team, int resource, float value, G&& give) {
	give("upgrade_store", team, resource, 0, value);
}

template<class G> void ReportVisit(UnitId unit, bool kept, G&& give) {
	give("upgrade_visit", unit, 0, 0, kept ? 1.0f : 0.0f);
}

template<class G>
void ReportAssist(UnitId unit, std::span<const UnitId> builders, const Upgrade::Task* t, G&& give) {
	for (size_t i = 0; i < builders.size(); ++i)
		give("upgrade_assist", unit, static_cast<int>(i), 0, static_cast<float>(builders[i]));
	give("upgrade_assist_count", unit, 0, 0, static_cast<float>(builders.size()));
	if (t == nullptr || t->guardSteps == 0) return;
	give("upgrade_frames", unit, 0, 0, static_cast<float>(t->assistSteps));
	give("upgrade_frames", unit, 1, 0, static_cast<float>(t->guardSteps));
	give("upgrade_frames", unit, 2, 0, t->maxAssistDist);   // DESIGN: the third value
}

template<class G> void ReportCost(UnitId unit, const Upgrade::Cost& c, G&& give) {
	give("upgrade_cost", unit, 0, 0, static_cast<float>(c.team));
	give("upgrade_cost", unit, 1, 0, c.m);
	give("upgrade_cost", unit, 2, 0, c.e);      // DESIGN: the third value
	give("upgrade_cost", unit, 3, 0, c.part);   // DESIGN: the fourth value
}

// 0: the task is gone; 1: it goes on; 2: done
template<class G> void ReportGrant(UnitId unit, const Upgrade::Granted& g, G&& give) {
	give("upgrade_grant", unit, 0, 0, g.live ? (g.done ? 2.0f : 1.0f) : 0.0f);
	if (g.live) give("upgrade_progress", unit, 0, 0, g.task.progress);
}

template<class G> void ReportUpkeep(UnitId unit, float energy, G&& give) { give("upgrade_upkeep", unit, 0, 0, energy); }

template<class G> void ReportTasks(size_t count, G&& give) {
	give("upgrade_tasks", 0, 0, 0, static_cast<float>(count));
}

// ---- cancel and decay
// id: the factory; the unit its order took, -1: none
template<class G> void ReportMark(UnitId factory, UnitId item, G&& give) {
	give("cancel_mark", factory, 0, 0, static_cast<float>(item));
}

template<class G> void ReportConfirm(UnitId unit, Cancel::Outcome outcome, G&& give) {
	give("cancel_confirm", unit, 0, 0, static_cast<float>(static_cast<int>(outcome)));
}

template<class G> void ReportPending(size_t count, G&& give) {
	give("cancel_pending", 0, 0, 0, static_cast<float>(count));
}

template<class G> void ReportDecay(UnitId unit, float health, float build, G&& give) {
	give("decay_progress", unit, 0, 0, build);
	give("decay_health", unit, 0, 0, health);
}

template<class G> void ReportDecayCounts(size_t unfinished, size_t abandoned, G&& give) {
	give("decay_count", 0, 0, 0, static_cast<float>(unfinished));
	give("decay_count", 0, 1, 0, static_cast<float>(abandoned));
}

template<class G> void ReportNoRefund(UnitId unit, bool answer, G&& give) {
	give("no_refund", unit, 0, 0, answer ? 1.0f : 0.0f);
}

template<class G> void ReportSite(UnitId unit, bool answer, G&& give) {
	give("cancel_site", unit, 0, 0, answer ? 1.0f : 0.0f);
}

template<class G> void ReportUnitRefund(UnitId unit, const Cancel::UnitRefund& r, G&& give) {
	give("refund_unit", unit, 0, 0, r.answer ? 1.0f : 0.0f);
	if (!r.pays) return;
	give("refund_cost", unit, 0, 0, r.m);
	give("refund_cost", unit, 1, 0, r.e);
}

// id: the army; resource: 0 mass, 1 energy
template<class G> void ReportRefundStore(int team, int resource, float value, G&& give) {
	give("refund_store", team, resource, 0, value);
}

template<class G> void ReportRefunded(int team, const Cancel::Refunded& total, G&& give) {
	give("refunded", team, 0, 0, total.m);
	give("refunded", team, 1, 0, total.e);
}

} // namespace KT1::Core::EconomyRules

#endif
