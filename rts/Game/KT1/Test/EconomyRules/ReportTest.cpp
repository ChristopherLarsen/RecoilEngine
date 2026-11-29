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

KT1_CASE("ECOR-REPORT-HASH", "the text hash stays below its modulus and differs with the text") {
	KT1_CHECK(TextHash("") == 0);
	KT1_CHECK(TextHash("a") == 97);
	KT1_CHECK(TextHash("Unit cap reached") != TextHash("Unit cap reacheD"));
	const std::string longText(500, '\xff');
	KT1_CHECK(TextHash(longText) >= 0 && TextHash(longText) < static_cast<float>(HASH_MODULUS));
}
