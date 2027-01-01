/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/FetchAhead.h, engine-free: the requests come before the unit, in order, and stop at the end.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/FetchAhead.h"
#include "Game/KT1/Core/Move/StepAhead.h"

#include <array>
#include <vector>

using KT1::Core::Move::AheadList;

KT1_CASE("MOVE-FETCH-AHEAD", "each unit after the first few is asked for once in every stage, in order, before the pass comes to it") {
	constexpr int N = 40;
	AheadList list;
	list.Begin(true);
	for (int i = 0; i < N; ++i)
		list.Add(100 - i);
	std::vector<int> stages(101, 0);
	bool ordered = true, inTime = true;
	for (int i = 0; i < N; ++i) {
		const int id = 100 - i;
		inTime = inTime && (i < AheadList::STAGES || stages[id] == AheadList::STAGES);
		list.At(7, [&](int, int) { ordered = false; });   // a unit that was not added
		list.At(id, [&](int stage, int next) {
			ordered = ordered && next < id && next > 100 - N && (id - next < AheadList::STAGES ? stage > 0 : stage == 0);
			ordered = ordered && (i == 0 || stages[next] == stage || next > 100 - AheadList::STAGES);
			stages[next]++;
		});
	}
	list.At(100, [&](int, int) { ordered = false; });   // past the end
	KT1_CHECK(ordered);
	KT1_CHECK(inTime);
}

KT1_CASE("MOVE-FETCH-OFF", "switched off it asks for nothing, and a new pass starts afresh") {
	AheadList list;
	int asked = 0;
	const auto ask = [&](int, int) { asked++; };
	list.Begin(false);
	for (int i = 0; i < 9; ++i) list.Add(i);
	for (int i = 0; i < 9; ++i) list.At(i, ask);
	KT1_CHECK(asked == 0);
	list.Begin(true);
	list.Add(3);
	list.Add(4);
	list.At(3, ask);
	KT1_CHECK(asked == 1);
}

KT1_CASE("MOVE-FETCH-STEP", "asking for a step worked out ahead changes neither the unit nor the note, also for a unit without one") {
	using namespace KT1::Core::Move;
	StepAhead ahead;
	ahead.Begin(4, 1);
	std::vector<uint32_t> unit(64, 7);
	const std::array<StepSpan, 1> spans = {StepSpan{unit.data(), unit.size() * 4}};
	ahead.Take(2, 0, spans, nullptr, [&] { unit[3] = 8; unit[40] = 9; return 5; });
	for (const int id: {-1, 0, 2, 3, 4, 99}) {
		ahead.FetchNote(id);
		ahead.FetchWords(id);
		ahead.FetchPlaces(id);
	}
	KT1_CHECK(unit == std::vector<uint32_t>(64, 7));
	KT1_CHECK(ahead.Holds(2) && !ahead.Holds(0));
	KT1_CHECK(ahead.Give(2) == 5 && unit[3] == 8 && unit[40] == 9);
}
