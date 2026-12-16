/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06 session shell: who may pause and resume (LuaUI/hud/pause_rules.lua; UI-520, UI-521, MCH-007 R4) and the connection
// overlay's rows (UIA-107). No engine include.

#ifndef KT1_CORE_HUD_SESSION_PAUSE_H
#define KT1_CORE_HUD_SESSION_PAUSE_H

#include "../HudKit/Format.h"
#include "Eject.h"

#include <deque>
#include <limits>
#include <map>
#include <set>
#include <optional>

namespace KT1::Core::HudSession {

constexpr float RESUME_MIN = 10.0f;   // REQ (BATCH4_FOLLOWUP_INTERFACE_ANSWERS #27): a resume is accepted past this many seconds

struct PauseState {
	bool replay = false, solo = false, observer = false, gameOver = false, paused = false, mine = false;
	float allowance = std::numeric_limits<float>::infinity(), used = 0.0f, elapsed = 0.0f;
};

inline bool CanPause(const PauseState& s) {
	if (s.replay) return !s.paused;
	if (s.gameOver || s.observer || s.paused) return false;
	return s.solo || s.allowance - s.used > 0.0f;
}

// may resume; otherwise the whole seconds still to wait, when there is a wait
struct Resume { bool ok = false; std::optional<int> wait; };
inline Resume CanResume(const PauseState& s) {
	if (s.replay) return {true, std::nullopt};
	if (s.observer) return {false, std::nullopt};
	if (s.solo || s.mine) return {true, std::nullopt};
	if (s.elapsed >= RESUME_MIN) return {true, std::nullopt};
	return {false, static_cast<int>(std::ceil(RESUME_MIN - s.elapsed))};
}

inline std::string Banner(bool paused, bool byMe, const std::string& name) {
	std::string text = paused ? "Game Paused" : "Game Resumed";
	if (!byMe && !name.empty()) text += "\nBy " + name;
	return text;
}
inline const char* ChatLine(bool paused) { return paused ? "Paused the game" : "Resumed the game"; }

struct Client {
	int id = 0;
	std::string name;
	float ping = 0.0f;
	bool active = false, dead = false;
	float load = 0.0f;
	bool votable = true, observer = false, self = false;
};

constexpr float SLOW_LOAD = 0.9f;     // PLACEHOLDER: share of a frame's time spent simulating that counts as slow
constexpr float SLOW_PACE = 0.9f;     // PLACEHOLDER: the game runs this far under its set speed
constexpr float GONE_S = 10.0f;       // PLACEHOLDER: seconds the overlay stays open naming a peer that just disconnected (18-109)
constexpr float SLOW_S = 5.0f;        // PLACEHOLDER: seconds of both before the overlay names the computer

// what other parts of the interface ask of the overlay
struct ConnectionAsk {
	static inline bool open = false;       // the game menu asked for the window
};
struct ConnectionPage { std::string rml; int lagging = 0; std::vector<bool> canDrop; };

// one peer's recent samples, oldest first: the dialog's graph and its figures (24-017)
struct PingHistory {
	static constexpr size_t SAMPLES = 60;   // DESIGN: half a minute at the dialog's refresh
	std::deque<float> ping;                 // seconds; SILENT_S or more: that sample was silent
	float longest = 0.0f;                   // the longest silence seen, seconds
	void Add(float seconds) {
		ping.push_back(seconds);
		if (ping.size() > SAMPLES) ping.pop_front();
	}
	std::string Rml() const {
		constexpr float TALL = 18.0f, TOP_S = 0.5f;   // DESIGN: bar height in dp, the ping that fills it
		std::string bars;
		float low = 0.0f, high = 0.0f, sum = 0.0f;
		int heard = 0, quiet = 0;
		for (const float p: ping) {
			const bool silent = p >= SILENT_S;
			const int tall = silent ? static_cast<int>(TALL) : std::max(1, static_cast<int>(std::min(p / TOP_S, 1.0f) * TALL));
			bars += HudKit::Fmt("<span style=\"display: inline-block; width: 2dp; height: %ddp; background-color: %s;\"></span>", tall, silent ? "#d05050" : "#70b070");
			if (silent) { ++quiet; continue; }
			low = heard == 0 ? p : std::min(low, p);
			high = std::max(high, p);
			sum += p;
			++heard;
		}
		constexpr float MS = 1000.0f;   // DESIGN: milliseconds
		const auto ms = [](float s) { return static_cast<int>(std::floor(s * MS)); };
		return "<div class=\"cn-graph\">" + bars + "</div><div class=\"cn-stats\">"
			+ HudKit::Fmt("ping %d / %d / %d ms (low, mean, high), silent %d of %d samples, longest %d s",
				ms(low), ms(heard == 0 ? 0.0f : sum / heard), ms(high), quiet, static_cast<int>(ping.size()), static_cast<int>(longest))
			+ "</div>";
	}
};

// port 18-108: the player named by the server's sync mismatch line; empty for any other line, chat included
inline std::string DesyncWho(const std::string& line) {
	constexpr std::string_view HEAD = "Sync error for ";
	// NetCommands forwards the server message as-is. A chat line can quote it.
	if (!line.starts_with(HEAD)) return {};
	constexpr std::string_view FRAME = " in frame ";
	const auto split = line.rfind(FRAME);
	if (split == std::string::npos || split <= HEAD.size()) return {};
	const auto frame = split + FRAME.size();
	if (frame >= line.size() || line[frame] < '0' || line[frame] > '9') return {};
	return line.substr(HEAD.size(), split - HEAD.size());
}
inline std::string DesyncNotice(const std::string& line, bool ignore) {
	return "<div class=\"cn-lag\">The players no longer see the same game.</div><div>" + HudKit::Esc(line)
		+ "</div><div class=\"cn-row\"><span id=\"cn-desync-ignore\">" + (ignore ? "[x]" : "[ ]")
		+ " Hide future warnings</span> <span class=\"ksmall\" id=\"cn-desync-close\">Close</span></div>";
}

class Connection {
public:
	// behind: the game is running under its set speed
	ConnectionPage Render(const std::vector<Client>& clients, float now, float grace, bool behind = false) {
		ConnectionPage page;
		page.rml = "<div class=\"dlg-title\">Connection</div><div id=\"cn-clients\" style=\"max-height: 280dp; overflow-y: auto;\">";
		int row = 0;
		for (const auto& c: clients) {
			++row;
			const bool silent = c.active && !c.self && !c.observer && c.ping >= SILENT_S;
			float seconds = 0.0f;
			if (silent) seconds = now - since.try_emplace(c.id, now).first->second + SILENT_S;
			else since.erase(c.id);
			const bool vote = c.active && c.votable && !c.self && !c.observer;
			const bool drop = vote && silent && seconds >= grace;
			auto& past = history[c.id];
			if (c.active) past.Add(c.ping);
			past.longest = std::max(past.longest, seconds);
			const bool slow = Slow(c, now, behind && !silent && !c.observer);
			// PARITY (18-109, UpdateDisconnectDialog): a live peer that drops out opens the dialog and names who left
			bool gone = false;
			if (c.active) {
				wasActive.insert(c.id);
				goneSince.erase(c.id);  // a later disconnect gets a fresh notice
			} else if (!c.dead && wasActive.count(c.id) != 0) gone = now - goneSince.try_emplace(c.id, now).first->second < GONE_S;
			page.lagging += silent || slow || gone;
			page.canDrop.push_back(drop);
			const std::string state = !c.active ? "<span class=\"cn-gone\">not connected</span>"
				: silent ? HudKit::Fmt("<span class=\"cn-lag\">silent %d s</span>", static_cast<int>(std::floor(seconds)))
				: slow ? std::string("<span class=\"cn-lag\">slow computer</span>")
				: HudKit::Fmt("%d ms", static_cast<int>(std::floor(c.ping * 1000.0f)));   // DESIGN: milliseconds
			const std::string highlight = !c.active ? " cn-gone" : silent || slow ? " cn-lag" : "";
			page.rml += "<div class=\"cn-row\"><span class=\"cn-name" + highlight + "\">" + HudKit::Esc(c.name)
				+ (c.dead ? " (defeated)" : c.observer ? " (observer)" : "")
				+ "</span><span class=\"cn-state\">" + state + "</span>"
				+ (vote ? HudKit::Fmt("<span class=\"ksmall%s\" id=\"cn-drop-%d\" tip=\"Vote to drop\">Vote</span>", drop ? "" : " disabled", row) : std::string()) + "</div>" + past.Rml();
		}
		page.rml += "</div>";
		return page;
	}
	void Clear() {
		since.clear();
		wasActive.clear();
		goneSince.clear();
		history.clear();
		slowSince.clear();
	}

private:
	bool Slow(const Client& c, float now, bool behind) {
		if (!behind || !c.active || c.load < SLOW_LOAD) {
			slowSince.erase(c.id);
			return false;
		}
		return now - slowSince.try_emplace(c.id, now).first->second >= SLOW_S;
	}

	std::map<int, float> since;       // player -> first seen silent
	std::map<int, PingHistory> history;
	std::map<int, float> slowSince;   // player -> first seen holding the game back
	std::set<int> wasActive;          // players seen connected
	std::map<int, float> goneSince;   // player -> first seen disconnected after being connected
};

} // namespace KT1::Core::HudSession

#endif
