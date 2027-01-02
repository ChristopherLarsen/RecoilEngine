/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: what a recording says of itself (code/LuaUI/frontend/lib/demo.lua): the engine's demo file format, its start
// script, the length and the result (MCH-008 R9). Reads the unpacked bytes. No engine include.

#ifndef KT1_CORE_FRONT_DEMO_H
#define KT1_CORE_FRONT_DEMO_H

#include "Launch.h"
#include "../Common/AmountsForm.h"
#include "../Common/StampRate.h"

#include <chrono>
#include <cstdint>
#include <cstring>

namespace KT1::Core::Front {

struct DemoInfo {
	int startTime = 0, length = 0;           // unix time, seconds; 0: not known
	std::string game, map, engine;           // engine: the version stamp at offset 24, "" when not known
	std::string save, saveStamp;             // the save it was resumed from (ResumedFrom.h); "" for a match played from its start
	int amounts = 1;                         // the economy numbers it was recorded with (AmountsForm.h)
	std::vector<std::string> players, winners;
	std::string outcome;                     // "won", "none" (ended without a winner), "unfinished"
	std::string Result() const { return outcome == "won" ? "won:" + Names(winners) : outcome; }   // as the profile keeps it
	static std::string Names(const std::vector<std::string>& list) {
		std::string out;
		for (const auto& n: list) out += (out.empty() ? "" : ", ") + n;
		return out;
	}
};

// MCH-008 v1: whether a recording may be played, and as which engine stamp
struct DemoDecision {
	enum class Outcome { Play, PlayAsCurrent, Refuse };
	Outcome outcome = Outcome::Refuse;
	std::string played;                      // the engine stamp played as; empty when refused
	std::string failed;                      // "", "engine", "game", "rate" or "amounts": the stamp that did not fit
};
// an empty recorded game is unknown and passes, as before; an empty recorded engine, or a recorded rate other
// than this engine's (StampRate), is refused even when a mismatch is allowed: its steps are not ours. So are other economy
// numbers (AmountsForm.h): the orders would meet other stores and prices
inline DemoDecision Decide(const std::string& recordedEngine, const std::string& recordedGame, const std::string& myEngine, const std::string& myGame, bool allowMismatch, int recordedAmounts = AMOUNTS_FORM) {
	if (recordedEngine.empty()) return {DemoDecision::Outcome::Refuse, "", "engine"};
	if (StampRate(recordedEngine) != StampRate(myEngine))
		return {DemoDecision::Outcome::Refuse, "", "rate"};
	if (recordedAmounts != AMOUNTS_FORM)
		return {DemoDecision::Outcome::Refuse, "", "amounts"};
	const bool engineFits = recordedEngine == myEngine;
	const bool gameFits = recordedGame.empty() || recordedGame == myGame;
	if (engineFits && gameFits) return {DemoDecision::Outcome::Play, recordedEngine, ""};
	const std::string failed = engineFits ? "game" : "engine";
	return allowMismatch ? DemoDecision{DemoDecision::Outcome::PlayAsCurrent, myEngine, failed} : DemoDecision{DemoDecision::Outcome::Refuse, "", failed};
}

class DemoReader {
public:
	static std::optional<DemoInfo> Read(std::string_view data) {
		if (!data.starts_with("spring demofile")) return std::nullopt;
		DemoReader r(data);
		DemoInfo out;
		const std::string stamp = r.Stamp();
		const auto recorded = SplitAmounts(stamp);
		out.engine = recorded.engine;
		out.amounts = recorded.amounts;
		out.startTime = r.Int(296);
		const size_t header = r.Int(20), script = r.Int(304);
		if (script > 0 && script < 65536 && header + script <= data.size()) r.Script(std::string(data.substr(header, script)), out);
		out.length = r.Int(312) > 0 ? r.Int(312) : r.Walk();
		r.Outcome(out);
		return out;
	}

private:
	explicit DemoReader(std::string_view d): data(d) {}
	std::string Stamp() const {             // DemoFileHeader::versionString: offset 24, 256 bytes, NUL-terminated
		if (data.size() <= 24) return {};
		size_t length = 0;
		while (24 + length < data.size() && length < 256 && data[24 + length] != '\0') ++length;
		return std::string(data.substr(24, length));
	}
	int Int(size_t at) const {                // little-endian
		if (at + 4 > data.size()) return 0;
		uint32_t v = 0;
		for (int i = 3; i >= 0; --i) v = v << 8 | static_cast<unsigned char>(data[at + i]);
		return static_cast<int>(v);
	}
	float Float(size_t at) const {
		const uint32_t v = static_cast<uint32_t>(Int(at));
		float f;
		std::memcpy(&f, &v, sizeof(f));
		return f;
	}
	// the game time of the stream's last whole chunk: { float time, uint32 length, packet }
	int Walk() const {
		size_t at = static_cast<size_t>(Int(20)) + Int(304);
		size_t stop = data.size();
		if (const int stream = Int(308); stream > 0) stop = std::min(stop, at + stream);
		float last = -1.0f;
		while (at + 8 <= stop) {
			const size_t length = static_cast<uint32_t>(Int(at + 4));
			if (at + 8 + length > stop) break;
			if (const float t = Float(at); t >= 0.0f) last = t;
			at += 8 + length;
		}
		return last < 0.0f ? 0 : static_cast<int>(last + 0.5f);
	}
	// the winners (ally teams) follow the stream; a demo closed before the end has no game time
	void Outcome(DemoInfo& out) const {
		out.outcome = "unfinished";
		if (Int(312) == 0 || data.size() < 352) return;
		const int count = Int(348);
		if (count == 0) {
			out.outcome = "none";
			return;
		}
		const size_t at = static_cast<size_t>(Int(20)) + Int(304) + Int(308);
		if (count < 0 || at + count > data.size()) return;
		out.outcome = "won";
		for (int i = 0; i < count; ++i)
			for (const auto& [ally, name]: sides) if (ally == static_cast<unsigned char>(data[at + i])) out.winners.push_back(name);
	}

