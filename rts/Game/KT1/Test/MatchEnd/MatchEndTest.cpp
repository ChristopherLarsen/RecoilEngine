/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchEnd core cases (LUA-FREE S27): game_end.lua's rules, by hand from the Lua.

#include <algorithm>
#include <map>
#include <string>

#include "Game/KT1/Core/MatchEnd/MatchEnd.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Relations/Relations.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

namespace {
using namespace KT1::Core::MatchEnd;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;

struct Fake final : World {
	std::vector<int32_t> teams{0, 1, 2};
	std::set<int32_t> alive{0, 1, 2}, ai, civilians;
	std::set<std::pair<int32_t, int32_t>> friends;
	std::map<int32_t, int32_t> kinds;
	std::string told;
	std::vector<int32_t> Teams() const override { return teams; }
	bool HasAI(int32_t t) const override { return ai.count(t) > 0; }
	int32_t AllyTeam(int32_t t) const override { return t; }
	bool Allied(int32_t a, int32_t b) const override { return a == b || friends.count({a, b}) > 0 || friends.count({b, a}) > 0; }
	bool AlliedVictory(int32_t t) const override { return nums.at({t, "mch_allied_victory"}) == 1; }
	bool Civilian(int32_t t) const override { return civilians.count(t) > 0; }
	bool locked = true;
	bool TeamsLocked() const override { return locked; }
	bool AnyBuilt(int32_t t, int32_t any, int32_t never) const override {
		const int32_t flags = kinds.contains(t) ? kinds.at(t) : COMMAND;
		return alive.contains(t) && (any == 0 || (flags & any) != 0) && (flags & never) == 0;
	}
	bool pendingShare = false;
	bool WaitingToShare(int32_t) const override { return pendingShare; }
	void DestroyAll(int32_t t) override { told += " kill" + std::to_string(t); }
	bool replace = false;
	bool ReplaceByAI(int32_t t) override { return replace && ai.insert(t).second; }
	void Depart(int32_t t) override { alive.erase(t); }
	void KillTeam(int32_t) override {}
	std::map<std::pair<int32_t, std::string>, float> nums;
	std::map<std::pair<int32_t, std::string>, std::string> texts;
	void Param(int32_t t, const char* k, const std::string& v) override { texts[{t, k}] = v; }
	void Param(int32_t t, const char* k, float v, bool) override { nums[{t, k}] = v; }
	void Log(const std::string&) override {}
	void Say(const std::string&) override {}
	void Event(const char* kind, int32_t f, int32_t) override { told += std::string(" ") + kind + std::to_string(f); }
	void EventSet(const char* kind, int32_t f, const std::string& set) override { told += std::string(" ") + kind + set + "@" + std::to_string(f); }
	void Defeated(int32_t, int32_t) override {}
	void Over(const std::vector<int32_t>& won, const std::string& how) override { told += " over" + std::to_string(won.size()) + how; }
};
int In(const std::vector<int32_t>& v, int32_t t) { return static_cast<int>(std::count(v.begin(), v.end(), t)); }
Values Set() {
	Values v;
	v.check = 1; v.confirm = 2; v.endDelay = 3; v.grace = 100;
	v.voteWindow = 50; v.unanimousMax = 2; v.largeNo = 1;
	return v;
}
}

KT1_CASE("MATCHEND-VICTORY", "the last army is proposed, confirmed and wins after the delays (CMD-013 R3)") {
	State s;
	s.values = Set();
	Fake w;
	Book b(s, w);
	b.Begin("command");
	w.alive = {1};
	for (int32_t f = 1; f <= 8; ++f) b.Frame(f, true);
	KT1_CHECK(w.told == " defeat1 defeat1 proposed1@1 victory1@3 end6 over1mode");
}

KT1_CASE("MATCHEND-ALLIED", "allies win together only with allied victory on") {
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	w.alive = {0, 1};
	b.Frame(1, false);
	KT1_CHECK(!s.proposal);
	b.Frame(2, true);
	KT1_CHECK(s.proposal && s.proposal->set == std::vector<int32_t>({0, 1}));
}

