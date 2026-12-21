/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: MatchEnd.h, as game_end.lua has it.

#include "Game/KT1/Core/MatchEnd/MatchEnd.h"

#include <algorithm>

namespace KT1::Core::MatchEnd {

namespace {
std::string Num(int32_t v) { return std::to_string(v); }
std::string Key(const std::vector<int32_t>& list) {
	std::string out;
	for (const int32_t t : list) out += (out.empty() ? "" : ",") + Num(t);
	return out;
}
constexpr int32_t NONE = -1;   // DESIGN: no army
}

void Book::Reset() {
	const bool test = s.test;
	State fresh;
	fresh.values = s.values;
	fresh.kinds = s.kinds;
	fresh.human = s.human;
	fresh.mode = s.mode;
	fresh.oneSide = s.oneSide;
	fresh.test = test;
	s = fresh;
	Begin(s.mode);
	s.oneSide = fresh.oneSide;   // a fixture reset keeps the original match layout
}

// Older saves could list a civilian as a contender, or already have its defeat
// cleanup pending. Preserve the other armies' progress and existing consent.
void Book::RestoreParticipants() {
	for (const int32_t t : w.Teams()) {
		if (!w.Civilian(t)) continue;
		s.inPlay.erase(t);
		s.resigned.erase(t);
		s.offers.erase(t);
		s.recalling.erase(t);
		s.leaving.erase(t);
		s.defeatedAt.erase(t);
		s.defeatHow.erase(t);
	}
}

void Book::Begin(const std::string& mode) {
	s.mode = mode;
	auto teams = w.Teams();
	// 15-096: civilian armies never participate in victory, surrender or draw votes.
	std::erase_if(teams, [this](int32_t t) { return w.Civilian(t); });
	bool together = true;   // 15-006: split allyteams count as one side while all are allied both ways
	for (size_t i = 0; i < teams.size(); ++i) {
		s.inPlay.insert(teams[i]);
		// MCH-002 R3: only a starting teammate opts an army in. A later alliance
		// leaves both choices alone until the respective players change them.
		const bool onTeam = std::any_of(teams.begin(), teams.end(), [&](int32_t t) {
			return t != teams[i] && w.Allied(teams[i], t);
		});
		w.Param(teams[i], "mch_allied_victory", onTeam ? 1.0f : 0.0f, false);
		for (size_t j = i + 1; j < teams.size(); ++j) together = together && w.Allied(teams[i], teams[j]);
	}
	s.oneSide = together;   // DESIGN: a match begun with one side: nobody to beat, no victory
}

bool Book::SetAlliedVictory(int32_t team, bool on, bool locked) {
	if (locked || s.endingAt || !s.inPlay.count(team)) return false;
	w.Param(team, "mch_allied_victory", on ? 1.0f : 0.0f, false);
	return true;
}

bool Book::Human(int32_t t) const {
	const auto o = s.human.find(t);
	return o != s.human.end() ? o->second : !w.HasAI(t);
}

std::string Book::EndHow(const std::vector<int32_t>& winners) const {
	if (winners.empty()) return "none";
	std::string how = winners.size() > 1 ? "allied" : "mode";
	for (const auto& [t, why] : s.defeatHow) {   // a recall beats a resignation beats allied / the mode
		if (why == "recalled") how = "recall";
		else if (why == "resigned" && how != "recall") how = "resign";
	}
	return how;
}

void Book::Over(const std::vector<int32_t>& winners, const std::string& how) { w.Over(winners, how); }

bool Book::Qualifies(int32_t t) const {
	if (s.mode == "annihilation") return w.AnyBuilt(t, 0, WALL);
	if (s.mode == "core") return w.AnyBuilt(t, COMMAND | BUILDER | STRUCTURE, WALL);
	return w.AnyBuilt(t, COMMAND, 0);
}

// CMD-013 R2: out of play now, units wait out the grace (or are handed over: MCH-006)
void Book::Defeat(int32_t t, int32_t f, const char* why) {
	s.inPlay.erase(t);
	s.leaving.erase(t);
	if (s.offers.erase(t)) w.Param(t, "mch_draw_offer", 0.0f, true);
	s.defeatedAt[t] = f;
	s.defeatHow[t] = why != nullptr ? why : "mode";
	w.Param(t, "mch_defeat_how", s.defeatHow[t]);
	w.Log("army " + Num(t) + " defeated frame " + Num(f) + (why != nullptr ? " (" + std::string(why) + ")" : ""));
	w.Event("defeat", f, t);
	if (!s.test) w.KillTeam(t);
	w.Defeated(t, f);
}

bool Book::AllHuman() const {
	return !s.inPlay.empty() && std::all_of(s.inPlay.begin(), s.inPlay.end(), [this](int32_t t) { return Human(t); });
}
bool Book::AllOffered() const {
	return !s.inPlay.empty() && std::all_of(s.inPlay.begin(), s.inPlay.end(), [this](int32_t t) { return s.offers.count(t) > 0; });
}

const char* Book::Draw(int32_t t, bool on, int32_t f) {
	if (s.inPlay.count(t) == 0 || s.endingAt) return "not in play";
	if (!AllHuman()) return "an AI army is in play";
	if (on) s.offers.insert(t);
	else s.offers.erase(t);
	w.Param(t, "mch_draw_offer", on ? 1.0f : 0.0f, true);
	CheckDraw(f);
	return nullptr;
}

// ------------------------------------------------------------------ the team recall vote (MCH-020 v3)
std::vector<int32_t> Book::LivingTeam(int32_t team) const {
	std::vector<int32_t> out;
	for (const int32_t t : s.inPlay) if (w.Allied(team, t) && !w.Civilian(t)) out.push_back(t);
	return out;
}
Vote* Book::VoteOf(int32_t team) const {
	for (Vote& v : s.votes) if (std::find(v.set.begin(), v.set.end(), team) != v.set.end()) return &v;
	return nullptr;
}
std::string Book::AlliesOf(const std::vector<int32_t>& set) const {
	std::string out;
	for (const int32_t m : set) for (const int32_t t : w.Teams()) if (t != m) out += w.Allied(m, t) ? '1' : '0';
	return out;
}

const char* Book::Refusal(int32_t team, float f) const {
	if (!s.inPlay.count(team) || s.endingAt || s.recalling.count(team) || w.Civilian(team)) return "not in play";
	if (s.values.recallForbidden) return "the scenario forbids it";
	bool hasTeam = false;
	for (const int32_t t : w.Teams()) hasTeam = hasTeam || (t != team && w.Allied(team, t) && !w.Civilian(t));
	if (!hasTeam) return "not a team game";
	if (f < s.values.firstRequest) return "too early";
	// Dynamic alliances may overlap without being transitive. One army
	// cannot participate in two ballots or be recalled twice.
	for (const int32_t t : LivingTeam(team)) {
		if (!Human(t)) return "AI on the team";
		if (VoteOf(t) != nullptr || s.recalling.count(t)) return "a vote is running";
	}
	const auto own = s.ownWait.find(team), all = s.teamWait.find(team);
	if (own != s.ownWait.end() && f < own->second) return "own request too recent";
	if (all != s.teamWait.end() && f < all->second) return "team vote too recent";
	return nullptr;
}

void Book::PublishVote(const Vote& v, bool open) {   // 0 none, 1 open and this army has not voted, 2 open and voted
	float size = 0, yes = 0, no = 0;
	if (open) {
		for (const int32_t t : v.set) {
			if (!s.inPlay.count(t)) continue;
			++size;
			if (v.yes.count(t)) ++yes;
			else if (v.no.count(t)) ++no;
		}
	}
	for (const int32_t t : v.set) {
		const bool eligible = open && s.inPlay.count(t);
		w.Param(t, "mch_recall_vote", eligible ? (v.yes.count(t) > 0 || v.no.count(t) > 0 ? 2.0f : 1.0f) : 0.0f, false);   // DESIGN: the codes above
		// 15-068: the popup's countdown and tally (PARITY: the original shows the vote's time left and its yes / no blocks)
		w.Param(t, "mch_recall_end", eligible ? v.endFrame : 0.0f, false);
		w.Param(t, "mch_recall_yes", eligible ? yes : 0.0f, false);
		w.Param(t, "mch_recall_no", eligible ? no : 0.0f, false);
		w.Param(t, "mch_recall_size", eligible ? size : 0.0f, false);
	}
}

void Book::Depart(const std::vector<int32_t>& set) {
	for (const int32_t t : set) {
		if (s.inPlay.count(t) == 0) continue;
		s.leaving.erase(t);   // a passed vote supersedes the disconnect deadline
		s.recalling.insert(t);
		w.Depart(t);
	}
}

void Book::CloseVote(size_t i, int32_t f, const char* result) {
	const Vote v = s.votes[i];
	const std::string r = result;
	s.votes.erase(s.votes.begin() + static_cast<std::ptrdiff_t>(i));
	PublishVote(v, false);
	for (const int32_t t : v.set) {
		w.Param(t, "mch_recall_result", r);
		w.Param(t, "mch_recall_closed", static_cast<float>(f), false);   // repeated outcomes still produce a new notice
	}
	for (const int32_t t : v.set) s.teamWait[t] = static_cast<float>(f) + s.values.teamWait;
	if (r == "failed") s.ownWait[v.requester] = static_cast<float>(f) + s.values.requesterWait;
	w.Log("recall vote " + r + ", frame " + Num(f));
	w.Event(("vote_" + r).c_str(), f, v.requester);
	w.Say("The surrender vote " + r + ".");
	if (r == "passed") Depart(v.set);
}

void Book::EvaluateVotes(int32_t f) {
	for (size_t i = s.votes.size(); i > 0; --i) {
		if (i > s.votes.size()) continue;
		const Vote& v = s.votes[i - 1];
		const bool hasAI = std::any_of(v.set.begin(), v.set.end(), [this](int32_t t) { return s.inPlay.count(t) && !Human(t); });
		if (s.endingAt || hasAI || AlliesOf(v.set) != v.allies) { CloseVote(i - 1, f, "cancelled"); continue; }
		int32_t n = 0, yes = 0, no = 0;
		for (const int32_t t : v.set) {
			if (s.inPlay.count(t) == 0) continue;
			n++;
			if (v.yes.count(t) > 0) yes++;
			else if (v.no.count(t) > 0) no++;
		}
		const int32_t need = n <= s.values.unanimousMax ? n : n - s.values.largeNo;
		if (n == 0) CloseVote(i - 1, f, "cancelled");
		else if (yes >= need) CloseVote(i - 1, f, "passed");
		else if (n - no < need || static_cast<float>(f) >= v.endFrame) CloseVote(i - 1, f, "failed");
	}
}

const char* Book::RequestRecall(int32_t team, int32_t f) {
	EvaluateVotes(f);
	if (s.inPlay.count(team)) w.Param(team, "mch_recall_ack", static_cast<float>(f), false);
	if (const char* why = Refusal(team, static_cast<float>(f))) return why;
	const std::vector<int32_t> set = LivingTeam(team);
	if (set.size() == 1) {   // R5: no living allies, no vote
		w.Log("army " + Num(team) + " recalled with no vote, frame " + Num(f));
		w.Event("vote_passed", f, team);
		w.Say("A lone army surrendered.");
		Depart(set);
		return nullptr;
	}
	Vote v;
	v.requester = team;
	v.set = set;
	v.yes = {team};
	v.endFrame = static_cast<float>(f) + s.values.voteWindow;
	v.allies = AlliesOf(set);
	s.votes.push_back(v);
	PublishVote(v, true);
	w.Log("recall vote requested by army " + Num(team) + " for " + Num(static_cast<int32_t>(set.size())) + " armies, frame " + Num(f));
	w.Event("vote", f, team);
	w.Say("A surrender vote is open.");
	EvaluateVotes(f);   // R8: the requester's yes alone may be sufficient
	return nullptr;
}

const char* Book::Cast(int32_t team, bool yes, int32_t f) {
	// Messages can arrive before the tick that closes the vote. The
	// deadline and alliance checks must run before counting that ballot.
	EvaluateVotes(f);
	Vote* v = VoteOf(team);
	if (v == nullptr) return "no vote";
	if (s.inPlay.count(team) == 0) return "not in the set";
	if (v->yes.count(team) > 0 || v->no.count(team) > 0) return "already voted";   // DESIGN: the first answer stands
	(yes ? v->yes : v->no).insert(team);
	PublishVote(*v, true);
	EvaluateVotes(f);
	return nullptr;
}

// A connection can return before its deadline. Only then may AI control
// become permanent, and a computer cannot inherit a human's consent.
void Book::Abandon(int32_t t, int32_t f) {
	if (s.resigned.count(t) || !w.ReplaceByAI(t)) {
		Defeat(t, f, "disconnect");
		return;
	}
	s.human[t] = false;
	if (s.offers.erase(t)) w.Param(t, "mch_draw_offer", 0.0f, true);
	CheckDraw(f);
	EvaluateVotes(f);
	w.Log("army " + Num(t) + " left: the computer takes it over, frame " + Num(f));
}

// An explicit departure bypasses the reconnect window.
bool Book::Leave(int32_t team, int32_t f, int32_t wait) {
	if (s.inPlay.count(team) == 0 || s.recalling.count(team)) return false;
	if (wait > 0) {
		s.leaving.emplace(team, f + wait);   // a second leaving keeps the first deadline
		return true;
	}
	s.leaving.erase(team);
	Abandon(team, f);
	if (!s.votes.empty()) {
		EvaluateVotes(f);
		for (const auto& v : s.votes) PublishVote(v, true);
	}
	return true;
}

bool Book::Return(int32_t team) { return s.leaving.erase(team) > 0; }

bool Book::Message(int32_t team, const std::string& verb, const std::string& rest, int32_t f) {
	if (verb == "draw") Draw(team, rest == "1", f);
	else if (verb == "recall") RequestRecall(team, f);
	else if (verb == "vote") Cast(team, rest == "1", f);
	else return false;
	return true;
}

bool Book::Resign(int32_t team) {
	if (s.inPlay.count(team) == 0) return false;
	s.resigned.insert(team);
	return true;
}

// ------------------------------------------------------------------ the check
// 15-097: every surviving army offering a draw takes priority over allied victory.
// A repeated offer keeps the deadline. Withdrawal starts any victory check afresh.
void Book::CheckDraw(int32_t f) {
	if (s.endingAt) return;
	if (s.mode == "open" || s.offers.empty() || !AllHuman() || !AllOffered()) {
		s.drawAt.reset();
		return;
	}
	s.proposal.reset();
	if (s.drawAt) return;
	s.drawAt = f + s.values.endDelay;
	w.Log("draw agreed by every army in play, frame " + Num(f));
	w.Event("draw", f, NONE);
}

void Book::DrawStep(int32_t f) {
	CheckDraw(f);   // also catches disconnects between checks
	if (!s.drawAt || f < *s.drawAt || s.endingAt) return;
	s.drawAt.reset();
	if (!AllOffered()) return;
	w.Log("match ends in a draw frame " + Num(f));
	w.Event("end", f, NONE);
	Over({}, "draw");
	s.endingAt = NEVER;
}

void Book::Grace(int32_t f) {   // R2: the grace, then the keep removal delay (MCH-006 v3 R3)
	std::vector<int32_t> due;
	for (const auto& [t, at] : s.defeatedAt) due.push_back(t);
	for (const int32_t t : due) {
		const int32_t at = s.defeatedAt[t];
		if (at == NEVER || s.endingAt || f < at + s.values.grace + s.values.keep) continue;
		if (w.WaitingToShare(t)) continue;   // temporary command sharing outlasts the usual grace
		w.DestroyAll(t);
		w.Log("army " + Num(t) + " units destroyed after the defeat grace, frame " + Num(f));
		w.Event("grace_destroy", f, t);
		s.defeatedAt[t] = NEVER;
	}
}

void Book::Leavers(int32_t f) {
	const std::map<int32_t, int32_t> gone = s.leaving;
	for (const auto& [t, at] : gone) {   // 15-056: the disconnect delay ran out with no player back
		if (f < at) continue;
		s.leaving.erase(t);
		if (s.inPlay.count(t) > 0) Abandon(t, f);
	}
	const std::vector<int32_t> out(s.recalling.begin(), s.recalling.end());
	for (const int32_t t : out) {   // MCH-020 R1: the command units have left, the army is out in every mode
		if (s.inPlay.count(t) > 0) Defeat(t, f, "recalled");
		s.recalling.erase(t);
	}
	const std::vector<int32_t> rs(s.resigned.begin(), s.resigned.end());
	for (const int32_t t : rs) {
		if (s.inPlay.count(t) > 0 && s.mode == "open") {   // R7: an observer, no unit change
			s.inPlay.erase(t);
			if (s.offers.erase(t)) w.Param(t, "mch_draw_offer", 0.0f, true);
			s.defeatHow[t] = "resigned";
			w.Param(t, "mch_defeat_how", s.defeatHow[t]);
			w.Log("army " + Num(t) + " resigned (observer) frame " + Num(f));
			w.Event("resign", f, t);
			if (!s.test) w.KillTeam(t);
		} else if (s.inPlay.count(t) > 0) {
			Defeat(t, f, "resigned");
		}
		s.resigned.erase(t);
	}
}

void Book::Lost(int32_t f, bool common) {   // R1: evaluated for all armies of the check together
	if (s.mode == "open") return;
	std::set<int32_t> good;
	for (const int32_t t : s.inPlay) if (Qualifies(t)) good.insert(t);
	std::vector<int32_t> lost;
	for (const int32_t t : s.inPlay) {
		if (good.count(t) > 0) continue;
		const bool helped = (s.mode == "team_command" || common) && std::any_of(good.begin(), good.end(), [this, t](int32_t o) { return w.Allied(t, o); });
		// DS-000058: a spared army joins the good set in army order, so a later army allied only to it is spared too (FAF DecapitationCondition; MCH-002 v6 R1(b))
		if (helped) good.insert(t); else lost.push_back(t);
	}
	for (const int32_t t : lost) Defeat(t, f, nullptr);
}

void Book::EndAt(int32_t at, int32_t f) {
	w.Log("test: the match is ending, frame " + Num(f) + "; it ends at frame " + Num(at));
	w.Event("ending", f, NONE);
	s.endingAt = at;
}

void Book::Victory(int32_t f, bool alliedVictory) {
	const std::vector<int32_t> list = InPlay();
	if (list.empty()) {
		w.Log("no army left: match ends with no winner, frame " + Num(f));
		w.Event("no_winner", f, NONE);
		s.proposal = Proposal{};
		s.endingAt = f;
		return;
	}
	if (s.mode == "open" || s.oneSide) return;   // R4: open play never ends by itself
	bool together = true;
	for (size_t i = 0; i < list.size(); ++i) for (size_t j = i + 1; j < list.size(); ++j) together = together && w.Allied(list[i], list[j]);
	const bool consent = list.size() == 1 || (alliedVictory && std::all_of(list.begin(), list.end(), [&](int32_t t) { return w.AlliedVictory(t); }));
	// DS-000179 (parity: FAF AbstractVictoryCondition; MCH-002 v6): a lapsed proposal is kept, so the same armies win at once when the wait has passed
	if (!together || !consent) return;
	if (!s.proposal || s.proposal->set != list) {
		std::set<int32_t> winners;
		for (const int32_t t : list) winners.insert(w.AllyTeam(t));
		s.proposal = Proposal{list, {winners.begin(), winners.end()}, f};
		w.Log("victory proposed for army(s) " + Key(list) + ", frame " + Num(f));
		w.EventSet("proposed", f, Key(list));
	} else if (f >= s.proposal->frame + s.values.confirm) {
		w.Log("victory confirmed for army(s) " + Key(list) + ", frame " + Num(f));
		w.EventSet("victory", f, Key(list));
		s.endingAt = f + s.values.endDelay;
	}
}

void Book::Frame(int32_t f, bool common, bool alliedVictory) {
	EvaluateVotes(f);
	DrawStep(f);
	if (f % s.values.check != 0) return;
	Grace(f);
	if (s.endingAt) {
		if (*s.endingAt == NEVER || f < *s.endingAt) return;
		w.Log("match ends frame " + Num(f));
		w.Event("end", f, NONE);
		const std::vector<int32_t> winners = s.proposal ? s.proposal->winners : std::vector<int32_t>{};
		Over(winners, EndHow(winners));
		s.endingAt = NEVER;
		return;
	}
	for (const int32_t t : InPlay()) {
		const char* why = Refusal(t, static_cast<float>(f));
		w.Param(t, "mch_recall_refused", why != nullptr ? why : "");
	}
	const auto before = s.inPlay.size();
	Leavers(f);
	Lost(f, common);
	if (!s.votes.empty() && s.inPlay.size() != before) {
		EvaluateVotes(f);   // R10: tally only the remaining armies
		for (const auto& v : s.votes) PublishVote(v, true);
		if (!s.recalling.empty()) Leavers(f);
	}
	if (s.inPlay.size() != before) CheckDraw(f);   // defeat can remove the last dissenter
	if (!s.drawAt) Victory(f, alliedVictory);
}

} // namespace KT1::Core::MatchEnd
