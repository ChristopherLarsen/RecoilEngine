/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Intended differences (Core/SimHost/CheckExpected.h): the same list in the check's pairing and in a trace replay.

#include "../KT1Test.h"

#include "Game/KT1/Core/SimHost/CheckPairs.h"
#include "Game/KT1/Core/Trace/TraceReplay.h"

#include <string>
#include <vector>

using namespace KT1::Core::SimHost;
namespace Trace = KT1::Core::Trace;

namespace {
	// "the Lua says 0 where Core says 1", and "the Lua answers for unit 9, Core never does"
	void Rules(Expected& list) {
		list.Add("w", "rounds down", [](const Difference& d) {
			return d.Has(d.native) && d.Has(d.lua) && d.native[0] == 1.0f && d.lua[0] == 0.0f;
		});
		list.Add("w", "Lua only for 9", [](const Difference& d) { return !d.Has(d.native) && d.id[0] == 9; });
		list.Add("other", "never met", [](const Difference&) { return true; });
	}

	std::string All(const Expected& list) {
		std::string out;
		list.Lines("S", [&](const std::string& line) { out += line + ";"; });
		return out;
	}

	const char* const LINES = "S expected w n=1 reason: rounds down;S expected w n=1 reason: Lua only for 9;"
		"S expected other n=0 reason: never met;";
}

KT1_CASE("CHECK-EXPECTED", "an intended difference is compared, counted by its rule and not in diffs; any other still counts") {
	Expected list;
	Rules(list);
	CheckTally tally;
	CheckPairs pairs{tally};
	pairs.Excuses([&](const CheckKey& k, const CheckValue* native, const CheckValue& lua) {
		Difference d;
		d.column = k.what;
		d.id = k.id;
		if (native != nullptr) d.native = {native->v.data(), static_cast<size_t>(native->count)};
		d.lua = {lua.v.data(), static_cast<size_t>(lua.count)};
		return list.Take(d);
	});
	int described = 0;
	const auto say = [&](const CheckKey&, const CheckValue*, const CheckValue&) { ++described; };
	const auto give = [&](bool native, int id, float v) {
		CheckValue value;
		value.v[0] = v;
		if (native) pairs.Native(CheckKey{"S", "w", {id, 0, 0}}, value, say);
		else pairs.Lua(CheckKey{"S", "w", {id, 0, 0}}, value, say);
	};
	give(true, 1, 1.0f);
	give(false, 1, 0.0f);     // intended
	give(true, 2, 0.0f);
	give(false, 2, 1.0f);     // the other way round: not intended
	give(false, 9, 5.0f);     // Lua only, intended
	give(false, 8, 5.0f);     // Lua only
	pairs.CloseStep(say);
	std::string total;
	tally.Totals([&](const std::string& s) { total += s; });
	KT1_CHECK_EQ(total, std::string("[KT1CHECK] S total n=4 diffs=2 unmatched=0 writes_skipped=0 cumulative"));
	KT1_CHECK_EQ(described, 2);
	KT1_CHECK_EQ(All(list), std::string(LINES));
}

KT1_CASE("CHECK-UNANSWERED", "every native answer the Lua never gave is handed on, at a call's end and at the step's") {
	CheckTally tally;
	CheckPairs pairs{tally};
	std::string heard;
	pairs.OnUnanswered([&](const CheckKey& k, const CheckValue&) { heard += std::to_string(k.id[0]) + ";"; });
	const auto say = [](const CheckKey&, const CheckValue*, const CheckValue&) {};
	CheckValue v;
	const size_t mark = pairs.Mark();
	pairs.Native(CheckKey{"S", "a", {1, 0, 0}}, v, say);
	pairs.CloseScope(mark);
	pairs.Native(CheckKey{"S", "t", {2, 0, 0}}, v, say);
	pairs.Native(CheckKey{"S", "t", {3, 0, 0}}, v, say);
	pairs.Lua(CheckKey{"S", "t", {3, 0, 0}}, v, say);
	pairs.CloseStep(say);
	KT1_CHECK_EQ(heard, std::string("1;2;"));
	std::string total;
	tally.Totals([&](const std::string& s) { total += s; });
	KT1_CHECK_EQ(total, std::string("[KT1CHECK] S total n=1 diffs=0 unmatched=2 writes_skipped=0 cumulative"));
}

KT1_CASE("TRACE-EXPECTED", "a replay counts intended differences apart, and a clean replay may have them") {
	Trace::Writer w;
	w.Begin({"S", "e", "s", 30});
	w.Output("w", 0, 1, {1, 0, 0}, {{0.0f}});
	w.Output("w", 0, 1, {9, 0, 0}, {{5.0f}});
	w.End();
	struct Replayed : Trace::ReplaySystem {
		void Input(std::string_view, Trace::ByteReader&, int32_t) override {}
		void EndStep(int32_t, Trace::Outputs& out) override { out.Give("w", {1, 0, 0}, {{1.0f}}); }
		void Expect(Expected& list) override { Rules(list); }
	} replay;
	const Trace::ReplayResult r = Trace::Replay(w.Pending(), replay);
	KT1_CHECK(r.Clean());
	KT1_CHECK_EQ(r.expected, static_cast<uint64_t>(2));
	KT1_CHECK_EQ(r.differences, static_cast<uint64_t>(0));
	std::string lines;
	for (const std::string& s : r.expectedLines) lines += s + ";";
	KT1_CHECK_EQ(lines, std::string(LINES));
	struct Strict : Replayed { void Expect(Expected&) override {} } strict;
	KT1_CHECK_EQ(Trace::Replay(w.Pending(), strict).differences, static_cast<uint64_t>(2));
}
