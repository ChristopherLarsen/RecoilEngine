/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02 observer and replay bar: the speed steps and slider (frontend/lib/replay_speed.lua), the viewed-army ring
// (observer_view.lua) and the timeline's event marks (hud_specbar.lua). No engine include.

#ifndef KT1_CORE_HUD_SPECBAR_REPLAY_H
#define KT1_CORE_HUD_SPECBAR_REPLAY_H

#include "../HudKit/Format.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::HudSpecbar {

inline constexpr std::array STEPS{0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f};   // DESIGN (2026-10-26): the steps
constexpr int NORMAL = 3;                 // DESIGN: the place of 1x, from 1
constexpr float SKIP_SECONDS = 30.0f;     // PLACEHOLDER: the skip button; KT1 lint: allow frame-literal (not frames)
constexpr float STALL = 0.6f;             // DESIGN: a replay whose frame stood still this long is paused, seconds
constexpr float ENGINE_FLOOR = 0.25f;     // DESIGN (coordinator 2026-11-08): the slowest speed the engine takes

inline bool EndNotice(std::string_view line) { return line == "End of demo reached"; }
// a recording a start script can name; the restart refuses any other
inline bool Startable(std::string_view path) { return !path.empty() && path.find_first_of(";\r\n") == std::string_view::npos; }
inline int StepIndex(float speed) {       // from 1, the first nearest
	int best = NORMAL;
	float distance = 1e9f;                // DESIGN: larger than any difference
	for (size_t i = 0; i < STEPS.size(); ++i) {
		const float d = std::abs(STEPS[i] - speed);
		if (d < distance) {
			best = static_cast<int>(i) + 1;
			distance = d;
		}
	}
	return best;
}
inline float StepSpeed(int index) { return STEPS[std::clamp(index, 1, static_cast<int>(STEPS.size())) - 1]; }

// REQ UI-GAP-020 v2 R11: the speed at a position is `base` raised to (position x step); the centre is 1. Without a base in the data
// the positions run evenly, by ratio, to the steps' slowest and fastest.
inline float RateAt(int pos, int range, float base, float step) {
	constexpr float SLOWEST = 0.25f, FASTEST = 8.0f;     // DESIGN (2026-10-26): the steps' range
	const float at = static_cast<float>(pos);
	if (base > 0.0f) return std::pow(base, at * step);
	return range == 0 ? 1.0f : std::pow(pos < 0 ? SLOWEST : FASTEST, std::fabs(at) / static_cast<float>(range));
}
inline std::string Readout(int pos) { return HudKit::Fmt("%+d", pos); }   // REQ UI-GAP-020: +0 at the centre

// The slider: whole positions -range..range, their speeds from the data (gamedata/rpl_values through the Lua).
struct Slider {
	int range = 0;
	std::vector<float> speeds;            // position -range first

	float Speed(int pos) const { return speeds.empty() ? 1.0f : speeds[std::clamp(pos, -range, range) + range]; }
	int Position(float speed) const {     // the nearest, log distance
		int best = 0;
		float distance = 1e9f;            // DESIGN: larger than any difference
		for (int p = -range; p <= range && !speeds.empty(); ++p) {
			const float d = std::abs(std::log(Speed(p)) - std::log(std::max(0.01f, speed)));   // DESIGN: log of a positive speed
			if (d < distance) {
				best = p;
				distance = d;
			}
		}
		return best;
	}
	int AtFraction(float f) const {
		f = std::clamp(f, 0.0f, 1.0f);
		return static_cast<int>(std::floor(f * 2.0f * range + 0.5f)) - range;
	}
	float Fraction(int pos) const { return range == 0 ? 0.0f : static_cast<float>(pos + range) / (2.0f * range); }
	float Highest() const { return std::max(STEPS.back(), Speed(range)); }
};