KT1_CASE("MATCHEND-CONSENT", "MCH-002 R3: each starting ally opts in separately and one withdrawal holds a victory back") {
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(w.AlliedVictory(0) && w.AlliedVictory(1) && !w.AlliedVictory(2));
	KT1_CHECK(!b.SetAlliedVictory(0, false, true) && w.AlliedVictory(0));
	w.friends.insert({0, 2});
	w.friends.insert({1, 2});
	b.Frame(1, true);
	KT1_CHECK(!s.proposal && b.SetAlliedVictory(2, true, false));
	b.Frame(2, true);
	KT1_CHECK(s.proposal && b.SetAlliedVictory(1, false, false));
	KT1_CHECK(b.SetAlliedVictory(0, true, false) && !w.AlliedVictory(1));
	b.Frame(3, true);
	b.Frame(4, true);
	KT1_CHECK(s.proposal && s.proposal->frame == 2 && !s.endingAt);   // DS-000179: kept, but no victory
	w.alive.erase(1);
	b.Frame(5, true);
	KT1_CHECK(s.proposal && s.proposal->frame == 5 && !b.SetAlliedVictory(1, true, false));
	b.Frame(7, true);
	KT1_CHECK(s.endingAt && !b.SetAlliedVictory(0, false, false));
}

KT1_CASE("MATCHEND-LAPSED-PROPOSAL", "DS-000179, MCH-002 v6: a lapsed proposal keeps its first frame for the same armies; other armies start a new wait") {
	State s;
	s.values = Set();
	Fake w;
	w.alive = {0, 1};                          // army 2, their opponent, falls at the first check; without one the match has one side and never proposes (15-006)
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	b.Frame(1, true);
	KT1_CHECK(s.proposal && s.proposal->frame == 1);
	KT1_CHECK(b.SetAlliedVictory(1, false, false));
	for (int32_t f = 2; f <= 5; ++f) b.Frame(f, true);
	KT1_CHECK(!s.endingAt);
	KT1_CHECK(b.SetAlliedVictory(1, true, false));
	b.Frame(6, true);
	KT1_CHECK_EQ(s.endingAt.value_or(0), 9);   // confirm (2) passed since frame 1: victory at once, the end 3 later

	State again;
	again.values = Set();
	Book c(again, w);
	c.Begin("command");
	c.Frame(1, true);
	KT1_CHECK(c.SetAlliedVictory(1, false, false));
	c.Frame(5, true);
	w.alive.erase(1);
	c.Frame(6, true);
	KT1_CHECK(again.proposal && again.proposal->frame == 6 && !again.endingAt);
}

KT1_CASE("MATCHEND-NO-RESIGN", "DS-000134, MCH-002 R7: a player's message cannot resign an army; draws still arrive") {
	for (const char* mode : {"command", "open"}) {
		State s;
		s.values = Set();
		Fake w;
		Book b(s, w);
		b.Begin(mode);
		KT1_CHECK(!b.Message(0, "resign", "", 1));
		b.Frame(1, true);
		KT1_CHECK(s.inPlay.count(0) == 1 && s.defeatHow.count(0) == 0);
		KT1_CHECK(b.Message(0, "draw", "1", 2) && s.offers.count(0) == 1);
		KT1_CHECK(b.Message(0, "draw", "0", 3) && s.offers.count(0) == 0);
	}
}

KT1_CASE("MATCHEND-CIVILIAN", "surviving civilians neither veto allied victory nor need to consent to a draw") {
	State s;
	s.values = Set();
	Fake w;
	w.teams.push_back(3);
	w.alive.insert(3);
	w.civilians = w.ai = {3};
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(!s.inPlay.count(3) && !b.SetAlliedVictory(3, true, false));
	w.alive.erase(2);
	b.Frame(1, true);
	KT1_CHECK(s.proposal && s.proposal->set == std::vector<int32_t>({0, 1}));
	KT1_CHECK(b.Draw(0, true, 2) == nullptr && b.Draw(1, true, 2) == nullptr && s.drawAt);
	KT1_CHECK(!s.defeatHow.count(3));
}

