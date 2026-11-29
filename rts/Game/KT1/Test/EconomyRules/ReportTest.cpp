/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, engine-free: every report's keys and values, as the Lua stubs answer them, and the text hash.

#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace KT1::Core::EconomyRules;

struct Said {
	std::vector<std::string> rows;
	auto Give() {
		return [this](const char* column, int id, int index, int count, float value) {
			char text[32];
			std::snprintf(text, sizeof(text), "%g", static_cast<double>(value));   // KT1 lint: allow double printf's argument
			rows.push_back(std::string(column) + " " + std::to_string(id) + " " + std::to_string(index) + " " +
				std::to_string(count) + "=" + text);
		};
	}
	bool Take(const std::vector<std::string>& want) {
		const bool same = rows == want;
		rows.clear();
		return same;
	}
};

} // namespace

KT1_CASE("ECOR-REPORT-UNITS", "a scout, a hold, a deploy write and a factory's exit leg") {
	Said s;
	ReportScout({7, true, 1.5f, -1}, s.Give());
	KT1_CHECK(s.Take({"deploy_state 7 0 0=1", "scout_still 7 0 0=1.5"}));
	ReportScout({7, false, 0, 40}, s.Give());
	KT1_CHECK(s.Take({"deploy_state 7 0 0=0", "scout_still 7 0 0=0", "pack_until 7 0 0=40"}));
	ReportHold(7, true, s.Give());
	ReportHold(7, false, s.Give());
	KT1_CHECK(s.Take({"move_ctrl 7 1 0=1", "move_ctrl 7 0 0=1"}));
	ReportDeployed(7, true, s.Give());
	KT1_CHECK(s.Take({"deploy_param 7 0 0=1"}));
	T36::Leg leg;
	leg.to = {11, 13};
	leg.facing = 2;
	ReportLeg(7, leg, 12, s.Give());
	KT1_CHECK(s.Take({"exit_move 7 0 0=11", "exit_move 7 1 0=12", "exit_move 7 2 0=13"}));
	leg.turn = true;
	ReportLeg(7, leg, 12, s.Give());
	KT1_CHECK(s.Take({"exit_face 7 0 0=2", "exit_move 7 0 0=11", "exit_move 7 1 0=12", "exit_move 7 2 0=13"}));
}

KT1_CASE("ECOR-REPORT-RULES", "tech, adjacency and build reasons") {
	Said s;
	ReportFrozen(8, true, s.Give());
	ReportBest(8, 3, s.Give());
	ReportCreationAnswer(8, false, s.Give());
	KT1_CHECK(s.Take({"tech_frozen 8 0 0=1", "tech_best 8 0 0=3", "allow_answer 8 1 0=0"}));
	ReportFactors(9, {1.25f, 1.5f, 0.75f}, s.Give());
	KT1_CHECK(s.Take({"adjacency 9 0 0=1.25", "adjacency 9 1 0=1.5", "adjacency 9 2 0=0.75"}));
	ReportLooked(9, std::nullopt, s.Give());
	ReportLooked(9, 2.0f, s.Give());
	KT1_CHECK(s.Take({"needs_tier 9 0 0=0", "needs_tier 9 0 0=2"}));
	ReportEdit(9, 40, Reasons::Reason::Cap, "ab", s.Give());
	// the hash of "ab": 97 * 31 + 98 = 3105
	KT1_CHECK(s.Take({"build_reason 9 40 0=3", "reason_text 9 40 0=3105"}));
}

