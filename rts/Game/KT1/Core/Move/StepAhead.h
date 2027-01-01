/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost (match option kt1hashonce 8, with 1): a ground mover's own step, worked out on all threads before the serial ground loop.
//
// The serial loop goes through the units in a fixed order. In its turn a unit first takes its own step (the push, its place, the water line,
// its tilt, whether a gap lies on its way), then looks at the others. Units before it have had their whole turn, those after it none of it.
// The own step reads no other mover, so all of them can be worked out at once. What the others must not see yet is taken back: every word a
// step changed is noted, old and new, and the old one is put back. In its turn the unit gets the new words.
//
// So nobody has to know which fields a neighbour reads: until its turn a unit is what it was, word for word.
// A note is used only while every word it is about to change is still the old one and nothing outside the units' own turns has happened
// (Stale); else the unit takes its step in its turn as always, and that is the same step. Engine-free; nothing of it is saved.

#ifndef KT1_CORE_MOVE_STEP_AHEAD_H
#define KT1_CORE_MOVE_STEP_AHEAD_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "FetchAhead.h"

namespace KT1::Core::Move {

struct StepWord {
	unsigned char* at = nullptr;
	uint32_t before = 0, after = 0;
	bool operator==(const StepWord&) const = default;
};

// memory of one unit that its own step may write: whole words of 4 bytes, not written by any other thread
struct StepSpan {
	void* at = nullptr;
	size_t bytes = 0;
};

class StepAhead {
public:
	void Begin(size_t ids, size_t threads)
	{
		step++;
		stale = false;
		notes.resize(ids);
		if (lanes.size() < threads)
			lanes.resize(threads);
		for (Lane& l: lanes)
			l.words.clear();
	}

	// run() is the unit's own step; its result is kept, what it changed in the spans is noted and taken back. So is the mark that it
	// wrote its place (HashOnce.h): a step that is never given would else leave it, and the checksum would differ from that of a
	// machine that works out no steps ahead
	template<size_t N, class Run> void Take(int id, int thread, const std::array<StepSpan, N>& spans, uint8_t* mark, const Run& run)
	{
		Lane& lane = lanes[thread];
		Note& note = notes[id];
		note.first = lane.words.size();
		note.mark = mark;
		note.marked = Marked(mark, [&] { note.result = Changes(spans, lane.before, lane.words, run); });
		note.thread = thread;
		note.count = lane.words.size() - note.first;
		for (size_t i = note.first; i < lane.words.size(); ++i)
			std::memcpy(lane.words[i].at, &lane.words[i].before, 4);
		note.step = step;
	}

	// something other than the units' own turns has written, or may have: no note holds for the rest of this step
	void Stale() { stale = true; }
	bool IsStale() const { return stale; }

	bool Holds(int id) const
	{
		if (stale || id < 0 || size_t(id) >= notes.size() || notes[id].step != step)
			return false;
		const Note& note = notes[id];
		const StepWord* w = lanes[note.thread].words.data() + note.first;
		for (size_t i = 0; i < note.count; ++i) {
			if (std::memcmp(w[i].at, &w[i].before, 4) != 0)
				return false;
		}
		return true;
	}

	// before the unit's turn, each a little later than the one before it: the memory is asked for its note, for the note's words, and for
	// the places Holds and Give go to (FetchAhead.h). Changes nothing
	void FetchNote(int id) const
	{
		if (id >= 0 && size_t(id) < notes.size())
			Fetch(&notes[id]);
	}
	void FetchWords(int id) const
	{
		if (Noted(id))
			FetchAll(lanes[notes[id].thread].words.data() + notes[id].first, notes[id].count * sizeof(StepWord));
	}
	void FetchPlaces(int id) const
	{
		if (!Noted(id))
			return;
		const StepWord* w = lanes[notes[id].thread].words.data() + notes[id].first;
		uintptr_t last = 0;
		for (size_t i = 0; i < notes[id].count; ++i) {
			const uintptr_t line = reinterpret_cast<uintptr_t>(w[i].at) / FETCH_LINE;
			if (line != last)
				Fetch(w[i].at);
			last = line;
		}
	}

	// after Holds: the unit is as its step left it
	int Give(int id)
	{
		Note& note = notes[id];
		const StepWord* w = lanes[note.thread].words.data() + note.first;
		for (size_t i = 0; i < note.count; ++i)
			std::memcpy(w[i].at, &w[i].after, 4);
		if (note.marked)
			*note.mark = 1;
		note.step = 0;
		return note.result;
	}

	// after Holds: takes the step now, for good. same: whether it changed the same words to the same values, with the same result
	template<size_t N, class Run> int Check(int id, const std::array<StepSpan, N>& spans, const Run& run, bool& same)
	{
		Note& note = notes[id];
		std::vector<StepWord> now;
		int result = 0;
		const bool marked = Marked(note.mark, [&] { result = Changes(spans, checkBefore, now, run); });
		if (marked)
			*note.mark = 1;
		const auto from = lanes[note.thread].words.begin() + note.first;
		same = result == note.result && marked == note.marked && now == std::vector<StepWord>(from, from + note.count);
		note.step = 0;
		return result;
	}

private:
	bool Noted(int id) const { return id >= 0 && size_t(id) < notes.size() && notes[id].step == step; }

	// whether run() sets the mark, which is then as it was
	template<class Run> static bool Marked(uint8_t* mark, const Run& run)
	{
		const uint8_t before = (mark != nullptr)? *mark: 0;
		if (mark != nullptr)
			*mark = 0;
		run();
		if (mark == nullptr)
			return false;
		const bool marked = *mark != 0;
		*mark = before;
		return marked;
	}

	// what run() changed in the spans, added to words
	template<size_t N, class Run>
	static int Changes(const std::array<StepSpan, N>& spans, std::vector<unsigned char>& before, std::vector<StepWord>& words, const Run& run)
	{
		size_t bytes = 0;
		for (const StepSpan& s: spans)
			bytes += s.bytes;
		if (before.size() < bytes)
			before.resize(bytes);
		size_t at = 0;
		for (const StepSpan& s: spans) {
			std::memcpy(before.data() + at, s.at, s.bytes);
			at += s.bytes;
		}
		const int result = run();
		at = 0;
		for (const StepSpan& s: spans) {
			unsigned char* now = static_cast<unsigned char*>(s.at);
			constexpr size_t LINE = 64;
			for (size_t line = 0; line < s.bytes; line += LINE) {
				const size_t size = (s.bytes - line < LINE)? s.bytes - line: LINE;
				if (std::memcmp(now + line, before.data() + at + line, size) == 0)
					continue;
				for (size_t i = line; i + 4 <= line + size; i += 4) {
					StepWord w;
					w.at = now + i;
					std::memcpy(&w.before, before.data() + at + i, 4);
					std::memcpy(&w.after, now + i, 4);
					if (w.before != w.after)
						words.push_back(w);
				}
			}
			at += s.bytes;
		}
		return result;
	}

	struct Note {
		uint32_t step = 0;   // 0: none
		int result = 0, thread = 0;
		size_t first = 0, count = 0;
		uint8_t* mark = nullptr;   // of HashOnce, valid within the step
		bool marked = false;
	};
	struct alignas(64) Lane {
		std::vector<StepWord> words;
		std::vector<unsigned char> before;
	};
	uint32_t step = 0;
	bool stale = false;
	std::vector<Note> notes;   // by unit id
	std::vector<Lane> lanes;   // by thread
	std::vector<unsigned char> checkBefore;
};

inline StepAhead stepAhead;

} // namespace KT1::Core::Move

#endif
