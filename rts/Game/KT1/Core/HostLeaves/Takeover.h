/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: the talk between the players who are left when the host is gone, and who becomes the next host.
// One object per player and takeover. The caller carries the messages, may lose or repeat them, and does what Decide says.
// Times in seconds, any clock that runs forward. No engine include. The design: game-build docs/net/HOST-LEAVES.md.

#ifndef KT1_CORE_HOSTLEAVES_TAKEOVER_H
#define KT1_CORE_HOSTLEAVES_TAKEOVER_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "Game/KT1/Core/HostLeaves/Journal.h"

namespace KT1::Core::HostLeaves {

constexpr float ASK_S = 0.1f;     // DESIGN: the question is repeated this often
constexpr float ANSWER_S = 3;     // DESIGN: how long to wait for a player who does not answer
constexpr float LEAD_S = 5;       // DESIGN: how long the chosen one has to take over: it may itself wait ANSWER_S, and have begun later
constexpr float JOIN_S = 5;       // DESIGN: how long the new host waits for those who answered to connect
constexpr float FRESH_S = 1;      // DESIGN: "I hear the host" counts this long after it was last said
constexpr float AHEAD_S = 6 * LEAD_S;   // DESIGN: how long a player tries to get into a match that the others play on

struct Member { int32_t id = -1; bool plays = true; };   // plays: false for an observer

struct Candidate { int32_t id = -1; bool plays = true; Position at; };

// Whether a, not b, becomes the host.
// DIFFERENT FROM THE ORIGINAL ON PURPOSE (coordinator, 2026-12-23): the original goes on from the earliest step that any of the
// others holds, because nobody there has played past it. Our clients play a step as soon as it arrives and cannot undo it, so the
// longest list counts and the others are filled up to it.
inline bool Before(const Candidate& a, const Candidate& b) {
	if (a.at != b.at) return a.at > b.at;
	if (a.plays != b.plays) return a.plays;
	return a.id < b.id;
}

// "I do not hear the host, and this is how far I am", or "I hear it". round: how many hosts the match has had, 1 for the first
struct Report { int32_t round = 1; Position at; bool hearsHost = false; };

// "I am the host of this round." at: the end of the old host's list, where the new one begins. gone: the new one has begun
struct Announcement { int32_t round = 2; Position at; bool gone = false; };

// Until the new host has begun, the old one may still be alive: one player who hears it stops the takeover.
class Takeover {
public:
	enum class Do : uint8_t {
		WAIT,        // ask on; the match halts
		RECONNECT,   // someone still hears the host, so this player's own line is broken: no takeover
		LEAD,        // announce it (Announce) every ASK_S, and start the server and begin when MayBegin says so
		FOLLOW,      // Host() leads: connect to it once it has begun
		LATE,        // the others went on without this player: it has played further than they had, or cannot reach their host
	};

	// others: everyone in the match but this player and the old host. at: this player's place. It must not grow by itself while the
	// takeover runs: the caller holds back what the old host still sends, and takes it in only after RECONNECT. When it plays on with the
	// old host after that, this object is used up: the next takeover needs a new one.
	Takeover(Member me, const std::vector<Member>& others, int32_t round, Position at, float now)
		: self{me.id, me.plays, at}, round(round), since(now) {
		for (const Member& m : others) if (m.id != me.id) members[m.id].plays = m.plays;
	}

	// true every ASK_S: send Mine() to everyone, or Announce() while this player leads
	bool AskNow(float now) {
		if (asked && now - *asked < ASK_S) return false;
		asked = now;
		return true;
	}
	Report Mine() const { return {round, self.at, hears}; }
	Announcement Announce() const { return {round + 1, self.at, begun}; }

	// the old host speaks to this player again. Too late once a new one has begun
	void HostBack() {
		if (begun || hostBegun) return;
		hears = true;
		Cancel();
	}
	// the new host has filled this player's list up to here
	void Filled(Position at) { self.at = std::max(self.at, at); }
	// The line to the new host never came up, or broke at once: the next one. Not that one again, whatever it says: its letters may come
	// through all the same, and it would be the best again and again. Only when others do play with it (ahead) is it tried once more.
	void HostFailed(float now) {
		if (host < 0 || host == self.id) return;
		members[host].unreached = true;
		if (ahead) ahead = now;
		Reopen(now);
	}
	// the one that leads has stopped to say so, or does not begin: the next one
	void HostSilent(float now) {
		if (host < 0 || host == self.id) return;
		Miss(members[host]);
		Reopen(now);
	}

	void Heard(int32_t from, const Report& r, float now) {
		const auto it = members.find(from);
		if (it == members.end() || r.round < round) return;
		if (r.round > round) {
			ahead = now;
			if (!aheadSince) aheadSince = now;
			return;
		}
		Peer& p = it->second;
		p.at = r.at;
		p.answered = !r.hearsHost;
		p.heardHost = r.hearsHost ? std::optional(now) : std::nullopt;
		if (begun || hostBegun) return;
		if (r.hearsHost) return Cancel();
		if (host != self.id || r.at <= self.at || p.unreached || p.missed >= CHANCES) return;
		p.failed = false;      // it has more than this player: it takes over
		Reopen(now);
	}

