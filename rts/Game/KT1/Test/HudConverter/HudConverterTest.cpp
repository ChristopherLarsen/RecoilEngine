/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudConverter/Panel.h"
#include "Game/KT1/Test/TestIdent.h"

#include <iterator>
#include <map>
#include <vector>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::HudConverter;

KT1_CASE("HUD-CONVERTER-DEFS", "the converter flag is exact and MFAB requires the original dash boundaries") {
	KT1_CHECK(IsConverter("1", {}));
	KT1_CHECK(IsConverter("true", Is("T2-BLD-MFAB")));
	KT1_CHECK(IsConverter("", Is("T3-BLD-MFAB", Race::Grey)));
	KT1_CHECK(!IsConverter("01", {}));
	KT1_CHECK(!IsConverter("true", Is("T2-BLD-PGEN")));
	KT1_CHECK(!IsConverter("", {}));
}

KT1_CASE("HUD-CONVERTER-TRACK", "converter lifecycle, ascending float sum and source-specific upkeep") {
	Tracker tracker;
	tracker.Add(11, 1, true);
	KT1_CHECK(tracker.BeginTeam(1));
	tracker.Add(30, 1, true);
	tracker.Add(20, 1, true);
	tracker.Add(10, 1, true);
	tracker.Add(40, 1, true); // unfinished
	tracker.Add(41, 1, true); // stale/dead read
	tracker.Add(12, 1, false);
	tracker.Add(13, 2, true);
	tracker.Add(10, 1, true); // idempotent create
	tracker.Taken(20, 1); // original ignores a take that stays on the tracked team

	const std::map<int, Sample> facts{
		{10, {1, true, 2, 1, 1, 1}},
		{20, {1, false, 1, 4, 2, 1}},
		{30, {1, true, 1, 2, 5, 16777216.0f}},
		{40, {0.99f, true, 1000, 1000, 1000, 1000}},
	};
	std::vector<int> read;
	const auto sample = [&](int id) -> std::optional<Sample> {
		read.push_back(id);
		const auto it = facts.find(id);
		return it == facts.end() ? std::nullopt : std::optional<Sample>(it->second);
	};
	const auto out = tracker.Read(sample);
	const int expected[] = {10, 20, 30, 40, 41};
	KT1_CHECK(std::equal(read.begin(), read.end(), std::begin(expected), std::end(expected)));
	KT1_CHECK_EQ(out.active, 2);
	KT1_CHECK_EQ(out.inactive, 1);
	KT1_CHECK_EQ(out.need, 11.0f);
	KT1_CHECK_EQ(out.used, 8.0f);
	KT1_CHECK_EQ(out.made, 16777218.0f);
	KT1_CHECK(out.Visible(false, false) && !out.Visible(true, false) && !out.Visible(false, true));

	tracker.Taken(10, 2);
	tracker.Forget(20);
	KT1_CHECK(!tracker.BeginTeam(1));
	KT1_CHECK_EQ(tracker.Read(sample).active, 1);
	KT1_CHECK_EQ(tracker.Read(sample).inactive, 0);

	KT1_CHECK(tracker.BeginTeam(2));
	KT1_CHECK(!tracker.Read(sample).Any());
	tracker.Add(20, 2, true);
	KT1_CHECK_EQ(tracker.Read(sample).inactive, 1);
	KT1_CHECK(tracker.Read(sample).Visible(false, false));
}