	// key=value; after a line's end or an opening brace
	static std::string Field(const std::string& body, const std::string& key) {
		for (size_t at = body.find(key + "="); at != std::string::npos; at = body.find(key + "=", at + 1)) {
			if (at == 0 || std::string_view("\r\n{").find(body[at - 1]) == std::string_view::npos) continue;
			const size_t from = at + key.size() + 1, end = body.find_first_of(";\r\n", from);
			if (end != std::string::npos && body[end] == ';' && end > from) return body.substr(from, end - from);
		}
		return {};
	}
	static size_t Close(const std::string& s, size_t open) {   // the brace that closes the one at `open`
		int depth = 0;
		for (size_t i = open; i < s.size(); ++i) {
			if (s[i] == '{') ++depth;
			else if (s[i] == '}' && --depth == 0) return i;
		}
		return std::string::npos;
	}
	struct Block { std::string kind, body; int id = -1; };
	// the next "[kind<id>] { body }" from `at`
	static bool Next(const std::string& s, size_t& at, Block& out) {
		for (at = s.find('[', at); at != std::string::npos; at = s.find('[', at + 1)) {
			size_t i = at + 1;
			const size_t word = i;
			while (i < s.size() && std::isalpha(static_cast<unsigned char>(s[i])) != 0) ++i;
			const size_t digits = i;
			while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) != 0) ++i;
			if (digits == word || i >= s.size() || s[i] != ']') continue;
			size_t open = i + 1;
			while (open < s.size() && std::isspace(static_cast<unsigned char>(s[open])) != 0) ++open;
			const size_t close = open < s.size() && s[open] == '{' ? Close(s, open) : std::string::npos;
			if (close == std::string::npos) continue;
			out.kind = Lower(s.substr(word, digits - word));
			out.id = i > digits ? std::atoi(s.c_str() + digits) : -1;
			out.body = s.substr(open, close - open + 1);
			at = close + 1;
			return true;
		}
		return false;
	}
	void Script(std::string script, DemoInfo& out) {
		size_t at = 0;
		Block b;
		if (Next(script, at, b) && b.kind == "game") script = b.body.substr(1, b.body.size() - 2);   // the sections sit inside it
		std::vector<std::pair<int, std::string>> named;   // team, name
		std::map<int, int> ally;
		for (at = 0; Next(script, at, b);) {
			if (b.kind == "team") ally[b.id] = Number(Field(b.body, "allyteam"));
			if (b.kind != "player" && b.kind != "ai") continue;
			const auto name = Field(b.body, "name");
			if (name.empty() || (b.kind == "player" && b.body.find("spectator=1") != std::string::npos)) continue;
			out.players.push_back(name);
			named.emplace_back(Number(Field(b.body, "team")), name);
		}
		for (const auto& [team, name]: named)
			if (const auto a = ally.find(team); a != ally.end() && team >= 0) sides.emplace_back(a->second, name);
		out.game = Field(script, "gametype");
		out.map = Field(script, "mapname");
		out.save = Field(script, "savefile");
		out.saveStamp = Field(script, "savestamp");
	}
	static int Number(const std::string& s) { return s.empty() ? -1 : std::atoi(s.c_str()); }

	std::string_view data;
	std::vector<std::pair<int, std::string>> sides;   // ally team, name
};

