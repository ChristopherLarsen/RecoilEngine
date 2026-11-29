/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: the values the check compares and the trace records, defined once. No engine include.
//
// give(column, id, index, count, value): the keys of Host/CheckColumns.h, and of the Lua twins'
// Spring.KT1.Check.Answer("EconomyRules", column, id, index, count, value) (LuaRules/kt1/economyrules.lua).
// The family's columns (EconomyRulesColumns.h) this step writes: adjacency, tech_frozen, build_reason, deploy_state and
// allow_answer. The others are the rest of what the Lua decides and gives the engine. id: the unit.
#ifndef KT1_CORE_ECONOMY_RULES_REPORT_H
#define KT1_CORE_ECONOMY_RULES_REPORT_H

#include <string>

#include "Adjacency.h"
#include "Reasons.h"
#include "T36.h"

namespace KT1::Core::EconomyRules {

constexpr int ALLOW_CREATION = 1;   // DESIGN: allow_answer's index of AllowUnitCreation (tech)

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

} // namespace KT1::Core::EconomyRules

#endif
