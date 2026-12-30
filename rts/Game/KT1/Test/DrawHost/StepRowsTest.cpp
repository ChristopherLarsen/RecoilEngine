/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: StepRows<T> against a Snapshot<T> that gets every step at once.
// Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only DRAWHOST-ROWS

#include "../KT1Test.h"

#include <cstdint>
#include <vector>

#include "Game/KT1/Host/Snapshot.h"
#include "Game/KT1/Host/StepRows.h"

using namespace KT1;

namespace {

constexpr int UNITS = 40;

struct Lcg {
	uint32_t s;
	int Below(int n) { s = s * 1664525u + 1013904223u; return static_cast<int>((s >> 8) % static_cast<uint32_t>(n)); }
};

bool SameValue(const int* a, const int* b) { return (a == nullptr) == (b == nullptr) && (a == nullptr || *a == *b); }

bool Same(const Snapshot<int>& a, const Snapshot<int>& b) {
	if (a.Ready() != b.Ready() || a.HasPrevious() != b.HasPrevious() || a.Ids() != b.Ids()) return false;
	if (a.Ready() && a.Step() != b.Step()) return false;
	if (a.HasPrevious() && a.PrevStep() != b.PrevStep()) return false;
	for (int id = 0; id < UNITS; ++id) {
		if (!SameValue(a.Current(id), b.Current(id)) || !SameValue(a.Previous(id), b.Previous(id))) return false;
		const uint32_t *x = a.CurrentSerial(id), *y = b.CurrentSerial(id);
		if ((x == nullptr) != (y == nullptr) || (x != nullptr && *x != *y)) return false;
	}
	return true;
}

} // namespace

KT1_CASE("DRAWHOST-ROWS-SAME", "a reader sees the same after one, two or many steps, by place or added, with ids reused") {
	Snapshot<int> direct, late;
	direct.Init(UNITS);
	late.Init(UNITS);
	StepRows<int> rows;
	rows.Init(UNITS);
	Lcg rnd{20261230u};
	std::vector<uint32_t> serial(UNITS, 0u);
	std::vector<uint8_t> alive(UNITS, 0);
	int bad = 0, reads = 0;
	for (int step = 1; step <= 3000; ++step) {
		for (int k = 0; k < 6; ++k) {     // units come and go, some within one step
			const int id = rnd.Below(UNITS);
			alive[id] = !alive[id];
			if (alive[id]) ++serial[id];
		}
		direct.Begin(step);
		const bool byPlace = rnd.Below(2) == 0;
		auto& out = rows.Open(step, byPlace ? UNITS : 0);
		for (int id = 0; id < UNITS; ++id) {
			const int value = step * UNITS + id;
			if (byPlace) out[id].id = -1;
			if (!alive[id]) continue;
			direct.Put(id, serial[id], value);
			if (byPlace) out[id] = {id, serial[id], value};
			else rows.Add(id, serial[id], value);
		}
		direct.Commit();
		if (rnd.Below(3) != 0) continue;     // the next step runs before a picture
		rows.Settle(late);
		++reads;
		bad += !Same(direct, late);
		rows.Settle(late);                   // a second reader of the same picture changes nothing
		bad += !Same(direct, late);
	}
	KT1_CHECK_EQ(bad, 0);
	KT1_CHECK(reads > 800);
}

KT1_CASE("DRAWHOST-ROWS-SWITCH", "steps put at once and steps left as rows mix, when the rows are settled before the change") {
	Snapshot<int> direct, late;
	direct.Init(UNITS);
	late.Init(UNITS);
	StepRows<int> rows;
	rows.Init(0);
	int bad = 0;
	for (int step = 1; step <= 60; ++step) {
		direct.Begin(step); direct.Put(step % UNITS, 1, step); direct.Put(0, 1, -step); direct.Commit();
		if ((step / 7) % 2 == 0) {
			if (rows.Held()) rows.Settle(late);
			late.Begin(step); late.Put(step % UNITS, 1, step); late.Put(0, 1, -step); late.Commit();
			bad += !Same(direct, late);
		} else {
			rows.Open(step, 0);
			rows.Add(step % UNITS, 1, step);
			rows.Add(0, 1, -step);
		}
	}
	rows.Settle(late);
	bad += !Same(direct, late);
	KT1_CHECK_EQ(bad, 0);
}

KT1_CASE("DRAWHOST-ROWS-BOARD", "the board has the rows put before it answers, and forgets the owner on Clear") {
	static Snapshot<int> shown;
	static StepRows<int> rows;
	shown.Init(UNITS);
	rows.Init(0);
	SnapshotBoard& board = SnapshotBoard::Get();
	board.Clear();
	board.Publish(shown);
	board.SetSettle([](void*) { rows.Settle(shown); }, &shown);
	rows.Open(5, 0);
	rows.Add(3, 1, 33);
	KT1_CHECK(shown.Current(3) == nullptr);
	const Snapshot<int>* read = board.Find<int>();
	KT1_CHECK(read != nullptr && read->Step() == 5 && read->Current(3) != nullptr && *read->Current(3) == 33);
	board.DropSettle(&rows);                 // another owner: nothing happens
	rows.Open(6, 0);
	KT1_CHECK(board.Find<int>()->Step() == 6);
	board.DropSettle(&shown);
	rows.Open(7, 0);
	KT1_CHECK(board.Find<int>()->Step() == 6);
	board.Clear();
	KT1_CHECK(board.Find<int>() == nullptr);
}
