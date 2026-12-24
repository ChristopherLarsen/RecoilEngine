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
	// alone: nobody else is connected, as players or observers
	bool replay = false, solo = false, observer = false, alone = false, gameOver = false, paused = false, mine = false;
	float allowance = std::numeric_limits<float>::infinity(), used = 0.0f, elapsed = 0.0f;
};

inline bool CanPause(const PauseState& s) {
	if (s.replay) return !s.paused;
	if (s.gameOver || s.paused) return false;
	if (s.alone) return true;   // the watcher of an all-AI match holds its only controls
	if (s.observer) return false;
	return s.solo || s.allowance - s.used > 0.0f;
}

// may resume; otherwise the whole seconds still to wait, when there is a wait
struct Resume { bool ok = false; std::optional<int> wait; };
inline Resume CanResume(const PauseState& s) {
	if (s.replay || s.alone || s.mine || (s.solo && !s.observer)) return {true, std::nullopt};
	// PARITY (UI8b): an observer waits as another player does: it has a command source of its own (faf-re net/CLobby.cpp:3497-3498,
	// with no pauses to spend) and lua.nx2 lua/ui/game/pause.lua:77-100 makes no exception for it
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
	bool missing = false;   // rr-051: before the start, not in the game yet: ping counts how long it has not connected, 0 while it loads

	bool Playing() const { return active && !self && !observer; }
	bool Droppable() const { return !self && (Playing() || missing); }
	bool MayGo() const { return votable && Droppable(); }   // the one at this screen may vote it out
};

constexpr float SLOW_LOAD = 0.75f;    // GameServer::LagProtection target in most-loaded mode
constexpr float VOTE_RETRY_S = 5.0f;  // A rejected command has no server notice.
constexpr float SLOW_PACE = 0.9f;     // PLACEHOLDER: the game runs this far under its set speed
constexpr float GONE_S = 10.0f;       // PLACEHOLDER: seconds the overlay stays open naming a peer that just disconnected (18-109)
constexpr float SLOW_S = 5.0f;        // PLACEHOLDER: seconds of both before the overlay names the computer

// what other parts of the interface ask of the overlay
struct ConnectionAsk {
	static inline bool open = false;       // the game menu asked for the window
};
// Seconds without a word from the host. The connection only tells whether it has been longer than SILENT_S, so count on from there.
struct HostQuiet {
	std::optional<float> since;
	float Seconds(bool silent, float now) {
		if (!silent) since.reset();
		else if (!since) since = now - SILENT_S;
		return since ? now - *since : 0.0f;
	}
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
	bool RequestVote(int id, float now) {
		const auto [it, fresh] = ballots.try_emplace(id, Ballot{now});
		if (!fresh && !it->second.Retry(now)) return false;
		it->second.sent = now;
		return true;
	}

	// The server's count of a vote, "Ann voted to drop Bob (1 of 2)": the window names who asked. Only the count of our own outstanding
	// vote changes Pending to Voted. True: the page changes. PARITY: lua.nx2 lua/ui/dialogs/disconnect.lua:172-181 (Ejected by)
	bool ConfirmVote(std::string_view line, const std::vector<Client>& clients) {
		if (!line.ends_with(')')) return false;
		for (const auto& by: clients) {
			if (!line.starts_with(by.name + VOTED)) continue;
			for (const auto& c: clients) {
				const auto prefix = by.name + VOTED + c.name + " (";
				if (!line.starts_with(prefix) || !c.Droppable()) continue;
				const auto tally = line.substr(prefix.size(), line.size() - prefix.size() - 1);
				const auto of = tally.find(" of ");
				const auto digits = [](std::string_view s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string_view::npos; };
				if (of == std::string_view::npos || !digits(tally.substr(0, of)) || !digits(tally.substr(of + 4))) continue;
				auto& asked = askers[c.id];
				asked.tally = tally;
				bool changes = asked.who.insert(by.id).second;
				if (const auto own = ballots.find(c.id); by.self && own != ballots.end() && !own->second.counted) changes = own->second.counted = true;
				return changes;
			}
		}
		return false;
	}

