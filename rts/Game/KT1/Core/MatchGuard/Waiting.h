/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Whom the match waits for: every player before it starts, and a player who stopped answering while it runs. No engine include.

#ifndef KT1_MATCH_WAITING_H
#define KT1_MATCH_WAITING_H

namespace KT1::Core::MatchGuard {

// One place in the start script, as the server sees it before the match.
struct Seat {
	bool connected = false;   // a connection was made, now or earlier
	bool loaded = false;      // in the game, past loading
	bool gone = false;        // left, timed out or voted out
	bool plays = false;       // no observer, and its army is in use
	bool ready = false;       // start position chosen
};
enum class StartVote { Waits, Absent, Ready };

// PARITY (rr-051): the start waits until every client is ready, and an ejected client counts as ready (faf-re
// net/CClientManagerImpl.cpp:1002-1014, net/CClientBase.cpp:866-874). There is no time after which it goes without one.
// Absent: nobody to wait for, but no player either; a server with only those does not start.
inline StartVote Start(const Seat& s, bool replay) {
	if (s.gone) return StartVote::Absent;
	if (!s.connected || !s.loaded) return StartVote::Waits;
	return s.plays && !s.ready && !replay ? StartVote::Waits : StartVote::Ready;
}

} // namespace KT1::Core::MatchGuard

#endif
