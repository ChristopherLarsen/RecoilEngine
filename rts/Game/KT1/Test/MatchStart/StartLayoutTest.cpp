/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rule MatchStart (mch_start, game_spawn, mch_logic): by hand from the Lua.
#include <algorithm>
#include <string>

#include "Game/KT1/Core/MatchStart/StartLayout.h"
#include "Game/KT1/Core/MatchStart/StartState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Rules/MatchStart/NoRush.h"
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
KT1_CASE("MATCHSTART-SEED", "01-036/046: final start coordinates use the same shuffle as the preview") {
	MS::LayoutSeed seed;
	int draws = 0;
	const auto draw = [&] { return static_cast<float>(++draws); };
	KT1_CHECK(seed.For("fixed", std::nullopt, draw) == 1 && draws == 0);
	KT1_CHECK(seed.For("random", 0.0f, draw) == 0 && draws == 0);
	auto s = Four("random", "none");
	s.seed = seed.For(s.mode, std::nullopt, draw);
	const auto preview = MS::Assign(s);
	s.points[0] = {20, 20};
	s.seed = seed.For(s.mode, std::nullopt, draw);
	KT1_CHECK(draws == 1 && MS::Assign(s).pointOf == preview.pointOf);
	MS::LayoutSeed nextMatch;
	KT1_CHECK(nextMatch.For("random", std::nullopt, draw) == 2 && draws == 2);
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
KT1_CASE("MATCHSTART-RESERVED", "selected markers use their actual map indices and free armies never take a reserved spot") {
	auto s = Four("fixed", "none");
	s.armies.resize(2);
	s.preferred = {4, 1};
	KT1_CHECK((MS::Assign(s).pointOf == std::vector<int32_t>{4, 1}));
	s.preferred = {0, 1};
	KT1_CHECK((MS::Assign(s).pointOf == std::vector<int32_t>{2, 1}));
	s.preferred = {4, 4};
	KT1_CHECK((MS::Assign(s).pointOf == std::vector<int32_t>{4, 1}));
	s.preferred = {9, 0};
	KT1_CHECK((MS::Assign(s).pointOf == std::vector<int32_t>{1, 2}));
}

KT1_CASE("MATCHSTART-GROUPS", "random and balanced positional starts retain the selected lobby sides") {
	auto s = Four("random", "top_bottom");
	s.alliances = {0, 1, 0, 1};
	s.preferred = {2, 3, 1, 4};
	for (const char* mode : {"random", "balanced", "balanced_flex"}) {
		s.mode = mode;
		const auto l = MS::Assign(s);
		KT1_CHECK(Everyone(l));
		for (size_t i = 0; i < l.pointOf.size(); ++i) KT1_CHECK((l.pointOf[i] <= 2) == (s.alliances[i] == 0));
	}
}

KT1_CASE("MATCHSTART-MIRRORED", "opposing ranks share one shuffle even when marker and army numbers interleave") {
	auto s = Four("balanced_mirrored", "left_right");
	s.alliances = {0, 1, 0, 1};
	s.preferred = {1, 4, 3, 2};
	const auto l = MS::Assign(s);
	KT1_CHECK(Everyone(l) && l.pointOf == MS::Assign(s).pointOf);
	for (size_t i = 0; i < l.pointOf.size(); i += 2) {
		const auto& a = s.points.at(l.pointOf[i] - 1);
		const auto& b = s.points.at(l.pointOf[i + 1] - 1);
		KT1_CHECK(a.x < s.centreX && a.x + b.x == 2 * s.centreX && a.z + b.z == 2 * s.centreZ);
	}
	s.preferred = {2, 1, 4, 3};
	const auto right = MS::Assign(s);
	KT1_CHECK(s.points.at(right.pointOf[0] - 1).x > s.centreX);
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
KT1_CASE("MATCHSTART-NORUSH-MAP", "DS-000263: a map's own no-rush radius and start offsets come from the map list") {
	KT1::Data::Node root;
	std::string error;
	const std::string plain = R"({"name":"Plain 1"})";
	const std::string moved = R"({"name":"Offset 1","noRushRadius":560,"noRushOffsets":[[120,320],[-80,-320]]})";
	const std::string large = R"({"name":"Wide 1","noRushRadius":1480})";
	KT1_CHECK(KT1::Data::ReadObject("{\"list\":[" + plain + "," + moved + "," + large + "]}", root, error));
	const KT1::Data::Node* list = root.Find("list");
	KT1_CHECK(list != nullptr);
	if (list == nullptr) return;
	const auto offset = KT1::NoRush::Listed(*list, "Offset 1");
	KT1_CHECK(offset.radius == 560 && offset.offsets.size() == 2);
	const MS::Place start{1000, 7, 2000};
	const auto first = KT1::NoRush::Centre(start, offset.offsets, 1), second = KT1::NoRush::Centre(start, offset.offsets, 2);
	KT1_CHECK(first.x == 1120 && first.z == 2320 && second.x == 920 && second.z == 1680);
	// no point, or one the map gives no offset: the start itself
	for (const int32_t point : {0, 3}) {
		const auto at = KT1::NoRush::Centre(start, offset.offsets, point);
		KT1_CHECK(at.x == start.x && at.z == start.z);
	}
	const auto wide = KT1::NoRush::Listed(*list, "Wide 1");
	KT1_CHECK(wide.radius == 1480 && wide.offsets.empty());
	// 0: the caller keeps the match values' radius
	KT1_CHECK(KT1::NoRush::Listed(*list, "Plain 1").radius == 0 && KT1::NoRush::Listed(*list, "Unknown 1").radius == 0);
}