// the picker's ring: Observer (-1), then each army; the target d places from the current view
inline int NextView(const std::vector<int>& armies, int current, bool all, int d) {
	const int size = static_cast<int>(armies.size()) + 1;
	int at = 0;
	for (size_t i = 0; i < armies.size(); ++i) {
		if (!all && armies[i] == current) at = static_cast<int>(i) + 1;
	}
	const int next = ((at + d) % size + size) % size;
	return next == 0 ? -1 : armies[next - 1];
}
// The picker's list (OBS-13): every army in order, then the observer's full view (-1); the current view is marked.
// PARITY: lua.nx2 lua/ui/game/score.lua:399 (a click on an army line sets the focus army), replay.lua:42-64 (the list of
// every army in order, then Observers, focus army -1).
struct ViewChoice {
	int target = -1;
	std::string label;
	bool current = false;
};
inline constexpr std::string_view OBSERVER_LABEL = "Observer";   // PARITY: score.lua:277 <LOC score_0003>Observer
inline std::vector<ViewChoice> ViewChoices(const std::vector<std::pair<int, std::string>>& armies, int current, bool all) {
	std::vector<ViewChoice> out;
	for (const auto& [team, name]: armies) out.push_back({team, name, !all && team == current});
	out.push_back({-1, std::string(OBSERVER_LABEL), all});
	return out;
}
// Bulkhead's menu "Watch as" has two columns: a match of two sides has a side in each, any other fills them in order.
// Returns places in `allies` (each army's side).
inline std::array<std::vector<size_t>, 2> WatchColumns(const std::vector<int>& allies) {
	std::array<std::vector<size_t>, 2> out;
	const std::set<int> sides(allies.begin(), allies.end());
	for (size_t i = 0; i < allies.size(); ++i) {
		const bool second = sides.size() == out.size() ? allies[i] != *sides.begin() : i >= (allies.size() + 1) / out.size();
		out[second ? 1 : 0].push_back(i);
	}
	return out;
}
inline std::vector<std::string> ViewCommands(int target) {   // an observer's
	// 3: sees everything; 2: sees as one army does. Both may select any army's units (owner 2026-12-26)
	if (target < 0) return {"specfullview 3"};
	return {"specfullview 2", "specteam " + std::to_string(target)};
}

// DESIGN (owner 2026-12-26: "Whenever a building or unit from either side is selected, I want to only see that side's viewpoint in the
// game"): an observer's view follows the selection. The original's observer turns the view by the score rows and the army list only;
// those stay. An emptied selection gives back the full view, unless the army was picked by hand.
struct SelectionView {
	std::optional<int> followed;          // the army in view because of the selection
	struct Unit { int id = 0; int team = -1; int ally = -1; };
	struct Turn {
		std::optional<int> view;          // the army to look through; -1: the full view
		std::optional<std::vector<int>> keep;   // the units that stay selected: one side's
	};
	void Picked() { followed.reset(); }   // a view chosen by hand
	// team, ally: the view now; full: it sees everything. Units of no side (ally -1) turn nothing
	Turn Step(const std::vector<Unit>& selected, int team, int ally, bool full) {
		Turn out;
		if (selected.empty()) {
			if (followed && !full && *followed == team) out.view = -1;
			followed.reset();
			return out;
		}
		std::map<int, int> counts;
		for (const auto& u: selected) if (u.ally >= 0) ++counts[u.ally];
		if (counts.empty()) return out;
		int side = -1;
		if (!full && counts.count(ally) != 0) side = ally;   // a box over both sides keeps the side in view
		else for (const auto& [a, n]: counts) if (side < 0 || n > counts[side]) side = a;
		if (counts.size() > 1) {
			out.keep.emplace();
			for (const auto& u: selected) if (u.ally == side) out.keep->push_back(u.id);
		}
		if (!full && side == ally) return out;
		for (const auto& u: selected) {
			if (u.ally != side) continue;
			out.view = followed = u.team;
			break;
		}
		return out;
	}
};
inline SelectionView& ObserverView() {   // the bar follows the selection; the score panel tells it of a view picked there
	static SelectionView view;
	return view;
}

struct Mark { int t = 0; std::string kind; int team = 0; };
class Marks {
public:
	static constexpr float EVER = 1e9f;   // later than any match