KT1_CASE("MATCHEND-RESTORE-CIVILIANS", "legacy civilian entries cannot block a draw or trigger deferred removal") {
	State s;
	s.values = Set();
	Fake w;
	w.teams = {0, 1, 2, 3};
	w.ai = w.civilians = {2, 3};
	s.inPlay = {0, 1, 2};
	s.offers = {0};
	s.defeatedAt[3] = 0;
	s.defeatHow[3] = "mode";
	Book b(s, w);
	b.RestoreParticipants();
	KT1_CHECK(s.inPlay == std::set<int32_t>({0, 1}) && s.offers.count(0));
	KT1_CHECK(!s.defeatedAt.count(3) && !s.defeatHow.count(3));
	KT1_CHECK(b.Draw(1, true, 1) == nullptr && s.drawAt);
}

KT1_CASE("MATCHEND-RECALL", "a vote of two needs both; passed, the army is out at the next check (MCH-020)") {
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.RequestRecall(0, 1) == nullptr && s.votes.size() == 1);
	KT1_CHECK((w.nums[{1, "mch_recall_size"}] == 2 && w.nums[{1, "mch_recall_end"}] == s.votes[0].endFrame && w.nums[{1, "mch_recall_end"}] > 1));   // 15-068
	KT1_CHECK((w.nums[{1, "mch_recall_yes"}] + w.nums[{1, "mch_recall_no"}] == static_cast<float>(s.votes[0].yes.size() + s.votes[0].no.size())));
	KT1_CHECK(b.Cast(1, true, 2) == nullptr && s.votes.empty());
	KT1_CHECK((w.texts[{1, "mch_recall_result"}] == "passed" && w.nums[{1, "mch_recall_end"}] == 0));
	b.Frame(3, true);
	KT1_CHECK(s.inPlay == std::set<int32_t>({2}) && s.defeatHow[0] == "recalled");
	KT1_CHECK(b.EndHow({2}) == "recall");
}

KT1_CASE("MATCHEND-DS185-RECALL-LOCKED-TEAMS", "DS-000185, MCH-020 R2/R5: recall needs locked teams, not an ally; a lone army leaves at once without a vote") {
	State s;
	s.values = Set();
	s.values.firstRequest = 10;
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	w.locked = false;
	for (const int32_t t : {0, 2}) {   // with and without an ally
		const char* why = b.RequestRecall(t, 10);
		KT1_CHECK(why != nullptr && std::string(why) == "not a team game");
	}
	KT1_CHECK(s.votes.empty() && s.recalling.empty());
	b.Frame(10, true);
	KT1_CHECK((w.texts[{0, "mch_recall_refused"}] == "not a team game"));
	w.locked = true;
	KT1_CHECK(b.RequestRecall(2, 9) != nullptr);   // the opening wait still applies to a lone army
	b.Frame(11, true);
	KT1_CHECK((w.texts[{0, "mch_recall_refused"}].empty() && w.texts[{2, "mch_recall_refused"}].empty()));
	KT1_CHECK(b.RequestRecall(0, 11) == nullptr && s.votes.size() == 1 && s.recalling.empty());
	KT1_CHECK(b.RequestRecall(2, 11) == nullptr && s.votes.size() == 1 && s.recalling == std::set<int32_t>({2}));
	KT1_CHECK(b.Cast(1, true, 12) == nullptr && s.recalling.size() == 3);
}

KT1_CASE("MATCHEND-RECALL-DEADLINE", "late ballots cannot extend the window, cooldowns end on their exact frames") {
	State s;
	s.values = Set();
	s.values.firstRequest = 10;
	s.values.teamWait = 5;
	s.values.requesterWait = 15;
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.RequestRecall(0, 9) != nullptr && b.RequestRecall(0, 10) == nullptr);
	KT1_CHECK(b.Cast(1, true, 60) != nullptr && s.votes.empty() && s.recalling.empty());
	KT1_CHECK((w.texts[{1, "mch_recall_result"}] == "failed" && w.nums[{0, "mch_recall_closed"}] == 60));
	KT1_CHECK(b.RequestRecall(1, 64) != nullptr);
	KT1_CHECK(b.Refusal(1, 65) == nullptr && b.Refusal(0, 74) != nullptr);
	KT1_CHECK(b.RequestRecall(0, 75) == nullptr && (w.nums[{0, "mch_recall_ack"}] == 75));
	KT1_CHECK(b.Cast(1, true, 124) == nullptr && s.recalling.size() == 2);
}

