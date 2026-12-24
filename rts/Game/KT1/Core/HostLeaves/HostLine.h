/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: one player's side of the line to the host, from joining to the end of the match. It keeps the list and the
// copies of the player's orders, notices that the host is gone, talks with the others, and says what to do: join the new host, or
// start the server. The engine side (Host/HostLeaves.h) carries the bytes and does it. Times in seconds, any clock that runs
// forward. No engine include. The design: game-build docs/net/HOST-LEAVES.md.

#ifndef KT1_CORE_HOSTLEAVES_HOSTLINE_H
#define KT1_CORE_HOSTLEAVES_HOSTLINE_H

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/HostLeaves/Journal.h"
#include "Game/KT1/Core/HostLeaves/Notice.h"
#include "Game/KT1/Core/HostLeaves/OrderCopies.h"
#include "Game/KT1/Core/HostLeaves/Takeover.h"
#include "Game/KT1/Core/HostLeaves/Wire.h"

namespace KT1::Core::HostLeaves {

using Raw = std::vector<uint8_t>;

// What a player who drops out needs to find the match again after the host has changed. Kept in a file (Text, MemoryOf).
struct Memory {
	uint64_t key = 0;
	int32_t me = -1;
	std::string name;
	std::vector<Address> hosts, others;   // every host the match has had, the first one first; the players
};
std::string Text(const Memory& m);
std::optional<Memory> MemoryOf(const std::string& text);

constexpr float FOREVER_S = 1e9f;             // DESIGN: a timeout that is switched off
constexpr float Limit(int seconds) { return seconds > 0 ? static_cast<float>(seconds) : FOREVER_S; }

class HostLine {
public:
	struct Rules {
		float limitS = 0;          // a player silent this long is dropped (MatchGuard/Guard.h DropAfter, or the engine's timeout)
		float loadingLimitS = 0;   // the same while the match loads
		float voteS = 0;           // a silent host may be voted out after this (HudSession/Eject.h VoteDelay)
		// matchS: the time the match's setup gives a silent player (MatchGuard/Guard.h PeerTimeout), before the start as after it
		// (rr-051); 0: it gives none, and the engine's two hold
		static Rules Of(int matchS, int engineS, int engineLoadingS, float voteS) {
			return {Limit(matchS > 0 ? matchS : engineS), Limit(matchS > 0 ? matchS : engineLoadingS), voteS};
		}
	};
	struct Out { Address to; Raw bytes; };
	enum class Take : uint8_t {
		PASS,   // for the game
		EAT,    // for this code only
		STOP,   // the host has left: read no further
	};
	enum class Do : uint8_t {
		NOTHING,
		FOLLOW,     // give the old line up, make a new one to At() and send Hello() on it, before anything else
		LEAD,       // Rest() if Fresh(), then start the server from List(), Known() and Left(); this player's own line goes to it
		LOST,       // the others have gone on from an earlier place: the match is over for this player
		REDIRECT,   // a player who comes back: the host is now at At(), join there like any player
	};

	HostLine(std::string version, Address host, Rules rules, float now);
	void Setup(Rules r) { rules = r; }                 // once the match's options are known
	void Remembered(const Memory& m);                  // from an earlier run of this player's game, if the host was the same

	// the line. Halted: nothing may be read from it, the match stands still
	bool Halted() const { return lost || (takeover && !joining); }
	Take Read(Bytes message, float now);              // each message, as it is taken to be played
	bool Sent(Bytes message, float now);              // each message of this player. False: do not send it (kept, or for the others)
	std::vector<Raw> Again();                          // when the match goes on: what must be sent now, or once more, in this order
	void Heard(float now);                            // anything came in on the line
	void Closed(float now);                           // the system says that the other end's port is closed

	// straight from another player
	void Letters(const Address& from, Bytes datagram) { if (IsLetter(datagram)) inbox.push_back({from, Raw(datagram.begin(), datagram.end())}); }
	std::vector<Out> Mail() { return std::exchange(out, {}); }   // to send now

	// often. canLead: this process can start a server now (it has loaded the match)
	Do Update(float now, bool canLead);
	const Address& At() const { return hostAt; }
	Raw Hello() const;

	void Over() { over = true; takeover.reset(); joining.reset(); }   // the match is decided: a host that leaves now takes nothing with it
	// Whether this code looks after a silent host. False: no table yet, or only this player's own line is broken; the engine's
	// timeout ends its match as before.
	bool Handles() const { return !over && !lost && Able() && !ownLineBroken; }
	bool Hosting() const { return hosting; }
	// seconds without a word from this player, once that is long enough to tell: the host only, who reports on all the others but not on itself
	float Silence(int32_t player, float now) const {
		if (hosting || !Able() || player != table->host) return 0;
		const float quiet = notice.Silence(now);
		return quiet >= QUIET_S ? quiet : 0;
	}

