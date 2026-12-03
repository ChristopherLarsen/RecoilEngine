/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rule MatchStart (mch_start, game_spawn, mch_logic): by hand from the Lua.
#include <algorithm>

#include "Game/KT1/Core/MatchStart/StartLayout.h"
#include "Game/KT1/Core/MatchStart/StartState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace MS = KT1::Core::MatchStart;
namespace Registry = KT1::Core::Registry;

namespace {
MS::Spec Four(const char* mode, const char* pattern) {
	MS::Spec s;
	s.mode = mode;
	s.autoTeam = pattern;
	s.points = {{0, 0}, {100, 0}, {0, 100}, {100, 100}};
	s.armies.resize(4);
	s.centreX = s.centreZ = 50;
	s.seed = 7;
	return s;
}
bool Everyone(const MS::Layout& l) {
	std::vector<int32_t> p = l.pointOf;
	std::sort(p.begin(), p.end());
	return p == std::vector<int32_t>{1, 2, 3, 4};
}
}

KT1_CASE("MATCHSTART-FIXED", "MCH-005 R1, R6: the slot's own point; the teams by the pattern") {
	const MS::Layout l = MS::Assign(Four("fixed", "top_bottom"));
	KT1_CHECK((l.pointOf == std::vector<int32_t>{1, 2, 3, 4}));
	KT1_CHECK((l.team == std::vector<int32_t>{1, 1, 2, 2}));
	KT1_CHECK((MS::Assign(Four("fixed", "left_right")).team == std::vector<int32_t>{1, 2, 1, 2}));
	KT1_CHECK((MS::Assign(Four("fixed", "odd_even")).team == std::vector<int32_t>{1, 2, 1, 2}));
	KT1_CHECK((MS::Assign(Four("fixed", "none")).team == std::vector<int32_t>{0, 0, 0, 0}));
}
KT1_CASE("MATCHSTART-RANDOM", "R2, R8: a permutation, the same for a seed") {
	const MS::Layout l = MS::Assign(Four("random", "none"));
	KT1_CHECK(Everyone(l) && l.pointOf == MS::Assign(Four("random", "none")).pointOf);
}
KT1_CASE("MATCHSTART-BALANCED", "R3: the ratings' sums differ least; everyone has a point") {
	MS::Spec s = Four("balanced", "none");
	const float r[4] = {400, 300, 200, 100};
	for (size_t i = 0; i < 4; ++i) s.armies[i] = {true, r[i]};
	const MS::Layout l = MS::Assign(s);
	KT1_CHECK(Everyone(l) && l.team[0] == l.team[3] && l.team[1] == l.team[2] && l.team[0] != l.team[1]);
	s.autoTeam = "top_bottom";
	const MS::Layout p = MS::Assign(s);
	KT1_CHECK(Everyone(p));
	for (size_t i = 0; i < 4; ++i) KT1_CHECK((p.team[i] == 1) == (p.pointOf[i] <= 2));
	s.mode = "balanced_flex";
	s.autoTeam = "odd_even";
	s.flexTolerance = 1;
	const MS::Layout f = MS::Assign(s);
	KT1_CHECK(Everyone(f) && f.team[0] == 1 && f.team[1] == 2);
}
KT1_CASE("MATCHSTART-LINE", "R6: a point on the line joins the smaller team, then the lowest slot's") {
	KT1_CHECK((MS::AutoTeams("left_right", {{5, 0}, {10, 0}, {2, 0}}, 10, 0) == std::vector<int32_t>{1, 2, 1}));
	KT1_CHECK((MS::AutoTeams("left_right", {{10, 0}, {10, 0}}, 10, 0) == std::vector<int32_t>{1, 2}));
}
KT1_CASE("MATCHSTART-SAVE", "the saved state comes back") {
	MS::State s, t;
	s.positions[2] = {1, 2, 3};
	s.protectSteps = 90;
	s.begun = true;
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	KT1_CHECK(b.Ok() && t.positions[2].z == 3 && t.protectSteps == 90 && t.begun);
}