	// Someone says it is the new host. False: this player does not accept it and answers with its report (Mine). True is not yet a
	// place in the match: the new host checks this player's position again when it connects (Rounds).
	bool Announced(int32_t from, const Announcement& a) {
		const auto it = members.find(from);
		if (it == members.end() || a.round <= round || begun || hears) return false;
		Peer& p = it->second;
		if (p.unreached && !(a.gone && ahead)) return false;
		if (self.at > a.at) {
			late = late || (a.gone && host != self.id);   // one who already leads others goes on with them
			return false;
		}
		if (!a.gone && (p.missed >= CHANCES || std::any_of(members.begin(), members.end(), [](const auto& m) { return m.second.heardHost.has_value(); }))) return false;
		p.at = a.at;
		p.answered = true;
		p.failed = false;
		p.heardHost.reset();
		if (host >= 0 && host != from && !a.gone && (hostBegun || !Before(Of(from), Of(host)))) return false;
		hostBegun = a.gone || (hostBegun && host == from);
		host = from;
		joined.clear();
		return true;
	}

	Do Decide(float now) {
		if (hears) return Do::RECONNECT;
		if (late || (aheadSince && now - *aheadSince >= AHEAD_S && host < 0)) return Do::LATE;
		if (host >= 0) return host == self.id ? Do::LEAD : Do::FOLLOW;
		if (ahead && now - *ahead <= ANSWER_S) return Do::WAIT;   // the others have a new host already: it will announce itself
		bool alive = false;
		for (auto& [_, p] : members) {
			if (p.heardHost && now - *p.heardHost > FRESH_S) p.heardHost.reset();
			alive = alive || p.heardHost;
		}
		if (alive) {
			since = now;       // the three seconds begin when the last of them has lost the host too
			return Do::RECONNECT;
		}
		const bool all = std::all_of(members.begin(), members.end(), [](const auto& m) { return m.second.answered || m.second.Out(); });
		if (!all && now - since < ANSWER_S) return Do::WAIT;
		if (chosen >= 0 && now - chosenAt >= LEAD_S) Miss(members[chosen]);   // it fell silent: the next one
		const int32_t best = Best();
		if (best == self.id) {
			host = self.id;
			ledSince = now;
			return Do::LEAD;
		}
		if (best != chosen) chosenAt = now;
		chosen = best;
		return Do::WAIT;
	}
	int32_t Host() const { return host; }

	// For the one who leads: a player has connected and has been filled up; whether the match may go on; it goes on.
	void Joined(int32_t id) { joined.insert(id); }
	bool MayBegin(float now) const {
		if (host != self.id) return false;
		if (now - ledSince >= JOIN_S) return true;
		return std::all_of(members.begin(), members.end(), [this](const auto& m) { return !m.second.answered || m.second.Out() || joined.contains(m.first); });
	}
	void Begin() { begun = true; }
	// Its game stood still, or was still loading, while it should have begun. The others may have given it up and gone on, so it asks
	// them once more: a second host next to theirs would split the match.
	bool Overdue(float now) const { return host == self.id && !begun && now - ledSince >= LEAD_S + JOIN_S - ANSWER_S; }
	void AskAgain(float now) {
		for (auto& [_, p] : members) p.answered = false;
		Reopen(now);
		since = now;
	}

private:
	struct Peer {
		bool plays = true, answered = false;
		bool failed = false;              // it was to lead, and did not. Until it is heard again, and no more than CHANCES times
		bool unreached = false;           // this player could not connect to its server: nothing it says changes that
		int missed = 0;
		Position at;
		std::optional<float> heardHost;   // when it last said that it hears the host
		bool Out() const { return failed || unreached; }
	};
	Candidate Of(int32_t id) const {
		if (id == self.id) return self;
		const Peer& p = members.at(id);
		return {id, p.plays, p.at};
	}
	int32_t Best() const {
		Candidate best = self;
		for (const auto& [id, p] : members) if (p.answered && !p.Out() && Before(Of(id), best)) best = Of(id);
		return best.id;
	}
	static void Miss(Peer& p) {
		p.failed = true;
		++p.missed;
	}
	void Reopen(float now) {
		host = chosen = -1;
		hostBegun = false;
		since = now - ANSWER_S;   // no second wait: the others are known
		joined.clear();
	}
	// the old host is alive. When it is gone after all, everyone is asked again, and has all its chances
	void Cancel() {
		host = chosen = -1;
		joined.clear();
		for (auto& [_, p] : members) {
			p.failed = false;
			p.missed = 0;
		}
	}

	static constexpr int CHANCES = 2;   // DESIGN: how often one may be chosen and then not lead, so that the match never waits for ever
	Candidate self;
	int32_t round;
	float since, chosenAt = 0, ledSince = 0;
	std::optional<float> asked;               // the last question
	std::optional<float> ahead, aheadSince;   // when someone last, and first, spoke of a later round: the others play on
	std::map<int32_t, Peer> members;
	std::set<int32_t> joined;
	int32_t chosen = -1, host = -1;   // the one this player waits for; the one that has taken over
	bool hears = false, begun = false, late = false;
	bool hostBegun = false;           // the one it follows has begun
};

// Where each host's list ended. A player who comes late, still at an earlier round, may join if it has not played past the end of its
// own round: up to there its list is the same as everyone's.
class Rounds {
public:
	explicit Rounds(int32_t current): current(current) {}   // the round that is played now: it has no end yet
	void Ended(int32_t round, Position at) { ends.emplace(round, at); }
	bool MayJoin(int32_t round, Position at) const {
		if (round >= current) return round == current;
		const auto it = ends.find(round);
		return it != ends.end() && at <= it->second;        // no end known for it: it may have played past that
	}

private:
	int32_t current;
	std::map<int32_t, Position> ends;
};

} // namespace KT1::Core::HostLeaves

#endif
