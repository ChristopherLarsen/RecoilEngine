/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the match end (game_end.lua: REQ CMD-013, MCH-002, MCH-020): defeat, victory, draw, recall votes, resignation.
// The armies and their units are asked of a World; what others hear of is told to it in the Lua's order. No engine include.

#ifndef KT1_CORE_MATCHEND_H
#define KT1_CORE_MATCHEND_H

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::MatchEnd {

// PARITY: 01-019, MCH-002 R7. A confirmed departure ends control immediately.
// NETMSG_PLAYERLEFT from GameServer: 0 connection lost, 1 quit, 2 kicked.
// A later departure must not shorten another army's pending reconnect window.
inline int32_t DepartureWait(uint8_t reason, bool alreadyWaiting, int32_t reconnectSteps) {
	return !alreadyWaiting && (reason == 1 || reason == 2) ? 0 : reconnectSteps;
}

// Does a player of an army command it now, or (ever) did they? One who gave the army up and watches did (RR-2).
inline bool CommandsNow(bool connected, bool spectator) { return connected && !spectator; }
inline bool CommandedEver(bool spectator, bool startedAsPlayer) { return !spectator || startedAsPlayer; }

inline int32_t DisconnectSeconds(std::string_view value) {
	// 15-056: the three lobby choices plus the older registry's delays.
	for (const int32_t seconds : {0, 10, 30, 60, 90, 120})
		if (value == std::to_string(seconds)) return seconds;
	return 90;
}

constexpr uint32_t SAVE_VERSION = 1;          // DESIGN: the save's format
constexpr int32_t NEVER = INT32_MAX;          // DESIGN: the Lua's math.huge
// PARITY:MR2 (lua.nx2 VictoryConditionFactory.lua:25-43): what keeps a beaten army in Supremacy is the original's ENGINEER
// category: our target class "maker", and the deputies, which are engineers there. A carrier or a giant that builds is none.
inline bool KeepsArmy(std::string_view targetClasses, std::string_view ecoCode) {
	constexpr std::string_view MAKER = "maker", DEPUTY = "T3-LAND-DEPUTY";
	if (ecoCode.substr(0, DEPUTY.size()) == DEPUTY) return true;
	while (!targetClasses.empty()) {
		const size_t comma = targetClasses.find(',');
		if (targetClasses.substr(0, comma) == MAKER) return true;
		if (comma == std::string_view::npos) break;
		targetClasses.remove_prefix(comma + 1);
	}
	return false;
}

enum UnitKind : int32_t { COMMAND = 1, STRUCTURE = 2, BUILDER = 4, WALL = 8 };   // DESIGN: the bits of Kinds

// MCH-020 R1: deputies leave with their commanders. They do not count as
// command units for any other purpose, including the command victory mode.
inline bool LeavesOnRecall(int32_t kind, std::string_view code) {
	return (kind & COMMAND) != 0 || code.starts_with("T3-LAND-DEPUTY-");
}

struct Values {
	int32_t check = 1, confirm = 0, endDelay = 0, grace = 0, keep = 0;                     // steps
	float voteWindow = 0, firstRequest = 0, requesterWait = 0, teamWait = 0;               // steps
	int32_t unanimousMax = 0, largeNo = 0;
	bool recallForbidden = false;
	template<class A> void Walk(A& a) { a(check, confirm, endDelay, grace, keep, voteWindow, firstRequest, requesterWait, teamWait, unanimousMax, largeNo, recallForbidden); }
};
struct Vote {
	int32_t requester = 0;
	std::vector<int32_t> set;
	std::set<int32_t> yes, no;
	float endFrame = 0;
	std::string allies;
	template<class A> void Walk(A& a) { a(requester, set, yes, no, endFrame, allies); }
};
struct Proposal {
	std::vector<int32_t> set, winners;
	int32_t frame = 0;
	template<class A> void Walk(A& a) { a(set, winners, frame); }
};
struct State {
	Values values;
	std::vector<int32_t> kinds;        // by unit def id: UnitKind bits
	std::set<int32_t> inPlay, resigned, offers, recalling;
	std::map<int32_t, int32_t> defeatedAt;
	std::map<int32_t, int32_t> leaving;   // 15-056: an abandoned army -> the step its disconnect delay runs out
	std::map<int32_t, std::string> defeatHow;
	std::optional<Proposal> proposal;
	std::optional<int32_t> endingAt, drawAt;
	std::vector<Vote> votes;
	std::map<int32_t, float> ownWait, teamWait;
	std::map<int32_t, bool> human;     // test overrides
	std::string mode = "command";
	bool oneSide = false, test = false;
	template<class A> void Walk(A& a) {
		a(values, kinds, inPlay, resigned, offers, recalling, defeatedAt, leaving, defeatHow, proposal, endingAt, drawAt, votes, ownWait, teamWait, human, mode, oneSide, test);
	}
};

class World {
public:
	virtual ~World() = default;
	virtual std::vector<int32_t> Teams() const = 0;                       // ascending, without the neutral one
	virtual bool HasAI(int32_t team) const = 0;
	virtual int32_t AllyTeam(int32_t team) const = 0;
	virtual bool Allied(int32_t a, int32_t b) const = 0;                  // both ways
	virtual bool AlliedVictory(int32_t team) const = 0;                   // this army's own consent, saved with its team
	virtual bool Civilian(int32_t team) const = 0;
	virtual bool TeamsLocked() const = 0;                                 // the match option team_lock
	virtual bool AnyBuilt(int32_t team, int32_t any, int32_t never) const = 0;   // a built unit of any of the kinds (0: any kind) and none of `never`
	virtual bool WaitingToShare(int32_t) const { return false; }
	virtual void DestroyAll(int32_t team) = 0;
	virtual bool ReplaceByAI(int32_t) { return false; }
	virtual void Depart(int32_t team) = 0;                                // the command units leave: no wreck, no blast
	virtual void KillTeam(int32_t team) = 0;
	virtual void Param(int32_t team, const char* key, const std::string& value) = 0;
	virtual void Param(int32_t team, const char* key, float value, bool all) = 0;
	virtual void Log(const std::string& text) = 0;
	virtual void Say(const std::string& text) = 0;
	virtual void Event(const char* kind, int32_t f, int32_t team) = 0;    // team -1: none
	virtual void EventSet(const char* kind, int32_t f, const std::string& set) = 0;
	virtual void Defeated(int32_t team, int32_t f) = 0;
	virtual void Over(const std::vector<int32_t>& winners, const std::string& how) = 0;
};

class Book {
public:
	Book(State& state, World& world) : s(state), w(world) {}
	void Begin(const std::string& mode);                                 // the match's armies
	void Reset();
	void RestoreParticipants();
	bool SetAlliedVictory(int32_t team, bool on, bool locked);
	bool Human(int32_t team) const;
	std::string EndHow(const std::vector<int32_t>& winners) const;
	const char* Draw(int32_t team, bool on, int32_t f);                  // nullptr: done, else why not
	const char* Refusal(int32_t team, float f) const;                    // nullptr: it may be requested
	const char* RequestRecall(int32_t team, int32_t f);
	const char* Cast(int32_t team, bool yes, int32_t f);
	// a player's message to the rule; false: not one of the match end's (MCH-002 R7: there is no resignation, a player leaves)
	bool Message(int32_t team, const std::string& verb, const std::string& rest, int32_t f);
	bool Resign(int32_t team);                                           // the dev checks' door only, no player's message reaches it
	bool Leave(int32_t team, int32_t f, int32_t wait = 0);               // MCH-002 v6 R7: every player of it has left; out after `wait` steps (15-056)
	bool Return(int32_t team);                                           // 15-056: a player of a leaving army is back in time
	bool Leaving(int32_t team) const { return s.leaving.count(team) > 0; }
	void Frame(int32_t f, bool common, bool alliedVictory);
	std::vector<int32_t> InPlay() const { return {s.inPlay.begin(), s.inPlay.end()}; }

	void EndAt(int32_t at, int32_t f);                    // a test: the match is ending from now and ends at step `at` (MCH-006-E)
private:
	bool AllHuman() const;
	bool AllOffered() const;
	std::vector<int32_t> LivingTeam(int32_t team) const;
	Vote* VoteOf(int32_t team) const;
	std::string AlliesOf(const std::vector<int32_t>& set) const;
	void PublishVote(const Vote& v, bool open);
	void Depart(const std::vector<int32_t>& set);
	void CloseVote(size_t i, int32_t f, const char* result);
	void EvaluateVotes(int32_t f);
	void Abandon(int32_t t, int32_t f);
	void Defeat(int32_t t, int32_t f, const char* why);
	void Over(const std::vector<int32_t>& winners, const std::string& how);
	bool Qualifies(int32_t team) const;
	void CheckDraw(int32_t f);
	void DrawStep(int32_t f);
	void Grace(int32_t f);
	void Leavers(int32_t f);
	void Lost(int32_t f, bool common);
	void Victory(int32_t f, bool alliedVictory);
	State& s;
	World& w;
};

} // namespace KT1::Core::MatchEnd

#endif