	// an army falls once (a seek past it sees it dead later)
	bool Add(float t, const std::string& kind, int team) {
		const int second = static_cast<int>(std::floor(t));
		std::string key = kind + ":" + std::to_string(team);
		if (kind != "army") key += ":" + std::to_string(second);
		if (!seen.insert(key).second) return false;
		marks.push_back({second, kind, team});
		std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.t < b.t; });
		return true;
	}
	const std::vector<Mark>& All() const { return marks; }

	std::string Saved(const std::string& file) const {
		std::string out = file + "|";
		for (size_t i = 0; i < marks.size(); ++i)
			out += (i == 0 ? "" : ",") + std::to_string(marks[i].t) + ":" + marks[i].kind + ":" + std::to_string(marks[i].team);
		return out;
	}
	// the marks up to a second of the match
	std::vector<Mark> Until(float t) const {
		std::vector<Mark> out;
		for (const auto& m: marks) if (static_cast<float>(m.t) <= t) out.push_back(m);
		return out;
	}
	void Load(const std::string& saved, const std::string& file) {
		const auto bar = saved.find('|');
		if (bar == std::string::npos || file.empty() || saved.substr(0, bar) != file) return;
		size_t at = bar + 1;
		while (at < saved.size()) {
			const auto end = std::min(saved.find(',', at), saved.size());
			int t = 0, team = 0;
			char kind[32] = {};           // DESIGN: the two kinds are shorter
			if (std::sscanf(saved.substr(at, end - at).c_str(), "%d:%31[a-zA-Z]:%d", &t, kind, &team) == 3) Add(static_cast<float>(t), kind, team);
			at = end + 1;
		}
	}
	// colour(team): a mark in its player's colour; without it the sheet's own colours
	std::string Rml(float length, const std::function<std::string(int)>& colour = {}, float until = EVER) const {
		std::string out = "<div id=\"sv-tl-fill\"></div>";
		for (size_t i = 0; i < marks.size() && static_cast<float>(marks[i].t) <= until; ++i) {
			const auto ink = colour ? colour(marks[i].team) : std::string();
			out += HudKit::Fmt("<div class=\"sv-mark %s\" id=\"sv-mark%d\" style=\"left: %.2f%%;%s\"></div>", marks[i].kind.c_str(),
				static_cast<int>(i) + 1, static_cast<double>(100.0f * std::min(1.0f, marks[i].t / length)),   // KT1 lint: allow double (printf argument); DESIGN: percent
				ink.empty() ? "" : (" background-color: " + ink + ";").c_str());
		}
		return out + "<div id=\"sv-tl-knob\"></div>";
	}
	// the mark under the mouse (within 5 px)
	std::optional<Mark> At(float x, float left, float width, float length, float until = EVER) const {
		std::optional<Mark> best;
		float distance = 5.0f;            // DESIGN: pixels
		for (const auto& m: marks) {
			if (static_cast<float>(m.t) > until) break;
			const float d = std::abs(left + width * m.t / length - x);
			if (d <= 5.0f && (!best || d < distance)) {   // DESIGN: pixels
				best = m;
				distance = d;
			}
		}
		return best;
	}

private:
	std::vector<Mark> marks;
	std::set<std::string> seen;
};

// How far a replay has been watched: what comes later is shown only when asked for. A jump back plays the same recording
// again and keeps both.
class Watched {
public:
	bool later = false;                   // show what happens later
	void Watch(const std::string& recording) {
		if (recording == file) return;
		file = recording;
		furthest = 0.0f;
		later = false;
	}
	void Note(float t) { furthest = std::max(furthest, t); }
	float Furthest() const { return furthest; }
	float Until() const { return later ? Marks::EVER : furthest; }

private:
	std::string file;
	float furthest = 0.0f;
};
inline Watched& HowFar() {
	static Watched watched;
	return watched;
}

// Who was ahead, over the part of a replay that has been watched: the first side's share of both sides' score, one value
// for each piece of the bar. The score panel hands in the share of now, the bar keeps it by time.
class Lead {
public:
	static constexpr int PIECES = 60;     // DESIGN: the columns of the graph
	struct Now { float share = 0.5f; std::string first, second; };   // the colours of the two sides
	std::optional<Now> now;               // nothing: not two sides

