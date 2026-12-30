/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: which places of model pieces are uploaded (Core/DrawHost/UploadMarks.h). The store here follows
// StablePosAllocator and TransformsMemStorage: objects take a run of slots, a gap is used again, a freed run is zeroed and
// marked, the store shrinks when its end is freed, and a mark lasts for one upload into each of the buffers in turn.

#include "../KT1Test.h"

#include <algorithm>
#include <array>
#include <map>
#include <random>
#include <vector>

#include "Game/KT1/Core/DrawHost/UploadMarks.h"

namespace {

constexpr uint8_t BUFFERS = 3;   // as PERSISTENT_MAPPING_BUFFERING

struct Store {
	std::vector<int> held;
	std::vector<uint8_t> marks;
	std::map<size_t, size_t> gaps;   // first -> count
	std::array<std::vector<int>, BUFFERS> card;
	size_t next = 0, shown = 0, sent = 0;
	bool onlyNew = true;

	size_t Allocate(size_t count) {
		size_t first = held.size();
		for (const auto& [at, room]: gaps) {
			if (room < count) continue;
			first = at;
			const size_t left = room - count;
			gaps.erase(at);
			if (left > 0) gaps[first + count] = left;
			break;
		}
		if (first == held.size()) held.resize(first + count, 0);
		KT1::MarkAllocated(marks, first, count, held.size(), BUFFERS, onlyNew);
		return first;
	}
	void Free(size_t first, size_t count) {
		for (size_t i = first; i < first + count; ++i) held[i] = 0, marks[i] = BUFFERS;
		if (first + count == held.size()) {
			held.resize(first);
			marks.resize(first);
		} else {
			gaps[first] = count;
		}
	}
	void Set(size_t i, int v) {
		if (held[i] != v) held[i] = v, marks[i] = BUFFERS;
	}
	void Upload() {
		auto& c = card[next];
		c.resize(std::max(c.size(), held.size()), -1);   // -1: whatever the card's memory held
		for (size_t i = KT1::NextMarked(marks.data(), 0, marks.size()); i < marks.size(); i = KT1::NextMarked(marks.data(), i + 1, marks.size())) {
			c[i] = held[i];
			--marks[i];
			++sent;
		}
		shown = next;
		next = (next + 1) % BUFFERS;
	}
	bool Right() const {
		for (size_t i = 0; i < held.size(); ++i)
			if (card[shown][i] != held[i]) return false;
		return true;
	}
};

} // namespace

KT1_CASE("DRAWHOST-MARKS-NEXT", "the next marked slot is found at every place and length, past any run of unmarked ones") {
	bool right = true;
	for (size_t size = 0; size <= 40; ++size) {
		for (size_t set = 0; set <= size; ++set) {   // set == size: none marked
			std::vector<uint8_t> marks(size, 0);
			if (set < size) marks[set] = 1;
			for (size_t at = 0; at <= size; ++at)
				right &= KT1::NextMarked(marks.data(), at, size) == (at <= set ? set : size);
		}
	}
	KT1_CHECK(right);
}

KT1_CASE("DRAWHOST-MARKS-NEW", "a new object marks its own slots only; with the switch off all are marked") {
	std::vector<uint8_t> marks(6, 0);
	KT1::MarkAllocated(marks, 6, 2, 8, 3, true);     // at the end
	KT1_CHECK((marks == std::vector<uint8_t>{0, 0, 0, 0, 0, 0, 3, 3}));
	marks[6] = marks[7] = 1;
	KT1::MarkAllocated(marks, 2, 3, 8, 3, true);     // in a gap: older marks stay
	KT1_CHECK((marks == std::vector<uint8_t>{0, 0, 3, 3, 3, 0, 1, 1}));
	KT1::MarkAllocated(marks, ~size_t(0), 0, 8, 3, true);   // a refused allocation of nothing
	KT1_CHECK((marks == std::vector<uint8_t>{0, 0, 3, 3, 3, 0, 1, 1}));
	KT1::MarkAllocated(marks, 2, 3, 8, 3, false);
	KT1_CHECK((marks == std::vector<uint8_t>(8, 3)));
	std::vector<uint8_t> longer(20, 0);              // the engine's list starts longer than its store
	KT1::MarkAllocated(longer, 0, 4, 4, 3, true);
	KT1_CHECK((longer == std::vector<uint8_t>(4, 3)));
}

KT1_CASE("DRAWHOST-MARKS-FIGHT", "births, deaths, reused gaps and moves: the card shows every slot right each picture, for a fraction of the uploads") {
	std::array<size_t, 2> sent{};
	for (const bool onlyNew: {true, false}) {
		Store s;
		s.onlyNew = onlyNew;
		std::mt19937 dice(7);
		std::vector<std::pair<size_t, size_t>> objects;
		const auto birth = [&] {
			const size_t count = 2 + dice() % 30;
			const size_t first = s.Allocate(count);
			objects.emplace_back(first, count);
			for (size_t i = 0; i < count; ++i) s.Set(first + i, static_cast<int>(1 + dice() % 1000));
		};
		for (int i = 0; i < 500; ++i) birth();
		bool right = true;
		for (int picture = 0; picture < 600; ++picture) {
			if (dice() % 2 == 0) birth();
			if (dice() % 2 == 0) {
				const size_t gone = dice() % objects.size();
				s.Free(objects[gone].first, objects[gone].second);
				objects.erase(objects.begin() + static_cast<std::ptrdiff_t>(gone));
			}
			for (int i = 0; i < 20; ++i) {
				const auto& [first, count] = objects[dice() % objects.size()];
				s.Set(first + dice() % count, static_cast<int>(1 + dice() % 1000));
			}
			s.Upload();
			right &= s.Right();
		}
		KT1_CHECK(right);
		sent[onlyNew ? 0 : 1] = s.sent;
	}
	KT1_CHECK(sent[0] * 10 < sent[1]);
}