// Cache keys contain the full filename and compressed byte count. Retire
// every size of the removed recording without affecting similarly named files.
inline void ForgetDemo(Value& cache, const std::string& file) {
	const std::string prefix = file + "|";
	std::erase_if(cache.entries, [&](const auto& entry) {
		return entry.first.kind == Value::Kind::String && entry.first.s.starts_with(prefix);
	});
}

// the first `most` letters of a UTF-8 text, never part of one
inline std::string FirstLetters(const std::string& text, size_t most) {
	size_t letters = 0;
	for (size_t i = 0; i < text.size(); ++i)
		if ((static_cast<unsigned char>(text[i]) & 0xC0u) != 0x80u && ++letters > most) return text.substr(0, i);
	return text;
}

// "<date>_<time>-<ms>_<map>_<engine version>.sdfz", the date in UTC; any other name is a player's own, of a copy
struct DemoName {
	std::string date, map = "?", version = "?";
	std::string own;                         // the player's name for the file; "" for a name of the recorder
	// a unix time as Read writes a file name's
	static std::string Date(int64_t unixTime) {
		namespace calendar = std::chrono;
		const calendar::sys_seconds t{calendar::seconds(unixTime)};
		const auto day = calendar::floor<calendar::days>(t);
		const calendar::year_month_day d{day};
		const calendar::hh_mm_ss clock{t - day};
		const auto two = [](int64_t v) { return (v < 10 ? "0" : "") + std::to_string(v); };   // DESIGN: two digits
		return std::to_string(static_cast<int>(d.year())) + "-" + two(static_cast<unsigned>(d.month())) + "-" + two(static_cast<unsigned>(d.day())) + " "
			+ two(clock.hours().count()) + ":" + two(clock.minutes().count()) + ":" + two(clock.seconds().count());
	}
	// a name of the player's own says nothing of the match: the recording does
	void Tell(const DemoInfo& info) {
		if (own.empty()) return;
		if (info.startTime > 0) date = Date(info.startTime);
		if (!info.map.empty()) map = info.map;
		if (!info.engine.empty()) version = info.engine;
	}
	static bool Shape(std::string_view s, std::string_view shape) {   // '0' in the shape: a digit
		if (s.size() < shape.size()) return false;
		for (size_t i = 0; i < shape.size(); ++i)
			if (shape[i] == '0' ? std::isdigit(static_cast<unsigned char>(s[i])) == 0 : s[i] != shape[i]) return false;
		return true;
	}
	static DemoName Read(const std::string& file) {
		DemoName out;
		out.date = file;
		out.own = file.ends_with(".sdfz") ? file.substr(0, file.size() - 5) : file;   // DESIGN: the ending's five letters
		if (!Shape(file, "0000-00-00_00-00-00-0") || !file.ends_with(".sdfz")) return out;
		size_t at = 20;                           // past the dash: the milliseconds
		while (at < file.size() && std::isdigit(static_cast<unsigned char>(file[at])) != 0) ++at;
		if (at >= file.size() || file[at] != '_' || at + 6 >= file.size()) return out;
		out.own.clear();
		out.date = file.substr(0, 10) + " " + file.substr(11, 2) + ":" + file.substr(14, 2) + ":" + file.substr(17, 2);
		const auto rest = file.substr(at + 1, file.size() - at - 6);
		out.map = rest;
		for (size_t i = rest.find('_'); i != std::string::npos; i = rest.find('_', i + 1)) {
			if (!Shape(std::string_view(rest).substr(i + 1), "0000.00.00")) continue;
			out.map = rest.substr(0, i);
			out.version = rest.substr(i + 1);
			break;
		}
		return out;
	}
};

} // namespace KT1::Core::Front

#endif