KT1_CASE("MATCHEND-RECALL-ELIGIBILITY", "a civilian is not a teammate or voter, and overlapping teams cannot vote twice") {
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}, {1, 2}};
	w.civilians = {1};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.RequestRecall(1, 1) != nullptr);
	KT1_CHECK(b.RequestRecall(0, 1) == nullptr && s.votes.empty() && s.recalling == std::set<int32_t>({0}));   // alone: no vote
	w.alive.insert(0);
	w.civilians.clear();
	b.Reset();   // re-open with three participating armies
	KT1_CHECK(b.RequestRecall(0, 2) == nullptr);
	KT1_CHECK(b.RequestRecall(2, 3) != nullptr && s.votes.size() == 1);
	w.friends.clear();
	KT1_CHECK(b.Cast(1, true, 4) != nullptr && s.votes.empty() && s.recalling.empty());
	KT1_CHECK((w.texts[{1, "mch_recall_result"}] == "cancelled" && s.ownWait.empty()));
}

KT1_CASE("MATCHEND-RECALL-RECOUNT", "a defeated voter and their vote immediately leave the displayed tally") {
	State s;
	s.values = Set();
	s.values.unanimousMax = 3;
	Fake w;
	w.friends = {{0, 1}, {0, 2}, {1, 2}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.RequestRecall(0, 1) == nullptr && b.Cast(1, true, 2) == nullptr);
	KT1_CHECK(b.Leave(1, 3));
	KT1_CHECK((w.nums[{2, "mch_recall_size"}] == 2 && w.nums[{2, "mch_recall_yes"}] == 1));
	KT1_CHECK((w.nums[{1, "mch_recall_vote"}] == 0 && b.Cast(1, false, 4) != nullptr));
	KT1_CHECK(b.Cast(2, true, 5) == nullptr && s.recalling == std::set<int32_t>({0, 2}));
}

KT1_CASE("MATCHEND-RECALL-DEPART", "deputies depart with commanders and a passed recall survives a simultaneous disconnect") {
	KT1_CHECK(LeavesOnRecall(COMMAND, {}) && LeavesOnRecall(BUILDER, Is("T3-LAND-DEPUTY", Race::Grey)));
	KT1_CHECK(!LeavesOnRecall(BUILDER, Is("T3-LAND-ENG")) && !LeavesOnRecall(STRUCTURE, Is("T3-BLD-GATE")));
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.Leave(1, 1) && b.RequestRecall(0, 2) == nullptr);
	KT1_CHECK(!b.Leave(0, 2) && b.RequestRecall(0, 2) != nullptr);
	b.Frame(3, true);
	KT1_CHECK(s.defeatHow[0] == "recalled" && s.defeatHow[1] == "disconnect");
	b.EndAt(10, 4);
	KT1_CHECK(b.RequestRecall(2, 5) != nullptr);
}

KT1_CASE("MATCHEND-DRAW", "every human army offered: a draw after the delay; an AI army in play refuses") {
	State s;
	s.values = Set();
	Fake w;
	Book b(s, w);
	b.Begin("command");
	for (const int32_t t : {0, 1, 2}) KT1_CHECK(b.Draw(t, true, 5) == nullptr);
	b.Frame(7, true);
	b.Frame(8, true);
	KT1_CHECK(w.told == " draw5 end8 over0draw");
	State s2;
	w.ai = {2};
	Book c(s2, w);
	c.Begin("command");
	KT1_CHECK(c.Draw(0, true, 5) != nullptr);
}