KT1_CASE("ECOR-REPORT-UPGRADE", "every upgrade report under the Lua stub's keys") {
	Said s;
	ReportButton(7, 41, "ab", s.Give());
	ReportUpgradeParam(7, PARAM_SUSPENDED, 1, s.Give());
	Upgrade::Task t;
	t.kind = Upgrade::Kind::Enhance;
	t.work = 8;
	ReportStarted(7, t, s.Give());
	t.target = 5;
	t.m = 2;
	t.e = 3;
	ReportStarted(7, t, s.Give());
	ReportChain(7, 9, s.Give());
	KT1_CHECK(s.Take({"upgrade_desc 7 41 0=3105", "upgrade_param 7 3 0=1", "upgrade_target 7 0 0=0",
		"upgrade_start 7 0 0=8", "upgrade_start 7 1 0=0", "upgrade_start 7 2 0=0", "upgrade_target 7 0 0=5",
		"upgrade_start 7 0 0=8", "upgrade_start 7 1 0=2", "upgrade_start 7 2 0=3", "upgrade_chain 7 0 0=9"}));
	Upgrade::Answer a;
	ReportCommand(7, a, s.Give());
	a.allowed = false;
	a.refusal = Upgrade::Refusal::PauseIdle;
	ReportCommand(7, a, s.Give());
	a.refusal = Upgrade::Refusal::None;
	a.refund = Upgrade::Refund{7, 4, 20, 40};
	ReportCommand(7, a, s.Give());
	// the hash of "pause_idle", by the same sum as above
	KT1_CHECK(s.Take({"allow_answer 7 2 0=1", "allow_answer 7 2 0=0",
		"upgrade_refuse 7 0 0=" + std::to_string(static_cast<int>(TextHash("pause_idle"))), "allow_answer 7 2 0=0",
		"upgrade_refund 7 0 0=20", "upgrade_refund 7 1 0=40", "upgrade_refund 7 2 0=4"}));
	ReportUpgradeStore(4, 1, 6, s.Give());
	ReportVisit(7, false, s.Give());
	const UnitId builders[] = {11, 13};
	ReportAssist(7, builders, nullptr, s.Give());
	ReportAssist(7, {}, &t, s.Give());                      // no guard seen yet: no readouts
	t.assistSteps = 1;
	t.guardSteps = 2;
	t.maxAssistDist = 3.5f;
	ReportAssist(7, {}, &t, s.Give());
	KT1_CHECK(s.Take({"upgrade_store 4 1 0=6", "upgrade_visit 7 0 0=0", "upgrade_assist 7 0 0=11",
		"upgrade_assist 7 1 0=13", "upgrade_assist_count 7 0 0=2", "upgrade_assist_count 7 0 0=0",
		"upgrade_assist_count 7 0 0=0", "upgrade_frames 7 0 0=1", "upgrade_frames 7 1 0=2", "upgrade_frames 7 2 0=3.5"}));
	ReportCost(7, {1, 4, 5, 6, 0.5f}, s.Give());
	Upgrade::Granted g;
	ReportGrant(7, g, s.Give());
	g.live = true;
	g.task.progress = 0.25f;
	ReportGrant(7, g, s.Give());
	g.done = true;
	g.task.progress = 1;
	ReportGrant(7, g, s.Give());
	ReportUpkeep(7, 3, s.Give());
	ReportTasks(2, s.Give());
	KT1_CHECK(s.Take({"upgrade_cost 7 0 0=4", "upgrade_cost 7 1 0=5", "upgrade_cost 7 2 0=6", "upgrade_cost 7 3 0=0.5",
		"upgrade_grant 7 0 0=0", "upgrade_grant 7 0 0=1", "upgrade_progress 7 0 0=0.25", "upgrade_grant 7 0 0=2",
		"upgrade_progress 7 0 0=1", "upgrade_upkeep 7 0 0=3", "upgrade_tasks 0 0 0=2"}));
}

KT1_CASE("ECOR-REPORT-CANCEL", "every cancel and decay report under the Lua stub's keys") {
	Said s;
	ReportMark(7, NONE, s.Give());
	ReportMark(7, 9, s.Give());
	ReportConfirm(9, Cancel::Outcome::Gone, s.Give());
	ReportConfirm(9, Cancel::Outcome::Destroyed, s.Give());
	ReportConfirm(9, Cancel::Outcome::Kept, s.Give());
	ReportPending(2, s.Give());
	KT1_CHECK(s.Take({"cancel_mark 7 0 0=-1", "cancel_mark 7 0 0=9", "cancel_confirm 9 0 0=0", "cancel_confirm 9 0 0=1",
		"cancel_confirm 9 0 0=2", "cancel_pending 0 0 0=2"}));
	ReportDecay(7, 45, 0.5f, s.Give());
	ReportDecayCounts(3, 1, s.Give());
	ReportNoRefund(7, true, s.Give());
	ReportSite(7, false, s.Give());
	KT1_CHECK(s.Take({"decay_progress 7 0 0=0.5", "decay_health 7 0 0=45", "decay_count 0 0 0=3", "decay_count 0 1 0=1",
		"no_refund 7 0 0=1", "cancel_site 7 0 0=0"}));
	Cancel::UnitRefund r;
	r.answer = true;
	ReportUnitRefund(7, r, s.Give());
	r.pays = true;
	r.m = 5;
	r.e = 6;
	ReportUnitRefund(7, r, s.Give());
	ReportRefundStore(4, 1, 8, s.Give());
	ReportRefunded(4, {5, 6}, s.Give());
	KT1_CHECK(s.Take({"refund_unit 7 0 0=1", "refund_unit 7 0 0=1", "refund_cost 7 0 0=5", "refund_cost 7 1 0=6",
		"refund_store 4 1 0=8", "refunded 4 0 0=5", "refunded 4 1 0=6"}));
}

KT1_CASE("ECOR-REPORT-HASH", "the text hash stays below its modulus and differs with the text") {
	KT1_CHECK(TextHash("") == 0);
	KT1_CHECK(TextHash("a") == 97);
	KT1_CHECK(TextHash("Unit cap reached") != TextHash("Unit cap reacheD"));
	const std::string longText(500, '\xff');
	KT1_CHECK(TextHash(longText) >= 0 && TextHash(longText) < static_cast<float>(HASH_MODULUS));
}