	void Watch(const std::string& recording) {   // a jump back plays the same recording again and keeps what was seen
		if (recording == file) return;
		file = recording;
		seen.fill(std::nullopt);
		now.reset();
	}
	void Note(float t, float length) {
		if (!now || length <= 0.0f || t < 0.0f) return;
		const auto at = static_cast<size_t>(std::min(static_cast<float>(PIECES - 1), PIECES * t / length));
		if (!seen[at]) seen[at] = now->share;
	}
	size_t Count() const { return static_cast<size_t>(std::count_if(seen.begin(), seen.end(), [](const auto& s) { return s.has_value(); })); }
	// above the middle the first side leads, below it the second
	std::string Rml() const {
		if (!now || Count() == 0) return {};
		std::string out = "<div class=\"sv-lead\"><div class=\"sv-even\"></div>";
		for (size_t i = 0; i < seen.size(); ++i) {
			if (!seen[i]) continue;
			constexpr float STEEP = 5.0f, HALF = 48.0f;   // DESIGN (the mock-up): a lead of a fifth fills the half; percent of the graph
			const float lead = std::clamp((*seen[i] - 0.5f) * STEEP, -1.0f, 1.0f) * HALF;
			out += HudKit::Fmt("<div class=\"sv-ahead\" style=\"left: %.2f%%; %s: 50%%; height: %.1f%%; background-color: %s;\"></div>",
				static_cast<double>(100.0f * i / PIECES), lead >= 0.0f ? "bottom" : "top", static_cast<double>(std::abs(lead)),   // KT1 lint: allow double (printf argument)
				(lead >= 0.0f ? now->first : now->second).c_str());
		}
		return out + "</div>";
	}

private:
	std::string file;
	std::array<std::optional<float>, PIECES> seen;
};
inline Lead& WhoLeads() {
	static Lead lead;
	return lead;
}

inline std::string Time(std::optional<float> seconds) {
	if (!seconds) return "--:--";
	return HudKit::Clock(std::max(0, static_cast<int>(std::floor(*seconds))));
}

// One fast-forward for every jump in a replay (Skip, timeline seek, marker click, /to-tick): the server's own
// /skip is compiled out (it desyncs), so the replay runs at FAST_SPEED until the target, then the speed the user
// had comes back and the pause state is applied. A backward jump restarts the replay and hands the same request over.
constexpr float FAST_SPEED = 20.0f;       // DESIGN: the engine's top replay speed (the console's setmaxspeed 20)
constexpr float ARRIVE_SLACK = 0.5f;      // DESIGN: seconds; a draw at the top speed passes about a third of a second
class FastForward {
public:
	enum class Act { None, Accelerate, Arrive, Abort };
	bool Active() const { return target.has_value(); }
	float Target() const { return target.value_or(0.0f); }
	bool PauseAtEnd() const { return pause; }
	float UserSpeed() const { return saved; }
	// the user's speed for a new jump: the wanted speed reads FAST_SPEED during a jump and until the server answers its end
	float UserSpeed(float wanted) const { return Active() || (settling && wanted == FAST_SPEED) ? saved : wanted; }
	// each update: the server has answered the end of a jump once the wanted speed is no longer the fast one
	void Settle(float wanted) { settling = settling && wanted == FAST_SPEED; }
	// what a new jump restores: a pause made now, or the one a running jump took away
	bool PauseFor(bool paused) const { return paused || (Active() && pause); }
	// a request while one runs keeps the speed first saved (the running speed is the fast one)
	void Begin(float to, bool pauseAtEnd, float userSpeed) {
		if (!Active()) saved = userSpeed;
		target = to;
		pause = pauseAtEnd;
		sent = settling = false;
	}
	// the next step at the game time `now`; Accelerate once at the start, Arrive when the target is reached.
	Act Step(float now, bool demoEnded) {
		if (!Active()) return Act::None;
		if (demoEnded) return Finish(sent ? Act::Abort : Act::None);
		if (now >= *target - ARRIVE_SLACK) return Finish(Act::Arrive);
		if (sent) return Act::None;
		sent = true;
		return Act::Accelerate;
	}
	// what the speed and pause commands are for each act (the console commands of the speed slider)
	static std::vector<std::string> SpeedCommands(float speed) {
		const auto text = HudKit::Fmt("%.14g", static_cast<double>(speed));   // KT1 lint: allow double (printf argument)
		return {"setmaxspeed 20", "setminspeed " + text, "setmaxspeed " + text, "setminspeed 0.1", "setmaxspeed 20"};
	}
private:
	Act Finish(Act act) {
		target.reset();
		sent = false;
		settling = true;
		return act;
	}
	std::optional<float> target;
	float saved = 1.0f;
	bool pause = false, sent = false, settling = false;
};

// A jump asked for outside the replay bar (the chat's /to-tick), taken by the bar on its next update.
struct SeekRequest { float seconds = 0.0f; bool pause = false; };
inline std::optional<SeekRequest>& PendingSeek() {
	static std::optional<SeekRequest> pending;
	return pending;
}

} // namespace KT1::Core::HudSpecbar

#endif