KT1_CASE("MATCHEND-DRAW-PRIORITY", "a unanimous draw supersedes pending victory and repeats do not extend it") {
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	w.alive.erase(2);
	b.Frame(1, true);
	KT1_CHECK(s.proposal);
	for (const int32_t t : {0, 1}) KT1_CHECK(b.Draw(t, true, 2) == nullptr);
	KT1_CHECK(!s.proposal && s.drawAt == 5);
	KT1_CHECK(b.Draw(1, true, 3) == nullptr && s.drawAt == 5);
	for (int32_t f = 3; f <= 10; ++f) b.Frame(f, true);
	KT1_CHECK(w.told == " defeat1 proposed0,1@1 draw2 end5 over0draw");
}

KT1_CASE("MATCHEND-DRAW-RECOUNT", "losing the last dissenter starts the draw at that check and withdrawal cancels it") {
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	for (const int32_t t : {0, 1}) KT1_CHECK(b.Draw(t, true, 1) == nullptr);
	w.alive.erase(2);
	b.Frame(2, true);
	KT1_CHECK(s.drawAt == 5 && !s.proposal);
	KT1_CHECK(b.Draw(1, false, 3) == nullptr && !s.drawAt);
	b.Frame(3, true);
	KT1_CHECK(s.proposal && s.proposal->frame == 3);
	w.alive.erase(0);
	b.Frame(4, true);
	KT1_CHECK((w.nums.at({0, "mch_draw_offer"}) == 0 && s.offers.empty()));
}

KT1_CASE("MATCHEND-CORE", "core counts builders and structures but never walls even with another category") {
	State s;
	s.values = Set();
	Fake w;
	w.kinds = {{0, WALL | STRUCTURE | BUILDER}, {1, BUILDER}, {2, STRUCTURE}};
	Book b(s, w);
	b.Begin("core");
	b.Frame(1, true);
	KT1_CHECK(s.inPlay == std::set<int32_t>({1, 2}));
}

KT1_CASE("MATCHEND-DISCONNECT-WAIT", "an abandoned army is out only once the disconnect delay ran out; a return in time keeps it (15-056)") {
	State s;
	s.values = Set();
	Fake w;
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.Leave(1, 10, 5));
	KT1_CHECK(b.Leaving(1));
	b.Frame(14, true);
	KT1_CHECK(b.InPlay().size() == 3);
	b.Frame(15, true);
	KT1_CHECK(b.InPlay().size() == 2 && !b.Leaving(1));
	KT1_CHECK(b.Leave(2, 20, 5));
	KT1_CHECK(b.Return(2));
	b.Frame(30, true);
	KT1_CHECK(b.InPlay().size() == 2);
	KT1_CHECK(b.Leave(2, 31));   // wait 0: at once
	KT1_CHECK(b.InPlay().size() == 1);
}

KT1_CASE("MATCHEND-EXIT-REASON", "01-019: confirmed exits end control now, connection losses allow return") {
	State s;
	s.values = Set();
	Fake w;
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.Leave(1, 10, DepartureWait(0, false, 300)));
	KT1_CHECK(b.Leaving(1) && s.leaving.at(1) == 310 && s.inPlay.contains(1));
	KT1_CHECK(b.Leave(1, 20, DepartureWait(1, b.Leaving(1), 300)));
	KT1_CHECK(s.leaving.at(1) == 310 && s.inPlay.contains(1));
	KT1_CHECK(b.Leave(2, 20, DepartureWait(1, false, 300)));
	KT1_CHECK(!b.Leaving(2) && !s.inPlay.contains(2) && s.defeatedAt.at(2) == 20 && s.defeatHow.at(2) == "disconnect");
	KT1_CHECK(b.Return(1) && !b.Leaving(1) && s.inPlay.contains(1));
	KT1_CHECK(b.Leave(1, 22, DepartureWait(2, false, 300)));
	KT1_CHECK(!s.inPlay.contains(1) && s.defeatedAt.at(1) == 22);
}

