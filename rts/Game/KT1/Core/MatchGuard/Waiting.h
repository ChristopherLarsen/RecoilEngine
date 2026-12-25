/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Whom the match waits for: every player before it starts, and a player who stopped answering while it runs. No engine include.

#ifndef KT1_MATCH_WAITING_H
#define KT1_MATCH_WAITING_H

namespace KT1::Core::MatchGuard {

constexpr float STALL_S = 1.0f;   // DESIGN: wall seconds. The original has 0.5 s of steps under way (net_Lag, faf-re console/CConCommand.cpp:114); ours counts the way there and back too

// PARITY (rr-046): a step runs nowhere until every client has answered for it, so a client who stops answering stops the match for
// everybody (faf-re net/CClientManagerImpl.cpp:968-990, net/CClientBase.cpp:985-1014). sent, answered: steps; speed: game speed.
inline bool Behind(int sent, int answered, int stepsPerSecond, float speed) {
	return static_cast<float>(sent - answered) >= STALL_S * static_cast<float>(stepsPerSecond) * (speed > 1.0f ? speed : 1.0f);
}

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

// Whether everybody waits for this player when it does not answer: then its silence is shown and the others may drop it. Before the
// start: whoever is not in the game yet, an observer too. In the match: a player, but not one who came back and still catches up.
// DESIGN: an observer does not hold a running match, since ours lets strangers watch; in the original an observer does.
inline bool Awaited(const Seat& s, bool started, bool catchesUp) {
	if (s.gone) return false;
	return s.loaded ? s.plays && !catchesUp : !started;
}

// The seconds a connected player's line may be quiet before the server drops it, 0: the engine's own limits. dropS: what the match's
// disconnect delay gives. PARITY (rr-051): the same time before the start as in the match (lua.nx2 lua/ui/dialogs/disconnect.lua:102-126
// knows no difference); the engine's limit there is 30 s, with no word to the others.
inline int LineLimit(const Seat& s, bool started, int dropS) {
	return !s.gone && (s.loaded || (s.connected && !started)) ? dropS : 0;
}

// One place in the match as a player's own machine sees it before the start.
struct Place {
	bool arrived = false;     // its machine has loaded (the server passed its name on)
	bool plays = false;       // no observer
	bool ready = false;       // start position chosen
	bool recorded = false;    // from a recording: nobody to wait for
};

// PARITY (rr-028): the panel "waiting for other players" stands from this machine's own arrival until everyone is ready, an observer
// too (faf-re sim/CWldSession.cpp:14740-14782, WLD_DoPostInitializing and WLD_DoWaiting; lua.nx2 lua/ui/game/gamemain.lua:521-535).
// It is all the original shows then: no list of players and no countdown. own: the index of this machine's place.
template<typename Places>
inline bool ShowsWait(const Places& places, int own) {
	if (own < 0 || own >= static_cast<int>(places.size()) || !places[own].arrived) return false;
	for (int i = 0; i < static_cast<int>(places.size()); ++i) {
		const Place& p = places[i];
		if (i != own && !p.recorded && (!p.arrived || (p.plays && !p.ready))) return true;
	}
	return false;
}

} // namespace KT1::Core::MatchGuard

#endif
