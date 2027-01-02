/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 freeze recorder, the part without the engine: what counts as an incident, and its line. Belongs to the recorder's own thread
// (Prof/FreezeRecorder.cpp), which looks every few ms at where the main thread stands; the time from one look to the next counts
// for the part seen. Times are microseconds of one clock.
//
// A line is one JSON object, of these kinds:
//   freeze   one picture that took longer than LATE
//   still    a picture that is not finished yet: after 1, 2, 4, 8 ... s, so that a game that never comes back has told of it
//   slow     a spell below SLOW_RATE for over a second (the rules of Core/FrameLog/SlowSpell.h), and each half minute of a long one
// with: parts (ms of the main thread), paths (ms by named part), notes (files loaded and the like), pc (processor, drive, memory)
// and lead: the seconds before, a quarter second each: [pictures, longest ms, ms of each part...].

#ifndef KT1_CORE_FREEZE_FREEZE_BOOK_H
#define KT1_CORE_FREEZE_FREEZE_BOOK_H

#include "Game/KT1/Core/FrameLog/SlowSpell.h"
#include "ScopeStack.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Freeze {

inline constexpr int64_t MS = 1000, SECOND = 1000 * MS;
inline constexpr int64_t LATE = 100 * MS;          // REQ (Christopher, 2 January 2027): a picture longer than this is an incident
inline constexpr float SLOW_RATE = 29.0f;          // REQ: below 30 a second. One less, or a game held at just 30 would be told all the time
inline constexpr int64_t LEAD = 5 * SECOND;        // DESIGN: what is told of the time before
inline constexpr int64_t BIN = 250 * MS;           // DESIGN: of the lead
inline constexpr int64_t KEPT = 45 * SECOND;       // DESIGN: longer than the longest slow line (30 s)
inline constexpr int64_t NOTES_BEFORE = 500 * MS;  // DESIGN: a note this long before may still be the cause
inline constexpr int64_t MINUTE = 60 * SECOND;
inline constexpr int MOST_LINES = 60;              // DESIGN: freeze lines a minute; more are only counted
inline constexpr size_t MOST_NOTES = 400, TOLD_NOTES = 12, TOLD_PATHS = 12;   // DESIGN

struct Place {
	int step = 0, units = 0, shots = 0, zoom = -1;
	float dist = -1.0f, x = 0.0f, z = 0.0f, speed = 1.0f;
	bool paused = false, front = true;
};

struct Picture {
	int64_t from = 0, to = 0;
	std::array<float, FrameLog::PARTS> part{};   // ms
	float card = -1.0f;
	Place place;
};

struct Computer {
	int64_t at = 0, game = 0, main = 0;          // processor time so far, us
	int64_t read = 0, written = 0;               // bytes so far
	int64_t faults = 0;
	int memoryMb = 0, freeMb = -1;
};

class Book {
public:
	using Out = std::function<void(const std::string&)>;
	using Clock = std::function<std::string(int64_t)>;   // the time of day of a moment

	Book(Out line, Clock dayTime) : out(std::move(line)), clock(std::move(dayTime)) {}

	// where the main thread stands now
	void Look(int64_t now, const Path& path) {
		if (looked > 0 && now - looked > LATE) Note(now, "the recorder itself was held up " + std::to_string((now - looked) / MS) + " ms");
		const int64_t from = looked > 0 ? looked : now;
		looked = now;
		if (!runs.empty() && runs.back().path == path && runs.back().to == from) runs.back().to = now;
		else runs.push_back({from, now, path});
		while (!runs.empty() && runs.front().to < now - KEPT) runs.pop_front();
	}

	void Reading(const Computer& c) {
		readings.push_back(c);
		while (readings.front().at < c.at - KEPT) readings.pop_front();
	}

	void Note(int64_t at, std::string text) {
		notes.emplace_back(at, std::move(text));
		while (notes.size() > MOST_NOTES || notes.front().first < at - KEPT) notes.pop_front();
	}

	// a picture is finished
	void Finished(const Picture& p) {
		const int64_t us = p.to - p.from;
		const float ms = Ms(us);
		++pictures;
		place = p.place;
		if (us > LATE) {
			Heed(spells.Stop(), p.from);
			++freezes;
			longest = std::max(longest, us);
			Freeze(p);
		} else if (spells.Picture(ms, p.part, p.card)) {
			Heed(spells.Close(SLOW_RATE, 0.0f, 0.0f, 0.0f), p.to);
		}
		past.push_back(p);
		while (past.front().to < p.to - LEAD) past.pop_front();
		stillAt = SECOND;
		finished = p.to;
	}