KT1_CASE("MATCHEND-GIVE-AWAY", "RR-2: an army whose player gave it up is out at once; a lobby spectator never commanded one") {
	KT1_CHECK(CommandedEver(false, true) && CommandsNow(true, false));                                  // playing
	KT1_CHECK(CommandedEver(true, true) && !CommandsNow(true, true));                                   // gave it up, still connected
	KT1_CHECK(!CommandedEver(true, false) && !CommandsNow(true, true) && !CommandsNow(false, false));   // a lobby spectator; a player gone
	State s;
	s.values = Set();
	Fake w;
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.Leave(1, 10, DepartureWait(1, b.Leaving(1), 300)));
	KT1_CHECK(!s.inPlay.contains(1) && s.inPlay.contains(2) && s.defeatedAt.at(1) == 10);
	KT1_CHECK(b.Resign(2) && !b.Resign(1));   // a computer player's army: out at the next check, and only one in play
	b.Frame(11, false);
	KT1_CHECK(!s.inPlay.contains(2) && s.defeatHow.at(2) == "resigned");
}

KT1_CASE("MATCHEND-AI-REPLACEMENT", "reconnection cancels takeover and a replacement inherits no human votes") {
	State s;
	s.values = Set();
	Fake w;
	w.replace = true;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	KT1_CHECK(b.Leave(1, 1, 3));
	b.Frame(2, true);
	KT1_CHECK(b.Return(1) && w.ai.empty());
	b.Frame(4, true);
	KT1_CHECK(w.ai.empty() && b.Draw(1, true, 5) == nullptr);
	KT1_CHECK(b.RequestRecall(0, 5) == nullptr && !s.votes.empty());
	KT1_CHECK(b.Leave(1, 5, 2));
	b.Frame(7, true);
	KT1_CHECK(w.ai.count(1) && s.inPlay.count(1) && s.votes.empty() && s.offers.empty());
	KT1_CHECK(b.Draw(0, true, 8) != nullptr && b.RequestRecall(0, 8) != nullptr);
	KT1_CHECK(b.Leave(2, 9, 0) && w.ai.count(2));
}

KT1_CASE("MATCHEND-DISCONNECT-SECONDS", "disconnect delays support lobby and legacy settings and reject malformed numbers") {
	KT1_CHECK(DisconnectSeconds("0") == 0 && DisconnectSeconds("10") == 10 && DisconnectSeconds("30") == 30);
	KT1_CHECK(DisconnectSeconds("90") == 90 && DisconnectSeconds("120") == 120);
	KT1_CHECK(DisconnectSeconds("10x") == 90 && DisconnectSeconds("999999999999") == 90);
}

KT1_CASE("MATCHEND-SHARE-WAIT", "a delayed army share holds off normal defeat cleanup until transfer completes") {
	State s;
	s.values = Set();
	s.values.grace = 2;
	Fake w;
	w.pendingShare = true;
	Book b(s, w);
	b.Begin("command");
	w.alive.erase(1);
	b.Frame(1, true);
	b.Frame(3, true);
	KT1_CHECK(s.defeatedAt.at(1) == 1 && w.told == " defeat1");
	w.pendingShare = false;
	b.Frame(4, true);
	b.Frame(5, true);
	KT1_CHECK(s.defeatedAt.at(1) == NEVER && w.told == " defeat1 kill1 grace_destroy4");
}

KT1_CASE("MATCHEND-SAVE", "a save that reads back to the same bytes") {
	State s;
	s.proposal = Proposal{{1}, {1}, 4};
	s.votes.push_back({});
	s.human[2] = true;
	s.defeatHow[1] = "mode";
	s.leaving[2] = 40;
	Writer w;
	WalkOut a(w);
	a(s);
	Reader r(w.Bytes());
	State t;
	WalkIn in(r);
	in(t);
	KT1_CHECK(in.Ok() && r.AtEnd());
	Writer again;
	WalkOut b(again);
	b(t);
	KT1_CHECK(again.Bytes() == w.Bytes());
}