	// After LEAD, when the match had not begun for this player: it has more of the list in hand than it has played (Rest: all that,
	// in order), and then needs the whole list from its own server, like the others
	bool Fresh() const { return fresh; }
	void Rest(Bytes message) { list.Add(message); }
	const Journal& List() const { return list; }
	void DropList() { list = {}; }                     // the new server has it now
	const std::optional<Table>& Known() const { return table; }
	int32_t Me() const { return me; }
	int32_t Left() const { return left; }              // the host that is gone, after LEAD
	float PausedFor(float now) const { return now - pausedAt; }        // since the last pause began or ended
	std::size_t OrdersDropped() const { return copies.Dropped(); }     // too many waited: a new host will never get these
	Gone Why() const { return why; }
	std::optional<Memory> ToRemember(const std::string& name);   // when it has changed

private:
	struct Mailed { Address from; Raw bytes; };
	struct Kept { Raw bytes; bool held = false; };

	bool Able() const { return table && me >= 0 && me != table->host && table->Find(me) != nullptr; }
	Position Place() const { return list.End().Begun() ? list.End() : Position{}; }
	Address AddressOf(int32_t id) const;
	Take Ours(Line kind, Bytes body, float now);
	void Begin(float now);
	void Open(const Address& from, const Letter& l, float now);
	void Reported(const Letter& l, float now);
	void Announced(const Letter& l, float now);
	void ShowSelf(int32_t to, int32_t itsRound);
	void Post(int32_t to, Letter l);
	void PostAll(const Letter& l);
	Letter Mine(bool hears) const;
	std::set<int32_t> Voters() const;
	Do Talk(float now, bool canLead);
	void Lead();
	Do Seek(float now);

	std::string version;
	Address hostAt;
	Rules rules;
	Notice notice;
	float started, updated;
	int32_t me = -1, round = 1, left = -1;
	Gone why = Gone::NO;
	std::optional<Table> table;
	Journal list;
	OrderCopies copies;
	std::map<uint8_t, Kept> early;           // what a player says once, when it has loaded: a new host may not have heard it
	std::vector<Raw> withheld;               // not sent because the match stood still; for the same host, if it is back
	std::map<int32_t, Address> learned;      // where the others' letters come from
	std::optional<Takeover> takeover;
	std::optional<float> joining;           // since when this player waits for the new host's table
	float announcedAt = 0, followedSince = 0, pausedAt = 0, letterAt = -1e9f, votedAt = -1e9f, soughtAt = -1e9f;
	bool begunThere = false, joinHeard = false, hostBack = false, ownLineBroken = false;
	bool voted = false, again = false, sameHost = false, hosting = false, fresh = false, over = false, lost = false, toRemember = false, redirect = false;
	std::optional<Memory> seeking;
	std::vector<Address> hosts;
	std::vector<Mailed> inbox;
	std::vector<Out> out;
};

// For the new server: a place in the match, as it stands when somebody says "I am player `id`" (Join). Every player knows the match's
// key and all the numbers, so that alone gives nobody a place: its owner must have left it, or fallen silent, or it is the owner's address.
struct Seat {
	bool waiting = false;   // its owner has not come over from the old host yet
	bool open = false;      // nobody is connected there
	float quietS = 0;       // seconds since anything came from the one who is
	Address at;
};
inline bool MayTake(const Seat& seat, const Address& from) {
	return seat.waiting || seat.open || seat.quietS >= QUIET_S || (from.Known() && seat.at == from);
}

// For the new server: f(message) for each of `messages` that a player who has played up to `from` still misses. The rule of
// Journal::After, for a list kept in another form: bytes(message) gives the bytes. False: `from` is no place in it.
template<class Messages, class Get, class F> bool Missing(const Messages& messages, Get&& bytes, Position from, F&& f) {
	Position place;
	if (!from.Begun()) from = {};
	bool found = from == place;
	for (const auto& m : messages) {
		const Bytes b = bytes(m);
		if (b.empty() || !Listed(b[0])) continue;
		if (found) f(m);
		else {
			place = place.Next(b);
			found = place == from;
			if (place > from && !found) return false;
		}
	}
	return found;
}

} // namespace KT1::Core::HostLeaves

#endif