	// the picture that began at `from` goes on; 0: there is none
	void Open(int64_t now, int64_t from) {
		if (from < finished) from = 0;   // seen a moment before its successor
		if (from <= 0 || now - from < stillAt) {
			if (from <= 0) stillAt = SECOND;
			return;
		}
		stillAt = (now - from) * 2;
		std::string s = Begin("still", from, place);
		Add(s, "ms", Ms(now - from));
		Tail(s, from, now);
	}

	// loading, a hidden window: what was before says nothing of what comes
	void Quiet(int64_t now) {
		Heed(spells.Stop(), now);
		past.clear();
	}

	int Pictures() const { return pictures; }
	int Freezes() const { return freezes; }
	int Slow() const { return slow; }
	float LongestMs() const { return Ms(longest); }

	static std::string Quoted(const std::string& text) {
		std::string s = "\"";
		for (const char c : text) {
			if (c == '"' || c == '\\') s += '\\';
			s += static_cast<unsigned char>(c) < ' ' ? ' ' : c;
		}
		return s + '"';
	}

private:
	struct Run { int64_t from, to; Path path; };

	static float Ms(int64_t us) { return static_cast<float>(us) / static_cast<float>(MS); }

	static void Add(std::string& s, const char* key, float v) {
		char text[64];   // DESIGN: room for one number
		std::snprintf(text, sizeof(text), ",\"%s\":%.1f", key, v);
		s += text;
	}
	static void Add(std::string& s, const char* key, int64_t v) { s += std::string(",\"") + key + "\":" + std::to_string(v); }

	std::string Begin(const char* kind, int64_t at, const Place& p) const {
		std::string s = std::string("{\"kind\":\"") + kind + "\",\"t\":" + Quoted(clock(at));
		Add(s, "step", static_cast<int64_t>(p.step));
		Add(s, "units", static_cast<int64_t>(p.units));
		Add(s, "shots", static_cast<int64_t>(p.shots));
		Add(s, "zoom", static_cast<int64_t>(p.zoom));
		Add(s, "dist", p.dist);
		Add(s, "x", p.x);
		Add(s, "z", p.z);
		Add(s, "speed", p.speed);
		s += std::string(",\"paused\":") + (p.paused ? "true" : "false") + ",\"front\":" + (p.front ? "true" : "false");
		return s;
	}

	static void Parts(std::string& s, const std::array<float, FrameLog::PARTS>& part, float share) {
		s += ",\"parts\":{";
		for (int i = 0; i < FrameLog::PARTS; ++i) {
			std::string one;
			Add(one, FrameLog::PART_NAMES[i], part[i] * share);
			s += i == 0 ? one.substr(1) : one;
		}
		s += '}';
	}

	void Freeze(const Picture& p) {
		if (p.to - minute > MINUTE) {
			minute = p.to;
			lines = 0;
		}
		if (++lines > MOST_LINES) {
			++leftOut;
			return;
		}
		std::string s = Begin("freeze", p.from, p.place);
		Add(s, "ms", Ms(p.to - p.from));
		Add(s, "card", p.card);
		Parts(s, p.part, 1.0f);
		if (leftOut > 0) Add(s, "left_out", static_cast<int64_t>(std::exchange(leftOut, 0)));
		Before(s, p.from);
		Tail(s, p.from, p.to);
		told = p.to;
	}

	void Heed(FrameLog::SlowSpells::News news, int64_t now) {
		using News = FrameLog::SlowSpells::News;
		if (news == News::Begun) begun = place;
		if (news != News::Told) return;
		const FrameLog::Sums& sum = spells.Spell();
		const int64_t us = static_cast<int64_t>(sum.ms * static_cast<float>(MS));
		++slow;
		std::string s = Begin("slow", now - us, begun);
		Add(s, "ms", sum.ms);
		Add(s, "before_ms", spells.Before());
		Add(s, "fps", sum.Rate());
		Add(s, "lowest_fps", spells.Lowest());
		Add(s, "worst_ms", sum.worst);
		Add(s, "card", sum.Card());
		Parts(s, sum.part, sum.Mean(1.0f));
		Tail(s, now - us, now);
		if (spells.GoesOn()) begun = place;
	}