KT1_CASE("MATCHEND-LEAVE", "recheck 01-019: a player leaves: under union_on_disconnect the ally may order the army while it waits, the army is out after the delay; a return in time ends the hand-over") {
	namespace Rel = KT1::Core::Relations;
	State s;
	s.values = Set();
	Fake w;
	w.friends = {{0, 1}};
	Book b(s, w);
	b.Begin("command");
	Rel::State r;
	r.control = "union_on_disconnect";
	KT1_CHECK(r.MayOrder(0, 1) != nullptr);   // before the leave: army 1 is not ally 0's to order
	// army 1's only player leaves
	KT1_CHECK(b.Leave(1, 10, 5));
	r.disconnected.insert(1);
	KT1_CHECK(b.Leaving(1) && r.HandedOver(1));
	KT1_CHECK(r.MayOrder(0, 1) == nullptr);   // the ally orders the abandoned army's units
	KT1_CHECK(r.MayOrder(2, 1) == nullptr);   // MayOrder asks among allies only; the engine checks alliance first
	b.Frame(14, true);
	KT1_CHECK(In(b.InPlay(), 1) == 1);
	b.Frame(15, true);
	KT1_CHECK(In(b.InPlay(), 1) == 0 && !b.Leaving(1));
	// army 0's player leaves and comes back in time: play and the hand-over both end
	KT1_CHECK(b.Leave(0, 20, 5));
	r.disconnected.insert(0);
	KT1_CHECK(r.MayOrder(1, 0) == nullptr);
	KT1_CHECK(b.Return(0));
	r.disconnected.erase(0);
	KT1_CHECK(!r.HandedOver(0) && r.MayOrder(1, 0) != nullptr);
	b.Frame(30, true);
	KT1_CHECK(In(b.InPlay(), 0) == 1);
}

KT1_CASE("MATCHEND-ENGINEERS", "PARITY:MR2 only engineers and deputies keep a beaten army in Supremacy; carriers and giants that build do not") {
	KT1_CHECK(KeepsArmy("earthbound,grade_1,maker,roamer", Is("T1-LAND-ENG")) && KeepsArmy("maker", {}));
	KT1_CHECK(KeepsArmy("assault,earthbound,grade_3,roamer,siege", Is("T3-LAND-DEPUTY", Race::Arachnid)));
	KT1_CHECK(!KeepsArmy("assault,grade_3,roamer,seafarer", Is("T3-NAV-CARR", Race::Arachnid)) && !KeepsArmy("", Is("T4-LAND-GIANT")) && !KeepsArmy("makers,x", {}));
}

KT1_CASE("MATCHEND-DS58-TEAM-COMMAND-CHAIN", "team_command spares an army allied only to an ally spared in the same check") {
	{
		State s; s.values = Set(); Fake w;
		w.friends = {{0, 1}, {1, 2}};
		w.kinds = {{0, COMMAND}, {1, 0}, {2, 0}};
		Book b(s, w); b.Begin("team_command"); b.Frame(1, false);
		KT1_CHECK(s.inPlay == std::set<int32_t>({0, 1, 2}));
	}
	{
		State s; s.values = Set(); Fake w;
		w.friends = {{0, 1}};
		w.kinds = {{0, COMMAND}, {1, 0}, {2, 0}};
		Book b(s, w); b.Begin("team_command"); b.Frame(1, false);
		KT1_CHECK(s.inPlay.count(2) == 0 && s.inPlay.count(1) == 1);
	}
	{
		State s; s.values = Set(); Fake w;
		w.friends = {{1, 2}};
		w.kinds = {{0, 0}, {1, 0}, {2, COMMAND}};
		Book b(s, w); b.Begin("team_command"); b.Frame(1, false);
		KT1_CHECK(s.inPlay.count(0) == 0 && s.inPlay.count(1) == 1 && s.inPlay.count(2) == 1);
	}
}

KT1_CASE("MATCHEND-COMMON-ALLY", "MCH-002 v6 R1(a), MCH-004 v7 R9: a common army without a commander is beaten though an allied computer army has one") {
	// PARITY:simInit.lua:479-538 merges the human armies only; no victory condition reads CommonArmy
	for (const char* mode : {"command", "core", "annihilation"}) {
		State s; s.values = Set(); Fake w;
		w.friends = {{0, 1}};   // army 0 the common one, 1 its computer ally, 2 the enemy
		w.ai = {1};
		Book b(s, w); b.Begin(mode);
		w.alive = {1, 2};
		b.Frame(1, false);
		KT1_CHECK(s.inPlay == std::set<int32_t>({1, 2}));
	}
}