	// behind: the game is running under its set speed
	// hostQuiet: seconds since anything came from the host; the others' figures come through it, so then none of them is known
	ConnectionPage Render(const std::vector<Client>& clients, float now, float grace, bool behind = false, bool paused = false, float hostQuiet = 0.0f) {
		ConnectionPage page;
		const auto lapsed = [&](const auto& entry) {   // it answers again, or it is gone
			return std::none_of(clients.begin(), clients.end(), [&](const Client& c) {
				return c.id == entry.first && c.Droppable() && c.ping >= grace;
			});
		};
		std::erase_if(ballots, lapsed);
		std::erase_if(askers, lapsed);
		// The HUD can omit a disconnected slot entirely. Time outside the
		// player list must not count as a sustained slowdown on rejoin.
		std::erase_if(slowSince, [&](const auto& entry) {
			return entry.second > now || std::none_of(clients.begin(), clients.end(),
				[&](const Client& c) { return c.id == entry.first; });
		});
		float peak = SLOW_LOAD;
		for (const auto& c: clients)
			if (c.active && !c.observer && c.ping < SILENT_S) peak = std::max(peak, c.load);
		page.rml = "<div class=\"dlg-title\">Connection</div>";
		if (hostQuiet >= SILENT_S) {
			++page.lagging;
			page.rml += HudKit::Fmt("<div class=\"cn-lag\">No answer from the host, %d s</div>", static_cast<int>(std::floor(hostQuiet)));
		}
		page.rml += "<div id=\"cn-clients\" style=\"max-height: 280dp; overflow-y: auto;\">";
		int row = 0;
		for (const auto& c: clients) {
			++row;
			const bool silent = (c.Playing() || c.missing) && c.ping >= SILENT_S;
			// ReportPing sends the actual wall-time silence. Local UI time may run
			// ahead of the host or miss the start of a new silent interval.
			const float seconds = silent ? c.ping : 0.0f;
			const bool vote = c.MayGo();
			const auto ballot = ballots.find(c.id);
			const bool retry = ballot != ballots.end() && ballot->second.Retry(now);
			const bool drop = vote && silent && seconds >= grace && (ballot == ballots.end() || retry);   // also in a pause: the original's window knows none
			const char* label = "Vote";
			const char* tip = "Vote to drop";
			if (retry) {
				label = "Retry";
				tip = "No confirmation received";
			} else if (ballot != ballots.end()) {
				label = ballot->second.counted ? "Voted" : "Pending";
				tip = ballot->second.counted ? "Vote counted" : "Waiting for server";
			}
			auto& past = history[c.id];
			if (c.active) past.Add(c.ping);
			past.longest = std::max(past.longest, seconds);
			const bool slow = Slow(c, now, behind && !paused && !silent && !c.observer && c.load >= peak);
			// PARITY (18-109, UpdateDisconnectDialog): a live peer that drops out opens the dialog and names who left
			bool gone = false;
			if (c.active) {
				wasActive.insert(c.id);
				goneSince.erase(c.id);  // a later disconnect gets a fresh notice
			} else if (!c.dead && wasActive.count(c.id) != 0) gone = now - goneSince.try_emplace(c.id, now).first->second < GONE_S;
			page.lagging += silent || slow || gone;
			page.canDrop.push_back(drop);
			const std::string state = c.missing && silent ? HudKit::Fmt("<span class=\"cn-lag\">not connected, %d s</span>", static_cast<int>(std::floor(seconds)))
				: !c.active ? "<span class=\"cn-gone\">not connected</span>"
				: silent ? HudKit::Fmt("<span class=\"cn-lag\">silent %d s</span>", static_cast<int>(std::floor(seconds)))
				: slow ? std::string("<span class=\"cn-lag\">slow computer</span>")
				: HudKit::Fmt("%d ms", static_cast<int>(std::floor(c.ping * 1000.0f)));   // DESIGN: milliseconds
			const std::string highlight = !c.active ? " cn-gone" : silent || slow ? " cn-lag" : "";
			page.rml += "<div class=\"cn-row\"><span class=\"cn-name" + highlight + "\">" + HudKit::Esc(c.name)
				+ (c.dead ? " (defeated)" : c.observer ? " (observer)" : "")
				+ "</span><span class=\"cn-state\">" + state + "</span>"
				+ (vote ? HudKit::Fmt("<span class=\"ksmall%s\" id=\"cn-drop-%d\" tip=\"%s\">%s</span>", drop ? "" : " disabled", row, tip, label) : std::string()) + "</div>" + Askers(c.id, clients) + past.Rml();
		}
		page.rml += "</div>";
		return page;
	}
	void Clear() {
		ballots.clear();
		askers.clear();
		wasActive.clear();
		goneSince.clear();
		history.clear();
		slowSince.clear();
	}

private:
	static constexpr const char* VOTED = " voted to drop ";   // GameServer.cpp, KT1EjectVote

	std::string Askers(int id, const std::vector<Client>& clients) const {
		const auto it = askers.find(id);
		if (it == askers.end()) return {};
		std::string names;
		for (const auto& c: clients)
			if (c.active && it->second.who.count(c.id) != 0) names += (names.empty() ? "" : ", ") + HudKit::Esc(c.name);
		return names.empty() ? names : "<div class=\"cn-stats\">Voted to drop: " + names + " (" + it->second.tally + ")</div>";
	}
	bool Slow(const Client& c, float now, bool behind) {
		if (!behind || !c.active || c.load < SLOW_LOAD) {
			slowSince.erase(c.id);
			return false;
		}
		return now - slowSince.try_emplace(c.id, now).first->second >= SLOW_S;
	}

	struct Ballot {
		float sent;
		bool counted = false;
		bool Retry(float now) const { return !counted && now - sent >= VOTE_RETRY_S; }
	};
	struct Asked { std::set<int> who; std::string tally; };   // tally: "1 of 2"
	std::map<int, Ballot> ballots;
	std::map<int, Asked> askers;      // the player to drop -> who asked, as the server told it
	std::map<int, PingHistory> history;
	std::map<int, float> slowSince;   // player -> first seen holding the game back
	std::set<int> wasActive;          // players seen connected
	std::map<int, float> goneSince;   // player -> first seen disconnected after being connected
};

} // namespace KT1::Core::HudSession

#endif