	// the lead-up, back to the last freeze told
	void Before(std::string& s, int64_t from) const {
		std::map<int64_t, FrameLog::Sums> bins;   // by quarter seconds before
		for (const Picture& p : past) {
			if (p.to <= told || p.to > from) continue;
			FrameLog::Sums one;
			one.pictures = 1;
			one.ms = one.worst = Ms(p.to - p.from);
			one.part = p.part;
			bins[-((from - p.to) / BIN)].Add(one);
		}
		s += ",\"lead\":[";
		bool first = true;
		for (const auto& [at, sum] : bins) {
			char text[256];   // DESIGN: room for the numbers of one bin
			std::snprintf(text, sizeof(text), "%s[%d,%.0f", first ? "" : ",", sum.pictures, sum.worst);
			s += text;
			for (const float ms : sum.part) {
				std::snprintf(text, sizeof(text), ",%.0f", ms);
				s += text;
			}
			s += ']';
			first = false;
		}
		s += ']';
	}

	// what the parts, the files and the computer say of a span; the line goes out
	void Tail(std::string& s, int64_t from, int64_t to) const {
		std::map<Path, int64_t> by;
		for (const Run& r : runs) {
			const int64_t us = std::min(r.to, to) - std::max(r.from, from);
			if (us > 0) by[r.path] += us;
		}
		std::vector<std::pair<int64_t, Path>> most;
		for (const auto& [path, us] : by) most.emplace_back(us, path);
		std::sort(most.begin(), most.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
		if (most.size() > TOLD_PATHS) most.resize(TOLD_PATHS);
		s += ",\"paths\":[";
		for (size_t i = 0; i < most.size(); ++i) {
			std::string where;
			for (const char* name : most[i].second.name) if (name != nullptr) where += (where.empty() ? "" : " > ") + std::string(name);
			s += (i == 0 ? "[" : ",[") + std::to_string(most[i].first / MS) + "," + Quoted(where) + "]";
		}
		s += "],\"notes\":[";
		size_t n = 0;
		for (auto it = notes.rbegin(); it != notes.rend() && it->first >= from - NOTES_BEFORE; ++it) {
			if (it->first > to) continue;
			if (++n <= TOLD_NOTES) s += (n == 1 ? "" : ",") + Quoted(it->second);
		}
		s += ']';
		if (n > TOLD_NOTES) Add(s, "notes_in_all", static_cast<int64_t>(n));
		const Computer *a = nullptr, *b = nullptr;
		for (const Computer& c : readings) {
			if (c.at <= from || a == nullptr) a = &c;
			if (b == nullptr || b->at < to) b = &c;
		}
		if (a != nullptr && b->at > a->at) {
			const float us = static_cast<float>(b->at - a->at);
			constexpr float HUNDRED = 100.0f;
			s += ",\"pc\":{\"ms\":" + std::to_string((b->at - a->at) / MS);
			Add(s, "main_pct", HUNDRED * static_cast<float>(b->main - a->main) / us);
			Add(s, "cores", static_cast<float>(b->game - a->game) / us);
			Add(s, "read_mb", Mb(b->read - a->read));
			Add(s, "written_mb", Mb(b->written - a->written));
			Add(s, "memory_mb", static_cast<int64_t>(b->memoryMb));
			Add(s, "memory_change_mb", static_cast<int64_t>(b->memoryMb - a->memoryMb));
			Add(s, "free_mb", static_cast<int64_t>(b->freeMb));
			Add(s, "faults", b->faults - a->faults);
			s += '}';
		}
		s += '}';
		out(s);
	}
	static float Mb(int64_t bytes) { return static_cast<float>(bytes >> 10) / 1024.0f; }   // DESIGN: by way of KB

	Out out;
	Clock clock;
	FrameLog::SlowSpells spells;
	std::deque<Run> runs;
	std::deque<Computer> readings;
	std::deque<std::pair<int64_t, std::string>> notes;
	std::deque<Picture> past;
	Place place, begun;
	int64_t looked = 0, stillAt = SECOND, told = 0, minute = -MINUTE, longest = 0, finished = 0;
	int lines = 0, leftOut = 0, pictures = 0, freezes = 0, slow = 0;
};

} // namespace KT1::Core::Freeze

#endif
