/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: values uploaded on change only (Core/DrawHost/KeepChange.h). The slots here follow the rules of
// ModelUniformsStorage, FreeListMap and UpdateList: a freed slot is reused last in first out, add and delete reset the slot
// and mark it, and a mark lasts for one upload into each of the buffers in turn.

#include "../KT1Test.h"

#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

#include "Game/KT1/Core/DrawHost/KeepChange.h"

using KT1::KeepChange;

namespace {

constexpr int BUFFERS = 3;   // as PERSISTENT_MAPPING_BUFFERING

struct Values {
	int flag = 0, id = 0, team = 0;
	float health = 0.0f, build = 0.0f;
};
bool Same(const Values& a, const Values& b) { return std::memcmp(&a, &b, sizeof(Values)) == 0; }

struct Slots {
	std::vector<Values> held;
	std::vector<int> marks, freed;
	std::array<std::vector<Values>, BUFFERS> card;
	std::map<int, size_t> of;   // unit -> slot
	int next = 0, shown = 0, uploads = 0;
	bool onlyChanged = true;

	void Mark(size_t i) { marks[i] = BUFFERS; }
	void Add(int unit) {
		size_t i = held.size();
		if (freed.empty()) {
			held.emplace_back();
			marks.push_back(0);
			for (auto& c: card) c.push_back({-1, -1, -1, -1.0f, -1.0f});   // whatever the card's memory held
		} else {
			i = freed.back();
			freed.pop_back();
		}
		held[i] = Values{};
		Mark(i);
		of[unit] = i;
	}
	void Delete(int unit) {
		const size_t i = of.at(unit);
		held[i] = Values{};
		Mark(i);
		freed.push_back(static_cast<int>(i));
		of.erase(unit);
	}
	void Set(int unit, const Values& v) {
		const size_t i = of.at(unit);
		KeepChange(held[i], onlyChanged, [&](Values& next) { next = v; }, [&] { Mark(i); });
	}
	void Upload() {
		bool any = false;
		for (const int m: marks) any |= m > 0;
		if (!any) return;   // the buffer shown last stays
		for (size_t i = 0; i < marks.size(); ++i) {
			if (marks[i] == 0) continue;
			card[next][i] = held[i];
			--marks[i];
			++uploads;
		}
		shown = next;
		next = (next + 1) % BUFFERS;
	}
	const Values& Seen(int unit) const { return card[shown][of.at(unit)]; }
};

} // namespace

KT1_CASE("DRAWHOST-KEEP-CHANGE", "a write is kept and marked only when the bytes differ, always with the switch off") {
	Values v{1, 7, 0, 100.0f, 0.0f};
	int marks = 0;
	const auto mark = [&] { ++marks; };
	KT1_CHECK(!KeepChange(v, true, [](Values& n) { n.team = 0; }, mark) && marks == 0);
	KT1_CHECK(KeepChange(v, true, [](Values& n) { n.team = 3; }, mark) && marks == 1 && v.team == 3);
	KT1_CHECK(KeepChange(v, false, [](Values&) {}, mark) && marks == 2);
	v.health = std::numeric_limits<float>::quiet_NaN();
	KT1_CHECK(!KeepChange(v, true, [](Values&) {}, mark) && marks == 2);
}

KT1_CASE("DRAWHOST-KEEP-EVENTS", "the card shows each frame's values after building, cloak, capture, death and slot reuse") {
	for (const bool onlyChanged: {true, false}) {
		Slots s;
		s.onlyChanged = onlyChanged;
		std::map<int, Values> now;
		const auto frame = [&] {
			for (const auto& [unit, v]: now) s.Set(unit, v);
			s.Upload();
			bool right = true;
			for (const auto& [unit, v]: now) right &= Same(s.Seen(unit), v);
			return right;
		};
		const auto still = [&](int frames) {
			bool right = true;
			for (int i = 0; i < frames; ++i) right &= frame();
			return right;
		};
		const auto born = [&](int unit, const Values& v) { s.Add(unit); now[unit] = v; };
		const auto dies = [&](int unit) { s.Delete(unit); now.erase(unit); };

		born(1, {1, 1, 0, 100.0f, 0.2f});
		born(2, {1, 2, 1, 50.0f, 0.0f});
		KT1_CHECK(still(7));
		now[1].build = 0.6f;                   // under construction, then done
		KT1_CHECK(still(2));
		now[1].build = 0.0f;
		KT1_CHECK(still(7));
		now[2].flag = 2;                       // cloaked for one frame only
		KT1_CHECK(still(1));
		now[2].flag = 1;
		KT1_CHECK(still(7));
		now[2].team = 0;                       // captured
		KT1_CHECK(still(7));
		const size_t slot = s.of.at(2);
		dies(2);                               // its slot goes to a unit of the same frame
		born(3, {1, 3, 1, 50.0f, 0.0f});
		KT1_CHECK(s.of.at(3) == slot && still(7));
		dies(3);                               // created and deleted before any upload, then the slot is used again
		born(4, {1, 4, 0, 9.0f, 0.5f});
		s.Set(4, now[4]);
		dies(4);
		born(5, {0, 0, 0, 0.0f, 0.0f});        // the same bytes as an empty slot: must not show unit 3 or 4
		KT1_CHECK(s.of.at(5) == slot && still(7));
		dies(5);
		born(6, {1, 3, 1, 50.0f, 0.0f});       // the same bytes as unit 3 had there
		KT1_CHECK(still(7));
	}
}

KT1_CASE("DRAWHOST-KEEP-STILL", "a unit that stands still is not uploaded once every buffer has it") {
	Slots s;
	s.Add(1);
	for (int i = 0; i < 10; ++i) {
		s.Set(1, {1, 1, 0, 100.0f, 0.0f});
		s.Upload();
	}
	KT1_CHECK_EQ(s.uploads, BUFFERS);
}
